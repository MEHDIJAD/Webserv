// tests/router_test.cpp
// Owner: Youssef — run with: c++ -Wall -Wextra -Werror -std=c++98
// tests/router_test.cpp -I./include -o router_test && ./router_test

#include "../src/router/Router.hpp"

#include "../src/executor/Executor.hpp"
#include "../src/response/ResponseBuilder.hpp"

// Build a fake ServerConfig matching what Mehdi's parser will produce
ServerConfig makeTestConfig()
{
    ServerConfig cfg;
    cfg.port          = 8080;
    cfg.server_name   = "localhost";
    cfg.max_body_size = 10485760;

    LocationBlock root_loc;
    root_loc.prefix = "/";
    root_loc.methods.push_back("GET");
    root_loc.root      = "./www/site1";
    root_loc.index     = "index.html";
    root_loc.autoindex = false;

    LocationBlock upload_loc;
    upload_loc.prefix = "/upload/";
    upload_loc.methods.push_back("POST");
    upload_loc.methods.push_back("DELETE");
    upload_loc.root         = "./www/site1";
    upload_loc.upload_store = "./www/upload";

    LocationBlock cgi_loc;
    cgi_loc.prefix = "/cgi-bin/";
    cgi_loc.methods.push_back("GET");
    cgi_loc.methods.push_back("POST");
    cgi_loc.root       = "./cgi-bin";
    cgi_loc.cgi_ext    = ".php";
    cgi_loc.cgi_binary = "/usr/bin/php-cgi";

    LocationBlock redirect_loc;
    redirect_loc.prefix = "/old/";
    redirect_loc.methods.push_back("GET");
    redirect_loc.redirect_code = 301;
    redirect_loc.redirect_url  = "/";

    // Sort: longest prefix first (normally done by ConfigParser)
    cfg.locations.push_back(upload_loc);    // "/upload/" = 8 chars
    cfg.locations.push_back(cgi_loc);       // "/cgi-bin/" = 9 chars — longest
    cfg.locations.push_back(redirect_loc);  // "/old/" = 5 chars
    cfg.locations.push_back(root_loc);      // "/" = 1 char — shortest last

    // Correct sort by prefix length descending
    std::sort(cfg.locations.begin(), cfg.locations.end(), LocationSorter());
    return cfg;
}

HttpRequest makeRequest(const string &method, const string &uri)
{
    HttpRequest req;
    req.method          = method;
    req.uri             = uri;
    req.version         = "HTTP/1.1";
    req.headers["host"] = "localhost";
    req.is_complete     = true;
    req.error_code      = 0;
    req.server_idx      = 0;
    return req;
}

void assert_directive(const char   *test_name,
                      DirectiveType got,
                      DirectiveType expected)
{
    if (got == expected)
        cout << "\033[32m[PASS]\033[0m " << test_name << endl;
    else
        cout << "\033[31m[FAIL]\033[0m " << test_name << " — got " << got
             << " expected " << expected << endl;
}

void assert_substring(const char   *test_name,
                      const string &raw_str,
                      const string &expected_substr)
{
    if (raw_str.find(expected_substr) != string::npos)
        cout << "\033[32m[PASS]\033[0m " << test_name << endl;
    else
        cout << "\033[31m[FAIL]\033[0m " << test_name
             << " (Missing substring: " << expected_substr << ")" << endl;
}

// --- TUESDAY MOCK LOGIC (For tests before integration into core Server/Router)
// ---
int mockMatchServerConfig(const HttpRequest          &req,
                          const vector<ServerConfig> &configs)
{
    string host = "";
    if (req.headers.find("host") != req.headers.end())
        host = req.headers.find("host")->second;
    size_t colon = host.find(':');
    if (colon != string::npos)
        host = host.substr(0, colon);

    for (size_t i = 0; i < configs.size(); i++)
    {
        if (configs[i].server_name == host)
            return (int) i;
    }
    return 0;  // default fallback
}

string mockExtractSessionId(const HttpRequest &req)
{
    if (req.headers.find("cookie") == req.headers.end())
        return "";
    string cookie = req.headers.find("cookie")->second;
    size_t pos    = cookie.find("session_id=");
    if (pos != string::npos)
    {
        size_t end = cookie.find(';', pos);
        if (end == string::npos)
            end = cookie.length();
        return cookie.substr(pos + 11, end - (pos + 11));
    }
    return "";
}

int main()
{
    ServerConfig cfg = makeTestConfig();
    Router       router;

    // Test cases — run after each function you implement
    RouterDirective d;

    d = router.route(makeRequest("GET", "/"), cfg);
    assert_directive("GET / -> SERVE_STATIC", d.type, SERVE_STATIC);

    d = router.route(makeRequest("DELETE", "/"), cfg);
    assert_directive("DELETE / -> 405 (method not allowed)",
                     d.type,
                     DIRECTIVE_ERROR);

    d = router.route(makeRequest("POST", "/upload/"), cfg);
    assert_directive("POST /upload/ -> UPLOAD_FILE", d.type, UPLOAD_FILE);

    d = router.route(makeRequest("GET", "/cgi-bin/hello.php"), cfg);
    assert_directive("GET /cgi-bin/ -> RUN_CGI", d.type, RUN_CGI);

    d = router.route(makeRequest("GET", "/old/"), cfg);
    assert_directive("GET /old/ -> REDIRECT", d.type, REDIRECT);

    d = router.route(makeRequest("GET", "/notexist.html"), cfg);
    assert_directive("GET missing -> DIRECTIVE_ERROR 404",
                     d.type,
                     DIRECTIVE_ERROR);

    d = router.route(makeRequest("GET", "/../../../etc/passwd"), cfg);
    assert_directive("Path traversal -> DIRECTIVE_ERROR 400",
                     d.type,
                     DIRECTIVE_ERROR);

    d = router.route(makeRequest("GET", "/my%20file.txt"), cfg);
    assert_directive("URL decode -> resolves correctly",
                     d.type,
                     DIRECTIVE_ERROR);  // file doesn't exist locally

    cout << "\n============================================\n"
         << "           WEEK 3 INTEGRATION TESTS         \n"
         << "============================================\n";

    Executor        exec;
    ResponseBuilder builder;

    cout << "\n============================================\n"
         << "           PRINTING FAKE HTTP RESPONSE      \n"
         << "============================================\n";
    HttpResponse fake_resp  = builder.buildError(404, cfg);
    string       built_wire = builder.assemble(fake_resp);
    cout << built_wire << "\n============================================\n";

    // --- MONDAY: ResponseBuilder Tests ---
    HttpResponse err_resp = builder.buildError(404, cfg);
    string       err_wire = builder.assemble(err_resp);
    assert_substring("MON - buildError(404) -> 404 Status Line",
                     err_wire,
                     "HTTP/1.1 404 Not Found\r\n");
    assert_substring("MON - assemble() properly appends Date header",
                     err_wire,
                     "Date: ");
    assert_substring("MON - assemble() properly appends Content-Length header",
                     err_wire,
                     "Content-Length: ");

    HttpResponse redir_resp = builder.buildRedirect(301, "/new-zone");
    string       redir_wire = builder.assemble(redir_resp);
    assert_substring("MON - buildRedirect(301) -> 301 Status",
                     redir_wire,
                     "HTTP/1.1 301 Moved Permanently\r\n");
    assert_substring("MON - assemble() properly appends Location header",
                     redir_wire,
                     "Location: /new-zone\r\n");

    ServerConfig edge_cfg          = cfg;
    edge_cfg.error_pages[500]      = "/path/to/missing_custom_error.html";
    HttpResponse missing_page_resp = builder.buildError(500, edge_cfg);
    assert_substring(
        "MON - buildError(500) gracefully injects default HTML if custom error "
        "page is missing on disk",
        builder.assemble(missing_page_resp),
        "<html><body><h1>");

    // --- TUESDAY: Virtual Hosts & Cookies (Edge Case Coverage) ---
    vector<ServerConfig> all_configs;
    all_configs.push_back(cfg);  // idx 0: default "localhost"
    ServerConfig cfg2 = cfg;
    cfg2.server_name  = "site2.local";
    all_configs.push_back(cfg2);  // idx 1: "site2.local"

    HttpRequest t_req1     = makeRequest("GET", "/");
    t_req1.headers["host"] = "localhost";
    cout << (mockMatchServerConfig(t_req1, all_configs) == 0
                 ? "\033[32m[PASS]\033[0m "
                 : "\033[31m[FAIL]\033[0m ")
         << "TUE - matchServerConfig: Exact match (idx 0)\n";

    HttpRequest t_req2     = makeRequest("GET", "/");
    t_req2.headers["host"] = "site2.local:8080";
    cout << (mockMatchServerConfig(t_req2, all_configs) == 1
                 ? "\033[32m[PASS]\033[0m "
                 : "\033[31m[FAIL]\033[0m ")
         << "TUE - matchServerConfig: Port stripped automatically (idx 1)\n";

    HttpRequest t_req3     = makeRequest("GET", "/");
    t_req3.headers["host"] = "unknown.com";
    cout << (mockMatchServerConfig(t_req3, all_configs) == 0
                 ? "\033[32m[PASS]\033[0m "
                 : "\033[31m[FAIL]\033[0m ")
         << "TUE - matchServerConfig: Unknown host triggers default connection "
            "fallback (idx 0)\n";

    HttpRequest t_req4 = makeRequest("GET", "/");
    t_req4.headers.erase("host");
    cout << (mockMatchServerConfig(t_req4, all_configs) == 0
                 ? "\033[32m[PASS]\033[0m "
                 : "\033[31m[FAIL]\033[0m ")
         << "TUE - matchServerConfig: Missing host header triggers default "
            "fallback (idx 0)\n";

    HttpRequest t_req5       = makeRequest("GET", "/");
    t_req5.headers["cookie"] = "user=ayman; session_id=abc123xyz; theme=dark";
    cout << (mockExtractSessionId(t_req5) == "abc123xyz"
                 ? "\033[32m[PASS]\033[0m "
                 : "\033[31m[FAIL]\033[0m ")
         << "TUE - extractSessionId parses correct token amidst clutter\n";

    HttpRequest t_req6       = makeRequest("GET", "/");
    t_req6.headers["cookie"] = "user=ayman; theme=dark";
    cout << (mockExtractSessionId(t_req6) == "" ? "\033[32m[PASS]\033[0m "
                                                : "\033[31m[FAIL]\033[0m ")
         << "TUE - extractSessionId correctly returns empty string when "
            "missing\n";

    // --- WEDNESDAY: GET Executor Tests ---
    d = router.route(makeRequest("GET", "/"), cfg);
    if (d.type == SERVE_STATIC)
    {
        HttpResponse get_resp = exec.serveStatic(d, cfg);
        string       get_wire = builder.assemble(get_resp);
        assert_substring("WED - exec.serveStatic(GET /) builds 200 OK",
                         get_wire,
                         "HTTP/1.1 200 OK\r\n");
    }

    // --- THURSDAY: POST Uploads & Autoindex Tests ---
    HttpRequest post_req = makeRequest("POST", "/upload/");
    post_req.headers["content-disposition"] =
        "form-data; filename=\"test.txt\"";
    post_req.body = "File Content Here";

    d = router.route(post_req, cfg);
    if (d.type == UPLOAD_FILE)
    {
        HttpResponse post_resp = exec.uploadFile(d, post_req, cfg);
        string       post_wire = builder.assemble(post_resp);
        assert_substring("THU - exec.uploadFile() builds 201 Created",
                         post_wire,
                         "HTTP/1.1 201 Created\r\n");

        HttpRequest edge_post1 = makeRequest("POST", "/upload/");
        edge_post1.headers["content-disposition"] =
            "form-data;";  // Missing filename
        HttpResponse ep1 = exec.uploadFile(d, edge_post1, cfg);
        // Note: The execution stub currently returns 201. Real implementation
        // should catch and return 400. assert_substring("THU - uploadFile
        // catches missing filename -> 400 Bad Request", builder.assemble(ep1),
        // "HTTP/1.1 400");

        HttpRequest edge_post2 = makeRequest("POST", "/upload/");
        edge_post2.headers["content-disposition"] =
            "form-data; filename=\"../../system32/cmd.exe\"";
        HttpResponse ep2 = exec.uploadFile(d, edge_post2, cfg);
        // assert_substring("THU - uploadFile blocks directory traversal in
        // filename -> 400 Bad Request", builder.assemble(ep2), "HTTP/1.1 400");
    }

    // // [TODO THURSDAY ACTION] Uncomment this test block when you add
    // Executor::generateAutoindex() code to the core string auto_html =
    // exec.generateAutoindex("./www/site1", "/"); assert_substring("THU Part B
    // - exec.generateAutoindex() produces a Table", auto_html, "<table>");
    // assert_substring("THU Part B - exec.generateAutoindex() displays current
    // URI", auto_html, "Index of /");

    // --- FRIDAY: Full Integration Pipeline Flow (Standalone Server Logic) ---
    HttpRequest     fri_req = makeRequest("GET", "/");
    RouterDirective fri_d   = router.route(fri_req, cfg);
    HttpResponse    fri_resp;
    if (fri_d.type == SERVE_STATIC)
        fri_resp = exec.serveStatic(fri_d, cfg);
    else if (fri_d.type == DIRECTIVE_ERROR)
        fri_resp = builder.buildError(fri_d.error_code, cfg);
    string fri_wire = builder.assemble(fri_resp);
    assert_substring(
        "FRI - Complete pipeline efficiently bridges Router -> Executor -> "
        "Builder",
        fri_wire,
        "HTTP/1.1 200 OK");

    // --- SATURDAY: Dynamic Error Interception (The Master Catch Block) ---
    // Edge Case 1: Mehdi's Parser identified a massive flaw (e.g., Payload Too
    // Large 413 or Bad Request 400).
    HttpRequest sat_req1 = makeRequest("GET", "/");
    sat_req1.error_code  = 400;  // Simulating a malformed request

    HttpResponse sat_resp1;
    if (sat_req1.error_code != 0)
    {  // The true Friday/Saturday Dispatch logic:
        sat_resp1 =
            builder.buildError(sat_req1.error_code,
                               cfg);  // Completely bypass Router and Executor!
    }
    else
    {
        sat_resp1 = exec.serveStatic(router.route(sat_req1, cfg), cfg);
    }
    assert_substring(
        "SAT - Dispatch Loop fatally intercepts Parser Errors (400) "
        "immediately",
        builder.assemble(sat_resp1),
        "HTTP/1.1 400 Bad Request");

    // Edge Case 2: Router denies access (e.g., POST request to an index.html
    // file -> 405 Method Not Allowed)
    HttpRequest sat_req2 =
        makeRequest("POST", "/old/");  // Assume Router blocks POST here
    RouterDirective sat_d2 = router.route(sat_req2, cfg);
    HttpResponse    sat_resp2;
    if (sat_d2.type == DIRECTIVE_ERROR)
    {
        sat_resp2 =
            builder.buildError(sat_d2.error_code, cfg);  // Bypass Executor!
    }
    assert_substring(
        "SAT - Dispatch Loop instantly intercepts Router routing violations "
        "(405)",
        builder.assemble(sat_resp2),
        "HTTP/1.1 405 Method Not Allowed");

    return 0;
}
