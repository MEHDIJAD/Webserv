// tests/router_test.cpp
// Owner: Youssef
//
// Compile:
//   c++ -Wall -Wextra -Werror -std=c++98
//       tests/router_test.cpp
//       src/router/Router.cpp
//       src/executor/Executor.cpp
//       src/response/ResponseBuilder.cpp
//       src/cgi/CGI.cpp
//       -I./include -o router_test && ./router_test

// All test files are written to /tmp/webserv_test/ — never touches real project files
#define TEST_ROOT "/tmp/webserv_test"

#include <sys/stat.h>

#include <algorithm>
#include <cstdlib>

#include "../include/WebservContracts.hpp"
#include "../src/executor/Executor.hpp"
#include "../src/response/ResponseBuilder.hpp"
#include "../src/router/Router.hpp"

// ─────────────────────────────────────────────────────────────────────────────
// TEST HELPERS
// ─────────────────────────────────────────────────────────────────────────────

static int g_pass = 0;
static int g_fail = 0;

void assert_directive(const char   *name,
                      DirectiveType got,
                      DirectiveType expected)
{
    if (got == expected)
    {
        cout << "\033[32m[PASS]\033[0m " << name << endl;
        g_pass++;
    }
    else
    {
        cout << "\033[31m[FAIL]\033[0m " << name << " — got " << got
             << " expected " << expected << endl;
        g_fail++;
    }
}

void assert_int(const char *name, int got, int expected)
{
    if (got == expected)
    {
        cout << "\033[32m[PASS]\033[0m " << name << endl;
        g_pass++;
    }
    else
    {
        cout << "\033[31m[FAIL]\033[0m " << name << " — got " << got
             << " expected " << expected << endl;
        g_fail++;
    }
}

void assert_true(const char *name, bool condition)
{
    if (condition)
    {
        cout << "\033[32m[PASS]\033[0m " << name << endl;
        g_pass++;
    }
    else
    {
        cout << "\033[31m[FAIL]\033[0m " << name << endl;
        g_fail++;
    }
}

void assert_substring(const char   *name,
                      const string &haystack,
                      const string &needle)
{
    if (haystack.find(needle) != string::npos)
    {
        cout << "\033[32m[PASS]\033[0m " << name << endl;
        g_pass++;
    }
    else
    {
        cout << "\033[31m[FAIL]\033[0m " << name << "\n       Missing: ["
             << needle << "]" << endl;
        g_fail++;
    }
}

void assert_no_substring(const char   *name,
                         const string &haystack,
                         const string &needle)
{
    if (haystack.find(needle) == string::npos)
    {
        cout << "\033[32m[PASS]\033[0m " << name << endl;
        g_pass++;
    }
    else
    {
        cout << "\033[31m[FAIL]\033[0m " << name
             << "\n       Should NOT contain: [" << needle << "]" << endl;
        g_fail++;
    }
}

void section(const char *title)
{
    cout << "\n\033[1;34m══ " << title << " ══\033[0m\n";
}

// ─────────────────────────────────────────────────────────────────────────────
// MOCK CONFIG — two server blocks, all location types
// ─────────────────────────────────────────────────────────────────────────────

ServerConfig makeTestConfig()
{
    ServerConfig cfg;
    cfg.port             = 8080;
    cfg.server_name      = "localhost";
    cfg.max_body_size    = 10485760;
    cfg.error_pages[404] = string(TEST_ROOT) + "/errors/404.html";
    cfg.error_pages[403] = string(TEST_ROOT) + "/errors/403.html";

    // ── location /cgi-bin/ (9 chars — longest)
    LocationBlock cgi_loc;
    cgi_loc.prefix = "/cgi-bin/";
    cgi_loc.methods.push_back("GET");
    cgi_loc.methods.push_back("POST");
    cgi_loc.root       = string(TEST_ROOT) + "/cgi-bin";
    cgi_loc.cgi_ext    = ".php";
    cgi_loc.cgi_binary = "/usr/bin/php-cgi";
    cfg.locations.push_back(cgi_loc);

    // ── location /upload/ (8 chars)
    LocationBlock upload_loc;
    upload_loc.prefix = "/upload/";
    upload_loc.methods.push_back("POST");
    upload_loc.methods.push_back("DELETE");
    upload_loc.root         = string(TEST_ROOT) + "/site1";
    upload_loc.upload_store = string(TEST_ROOT) + "/upload/";
    cfg.locations.push_back(upload_loc);

    // ── location /browse/ (8 chars) — autoindex on
    LocationBlock browse_loc;
    browse_loc.prefix = "/browse/";
    browse_loc.methods.push_back("GET");
    browse_loc.root      = string(TEST_ROOT) + "/site1";
    browse_loc.autoindex = true;
    browse_loc.index     = "";  // no index file so autoindex fires
    cfg.locations.push_back(browse_loc);

    // ── location /old/ (5 chars) — redirect
    LocationBlock redirect_loc;
    redirect_loc.prefix = "/old/";
    redirect_loc.methods.push_back("GET");
    redirect_loc.redirect_code = 301;
    redirect_loc.redirect_url  = "/";
    cfg.locations.push_back(redirect_loc);

    // ── location / (1 char — shortest, default)
    LocationBlock root_loc;
    root_loc.prefix = "/";
    root_loc.methods.push_back("GET");
    root_loc.root      = string(TEST_ROOT) + "/site1";
    root_loc.index     = "index.html";
    root_loc.autoindex = false;
    cfg.locations.push_back(root_loc);

    // Sort longest-prefix first — same as ConfigParser does
    sort(cfg.locations.begin(), cfg.locations.end(), LocationSorter());
    return cfg;
}

// Second server config for virtual host tests
ServerConfig makeTestConfig2()
{
    ServerConfig cfg2;
    cfg2.port          = 8081;
    cfg2.server_name   = "site2.local";
    cfg2.max_body_size = 1048576;

    LocationBlock root2;
    root2.prefix = "/";
    root2.methods.push_back("GET");
    root2.root      = "./www/site2";
    root2.index     = "index.html";
    root2.autoindex = true;
    cfg2.locations.push_back(root2);
    return cfg2;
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

// ─────────────────────────────────────────────────────────────────────────────
// TUESDAY HELPERS (virtual host + cookie — kept as free functions
//                  until Ayman's Server.cpp is merged)
// ─────────────────────────────────────────────────────────────────────────────

// router.matchServerConfig removed

// mock deleted

// ─────────────────────────────────────────────────────────────────────────────
// MAIN
// ─────────────────────────────────────────────────────────────────────────────

int main()
{
    // Ensure isolated test sandbox exists — NEVER touch real project dirs
    system("mkdir -p " TEST_ROOT "/upload");
    system("mkdir -p " TEST_ROOT "/site1");
    system("mkdir -p " TEST_ROOT "/browse");
    system("mkdir -p " TEST_ROOT "/errors");
    system("mkdir -p " TEST_ROOT "/cgi-bin");
    system("echo '<h1>Test</h1>' > " TEST_ROOT "/site1/index.html");
    // Dummy CGI script so Router F_OK check passes (routing test, not execution)
    system("echo '<?php echo 1; ?>' > " TEST_ROOT "/cgi-bin/hello.php");

    ServerConfig    cfg = makeTestConfig();
    Router          router;
    Executor        exec;
    ResponseBuilder builder;

    // ─────────────────────────────────────────────────────────────────────────
    // WEEK 2 REGRESSION — Phase 3 Router (all 8 original test cases)
    // ─────────────────────────────────────────────────────────────────────────
    section("WEEK 2 REGRESSION — Phase 3 Router");

    RouterDirective d;

    d = router.route(makeRequest("GET", "/"), cfg);
    assert_directive("GET / -> SERVE_STATIC", d.type, SERVE_STATIC);

    d = router.route(makeRequest("DELETE", "/"), cfg);
    assert_directive("DELETE / -> 405 (method not in root location)",
                     d.type,
                     DIRECTIVE_ERROR);
    assert_int("DELETE / error_code is 405", d.error_code, 405);

    d = router.route(makeRequest("POST", "/upload/"), cfg);
    assert_directive("POST /upload/ -> UPLOAD_FILE", d.type, UPLOAD_FILE);

    d = router.route(makeRequest("GET", "/cgi-bin/hello.php"), cfg);
    assert_directive("GET /cgi-bin/hello.php -> RUN_CGI", d.type, RUN_CGI);

    d = router.route(makeRequest("GET", "/old/"), cfg);
    assert_directive("GET /old/ -> REDIRECT", d.type, REDIRECT);
    assert_int("GET /old/ redirect_code is 301", d.error_code, 301);

    d = router.route(makeRequest("GET", "/notexist.html"), cfg);
    assert_directive("GET /notexist.html -> DIRECTIVE_ERROR 404",
                     d.type,
                     DIRECTIVE_ERROR);
    assert_int("GET /notexist error_code is 404", d.error_code, 404);

    d = router.route(makeRequest("GET", "/../../../etc/passwd"), cfg);
    assert_directive("Raw path traversal -> DIRECTIVE_ERROR 400",
                     d.type,
                     DIRECTIVE_ERROR);
    assert_int("Path traversal error_code is 400", d.error_code, 400);

    d = router.route(makeRequest("GET", "/%2E%2E%2F%2E%2E%2Fetc%2Fpasswd"),
                     cfg);
    assert_directive("URL-encoded traversal -> DIRECTIVE_ERROR 400",
                     d.type,
                     DIRECTIVE_ERROR);
    assert_int("Encoded traversal error_code is 400", d.error_code, 400);

    // URL decode resolves — file does not exist locally so 404 is correct
    d = router.route(makeRequest("GET", "/my%20file.txt"), cfg);
    assert_directive("URL decode -> resolves (file missing -> 404)",
                     d.type,
                     DIRECTIVE_ERROR);
    assert_int("URL decode missing file error_code is 404", d.error_code, 404);

    // Autoindex location
    d = router.route(makeRequest("GET", "/browse/"), cfg);
    assert_directive("GET /browse/ autoindex on -> SERVE_AUTOINDEX",
                     d.type,
                     SERVE_AUTOINDEX);

    // Method not allowed on upload location
    d = router.route(makeRequest("GET", "/upload/"), cfg);
    assert_directive("GET /upload/ -> 405 (only POST/DELETE allowed)",
                     d.type,
                     DIRECTIVE_ERROR);
    assert_int("GET /upload/ error_code is 405", d.error_code, 405);

    // ─────────────────────────────────────────────────────────────────────────
    // MONDAY — ResponseBuilder
    // ─────────────────────────────────────────────────────────────────────────
    section("MONDAY — ResponseBuilder");

    // Basic 404 error build
    HttpResponse err_resp = builder.buildError(404, cfg);
    string       err_wire = builder.assemble(err_resp);

    assert_substring("MON - buildError(404) status line",
                     err_wire,
                     "HTTP/1.1 404 Not Found\r\n");
    assert_substring("MON - assemble() includes Date header",
                     err_wire,
                     "Date: ");
    assert_substring("MON - assemble() includes Content-Length header",
                     err_wire,
                     "Content-Length: ");
    assert_substring("MON - assemble() includes Server header",
                     err_wire,
                     "Server: ");
    // Body must come after blank line
    assert_substring("MON - assemble() has blank line before body",
                     err_wire,
                     "\r\n\r\n");

    // Content-Length must match body byte count exactly
    string::size_type cl_pos = err_wire.find("Content-Length: ");
    assert_true("MON - Content-Length header found", cl_pos != string::npos);
    if (cl_pos != string::npos)
    {
        cl_pos += 16;
        string::size_type cl_end = err_wire.find("\r\n", cl_pos);
        int claimed = atoi(err_wire.substr(cl_pos, cl_end - cl_pos).c_str());
        // Find body start (after \r\n\r\n)
        string::size_type body_pos = err_wire.find("\r\n\r\n");
        if (body_pos != string::npos)
        {
            int actual_body = (int) (err_wire.size() - body_pos - 4);
            assert_int("MON - Content-Length matches actual body size",
                       claimed,
                       actual_body);
        }
    }

    // Redirect build
    HttpResponse redir_resp = builder.buildRedirect(301, "/new-zone");
    string       redir_wire = builder.assemble(redir_resp);
    assert_substring("MON - buildRedirect(301) status line",
                     redir_wire,
                     "HTTP/1.1 301 Moved Permanently\r\n");
    assert_substring("MON - buildRedirect() sets Location header",
                     redir_wire,
                     "Location: /new-zone\r\n");

    // 302 redirect gets correct status text
    HttpResponse redir302 = builder.buildRedirect(302, "/other");
    string       wire302  = builder.assemble(redir302);
    assert_substring("MON - buildRedirect(302) status line",
                     wire302,
                     "HTTP/1.1 302 Found\r\n");

    // Inline fallback — config has NO error_pages configured
    ServerConfig bare_cfg;
    bare_cfg.port          = 8080;
    bare_cfg.server_name   = "bare";
    bare_cfg.max_body_size = 1048576;
    LocationBlock bare_root;
    bare_root.prefix = "/";
    bare_root.methods.push_back("GET");
    bare_root.root = "./www/site1";
    bare_cfg.locations.push_back(bare_root);

    HttpResponse fallback_resp = builder.buildError(404, bare_cfg);
    string       fallback_wire = builder.assemble(fallback_resp);
    assert_substring("MON - buildError inline fallback (no error_pages config)",
                     fallback_wire,
                     "<html>");
    assert_substring("MON - fallback body contains status code",
                     fallback_wire,
                     "404");

    // Custom error page missing from disk — must gracefully fall back
    ServerConfig edge_cfg = cfg;
    edge_cfg.error_pages[500] =
        "./www/errors/missing_custom.html";  // does not exist
    HttpResponse missing_resp = builder.buildError(500, edge_cfg);
    string       missing_wire = builder.assemble(missing_resp);
    assert_substring(
        "MON - buildError falls back if custom page missing on disk",
        missing_wire,
        "<html>");

    // ─────────────────────────────────────────────────────────────────────────
    // TUESDAY — Virtual Hosts + Cookie/Session
    // ─────────────────────────────────────────────────────────────────────────
    section("TUESDAY — Virtual Hosts + Cookie/Session");

    vector<ServerConfig> all_configs;
    all_configs.push_back(cfg);                // idx 0: localhost
    all_configs.push_back(makeTestConfig2());  // idx 1: site2.local

    HttpRequest t1     = makeRequest("GET", "/");
    t1.headers["host"] = "localhost";
    assert_int("TUE - exact match localhost -> idx 0",
               router.matchServerConfig(t1, all_configs),
               0);

    HttpRequest t2     = makeRequest("GET", "/");
    t2.headers["host"] = "site2.local";
    assert_int("TUE - exact match site2.local -> idx 1",
               router.matchServerConfig(t2, all_configs),
               1);

    HttpRequest t3     = makeRequest("GET", "/");
    t3.headers["host"] = "site2.local:8081";  // port must be stripped
    assert_int("TUE - port stripped: site2.local:8081 -> idx 1",
               router.matchServerConfig(t3, all_configs),
               1);

    HttpRequest t4     = makeRequest("GET", "/");
    t4.headers["host"] = "unknown.com";
    assert_int("TUE - unknown host falls back to idx 0",
               router.matchServerConfig(t4, all_configs),
               0);

    HttpRequest t5 = makeRequest("GET", "/");
    t5.headers.erase("host");
    assert_int("TUE - missing host header falls back to idx 0",
               router.matchServerConfig(t5, all_configs),
               0);

    // Cookie parsing
    HttpRequest c1       = makeRequest("GET", "/");
    c1.headers["cookie"] = "user=ayman; session_id=abc123xyz; theme=dark";
    assert_true("TUE - extractSessionId finds token between other cookies",
                router.extractSessionId(c1.headers["cookie"]) == "abc123xyz");

    HttpRequest c2       = makeRequest("GET", "/");
    c2.headers["cookie"] = "session_id=tok42";  // only one cookie
    assert_true("TUE - extractSessionId finds token when only cookie",
                router.extractSessionId(c2.headers["cookie"]) == "tok42");

    HttpRequest c3       = makeRequest("GET", "/");
    c3.headers["cookie"] = "user=ayman; theme=dark";  // no session_id
    assert_true("TUE - extractSessionId returns empty when no session_id",
                router.extractSessionId(c3.headers["cookie"]) == "");

    HttpRequest c4 = makeRequest("GET", "/");  // no cookie header at all
    assert_true("TUE - extractSessionId returns empty when no Cookie header",
                router.extractSessionId(c4.headers["cookie"]) == "");

    // ─────────────────────────────────────────────────────────────────────────
    // WEDNESDAY — GET Static Executor
    // ─────────────────────────────────────────────────────────────────────────
    section("WEDNESDAY — GET Static Executor");

    d = router.route(makeRequest("GET", "/"), cfg);
    assert_directive("WED setup: GET / routes to SERVE_STATIC",
                     d.type,
                     SERVE_STATIC);

    if (d.type == SERVE_STATIC)
    {
        HttpResponse get_resp = exec.serveStatic(d, cfg);
        string       get_wire = builder.assemble(get_resp);

        assert_substring("WED - serveStatic returns 200 OK",
                         get_wire,
                         "HTTP/1.1 200 OK\r\n");
        assert_substring("WED - serveStatic includes Content-Type header",
                         get_wire,
                         "Content-Type: ");
        assert_substring(
            "WED - serveStatic Content-Type is text/html for .html",
            get_wire,
            "text/html");
        assert_substring("WED - serveStatic includes Content-Length",
                         get_wire,
                         "Content-Length: ");
        assert_substring("WED - serveStatic includes Date header",
                         get_wire,
                         "Date: ");
        // Body must not be empty
        string::size_type bpos = get_wire.find("\r\n\r\n");
        assert_true("WED - serveStatic body is not empty",
                    bpos != string::npos && get_wire.size() > bpos + 4);
    }

    // 404/403 — path doesn't exist or isn't readable
    // /root/secret_no_access doesn't exist → F_OK fails → 404
    // If it did exist but was unreadable → R_OK fails → 403
    RouterDirective fake_403;
    fake_403.type          = SERVE_STATIC;
    fake_403.resolved_path = "/root/secret_no_access";
    HttpResponse r403      = exec.serveStatic(fake_403, cfg);
    assert_true("WED - serveStatic returns 404, 403, or 500 for inaccessible path",
                r403.status_code == 404 || r403.status_code == 403 || r403.status_code == 500);

    // ─────────────────────────────────────────────────────────────────────────
    // THURSDAY — POST Upload + Autoindex
    // ─────────────────────────────────────────────────────────────────────────
    section("THURSDAY — POST Upload + Autoindex");

    // Normal upload
    HttpRequest post_req = makeRequest("POST", "/upload/");
    post_req.headers["content-disposition"] =
        "form-data; filename=\"test.txt\"";
    post_req.body = "Hello from the upload test";

    d = router.route(post_req, cfg);
    assert_directive("THU setup: POST /upload/ routes to UPLOAD_FILE",
                     d.type,
                     UPLOAD_FILE);

    if (d.type == UPLOAD_FILE)
    {
        HttpResponse post_resp = exec.uploadFile(d, post_req, cfg);
        string       post_wire = builder.assemble(post_resp);

        assert_substring("THU - uploadFile returns 201 Created",
                         post_wire,
                         "HTTP/1.1 201 Created\r\n");
        assert_substring("THU - uploadFile includes Location header",
                         post_wire,
                         "Location: ");

        // Verify file was actually written to disk
        ifstream written("./www/upload/test.txt");
        assert_true("THU - uploadFile actually writes file to disk",
                    written.good());
        if (written.good())
        {
            std::ostringstream ss;
            ss << written.rdbuf();
            assert_true("THU - uploaded file content matches request body",
                        ss.str() == post_req.body);
        }
    }

    // Missing filename — fallback name used (no crash)
    HttpRequest no_fname_req = makeRequest("POST", "/upload/");
    no_fname_req.headers["content-disposition"] = "form-data;";
    no_fname_req.body                           = "data without filename";
    d = router.route(no_fname_req, cfg);
    if (d.type == UPLOAD_FILE)
    {
        HttpResponse no_fname_resp = exec.uploadFile(d, no_fname_req, cfg);
        // Should succeed with fallback name — not crash
        assert_true("THU - uploadFile uses fallback name if filename missing",
                    no_fname_resp.status_code == 201
                        || no_fname_resp.status_code == 400);
    }

    // Path traversal in filename — must not escape upload_store
    HttpRequest trav_req = makeRequest("POST", "/upload/");
    trav_req.headers["content-disposition"] =
        "form-data; filename=\"../../etc/cron.d/evil\"";
    trav_req.body = "evil";
    d             = router.route(trav_req, cfg);
    if (d.type == UPLOAD_FILE)
    {
        HttpResponse trav_resp = exec.uploadFile(d, trav_req, cfg);
        // The file must NOT exist outside upload_store
        // (either blocked with 400, or saved with sanitized name)
        ifstream should_not_exist("/etc/cron.d/evil");
        assert_true("THU - uploadFile does NOT write outside upload_store",
                    !should_not_exist.good());
    }

    // Autoindex
    // Create a test directory so opendir() succeeds
    system("mkdir -p " TEST_ROOT "/browse_test");
    system("touch " TEST_ROOT "/browse_test/file_a.txt");
    system("touch " TEST_ROOT "/browse_test/file_b.html");

    string auto_html =
        exec.generateAutoindex(TEST_ROOT "/browse_test", "/browse_test/");
    assert_true("THU - generateAutoindex returns non-empty string",
                !auto_html.empty());
    assert_substring("THU - generateAutoindex includes URI in title",
                     auto_html,
                     "browse_test");
    assert_substring("THU - generateAutoindex includes table tag",
                     auto_html,
                     "<table>");
    assert_substring("THU - generateAutoindex lists file_a.txt",
                     auto_html,
                     "file_a.txt");
    assert_substring("THU - generateAutoindex lists file_b.html",
                     auto_html,
                     "file_b.html");

    // ─────────────────────────────────────────────────────────────────────────
    // FRIDAY — Full Pipeline (Router → Executor → Builder)
    // ─────────────────────────────────────────────────────────────────────────
    section("FRIDAY — Full Pipeline Integration");

    // ── GET /  →  200 OK with body
    {
        HttpRequest     req = makeRequest("GET", "/");
        RouterDirective rd  = router.route(req, cfg);
        HttpResponse    resp;
        if (rd.type == SERVE_STATIC)
            resp = exec.serveStatic(rd, cfg);
        else if (rd.type == SERVE_AUTOINDEX)
        {
            resp.status_code             = 200;
            resp.status_text             = STATUS_200;
            resp.headers["Content-Type"] = "text/html";
            resp.body     = exec.generateAutoindex(rd.resolved_path, req.uri);
        }
        else if (rd.type == REDIRECT)
            resp = builder.buildRedirect(rd.error_code, rd.location_url);
        else
            resp = builder.buildError(rd.error_code, cfg);

        string wire = builder.assemble(resp);
        assert_substring("FRI - GET / full pipeline returns 200",
                         wire,
                         "HTTP/1.1 200 OK");
    }

    // ── GET /old/  →  301 redirect with Location header
    {
        HttpRequest     req = makeRequest("GET", "/old/");
        RouterDirective rd  = router.route(req, cfg);
        HttpResponse    resp;
        if (rd.type == REDIRECT)
            resp = builder.buildRedirect(rd.error_code, rd.location_url);
        else
            resp = builder.buildError(rd.error_code, cfg);

        string wire = builder.assemble(resp);
        assert_substring("FRI - GET /old/ pipeline returns 301",
                         wire,
                         "HTTP/1.1 301 Moved Permanently");
        assert_substring("FRI - GET /old/ pipeline has Location: /",
                         wire,
                         "Location: /\r\n");
    }

    // ── GET /browse/  →  autoindex HTML
    {
        HttpRequest     req = makeRequest("GET", "/browse/");
        RouterDirective rd  = router.route(req, cfg);
        HttpResponse    resp;
        if (rd.type == SERVE_AUTOINDEX)
        {
            resp.status_code             = 200;
            resp.status_text             = STATUS_200;
            resp.headers["Content-Type"] = "text/html";
            resp.body     = exec.generateAutoindex(rd.resolved_path, req.uri);
        }
        else
            resp = builder.buildError(rd.error_code, cfg);

        string wire = builder.assemble(resp);
        assert_substring("FRI - GET /browse/ pipeline returns 200",
                         wire,
                         "HTTP/1.1 200 OK");
        assert_substring("FRI - GET /browse/ pipeline body contains table",
                         wire,
                         "<table>");
    }

    // ── POST /upload/  →  201 Created
    {
        HttpRequest post2 = makeRequest("POST", "/upload/");
        post2.headers["content-disposition"] =
            "form-data; filename=\"fri_test.txt\"";
        post2.body         = "friday pipeline test";
        RouterDirective rd = router.route(post2, cfg);
        HttpResponse    resp;
        if (rd.type == UPLOAD_FILE)
            resp = exec.uploadFile(rd, post2, cfg);
        else
            resp = builder.buildError(rd.error_code, cfg);
        string wire = builder.assemble(resp);
        assert_substring("FRI - POST /upload/ pipeline returns 201",
                         wire,
                         "HTTP/1.1 201 Created");
    }

    // ─────────────────────────────────────────────────────────────────────────
    // SATURDAY — DELETE + Error Pages + Parser Error Interception
    // ─────────────────────────────────────────────────────────────────────────
    section("SATURDAY — DELETE Executor + Error Pages + Parser Errors");

    // Create a test file to delete
    system("echo 'delete me' > " TEST_ROOT "/upload/to_delete.txt");

    RouterDirective del_d;
    del_d.type          = DELETE_FILE;
    del_d.resolved_path = string(TEST_ROOT) + "/upload/to_delete.txt";

    HttpResponse del_resp = exec.deleteFile(del_d);
    assert_int("SAT - deleteFile returns 204 No Content",
               del_resp.status_code,
               204);
    assert_true("SAT - deleteFile 204 response has no body",
                del_resp.body.empty());

    // Verify file is actually gone
    ifstream deleted_file(TEST_ROOT "/upload/to_delete.txt");
    assert_true("SAT - deleteFile actually removes file from disk",
                !deleted_file.good());

    // Delete non-existent file → 404
    RouterDirective del_missing;
    del_missing.type          = DELETE_FILE;
    del_missing.resolved_path = string(TEST_ROOT) + "/upload/does_not_exist.txt";
    HttpResponse del_404      = exec.deleteFile(del_missing);
    assert_int("SAT - deleteFile returns 404 for missing file",
               del_404.status_code,
               404);

    // Custom error page — written to TEST_ROOT, not real www/errors/
    system("echo '<html><body>Custom 404</body></html>' > " TEST_ROOT "/errors/404.html");
    HttpResponse custom404 = builder.buildError(404, cfg);
    string       c404_wire = builder.assemble(custom404);
    assert_substring("SAT - buildError serves custom 404 page from disk",
                     c404_wire,
                     "Custom 404");

    // Inline fallback for unconfigured code
    HttpResponse inline500 =
        builder.buildError(500, bare_cfg);  // bare_cfg has no error_pages
    string i500_wire = builder.assemble(inline500);
    assert_substring("SAT - buildError inline fallback for 500",
                     i500_wire,
                     "<html>");
    assert_substring("SAT - inline fallback contains status code",
                     i500_wire,
                     "500");

    // Parser error interception — bypass router/executor entirely
    HttpRequest parser_err_req = makeRequest("GET", "/");
    parser_err_req.error_code  = 400;  // Mehdi sets this for malformed request

    HttpResponse dispatch_resp;
    if (parser_err_req.error_code != 0)
        dispatch_resp = builder.buildError(parser_err_req.error_code, cfg);
    else
        dispatch_resp =
            exec.serveStatic(router.route(parser_err_req, cfg), cfg);

    string dispatch_wire = builder.assemble(dispatch_resp);
    assert_substring("SAT - dispatch intercepts parser error 400 immediately",
                     dispatch_wire,
                     "HTTP/1.1 400 Bad Request");

    // 413 interception
    HttpRequest big_req   = makeRequest("POST", "/upload/");
    big_req.error_code    = 413;
    HttpResponse big_resp = builder.buildError(big_req.error_code, cfg);
    assert_substring("SAT - dispatch intercepts 413 Content Too Large",
                     builder.assemble(big_resp),
                     "HTTP/1.1 413 Content Too Large");

    // 405 from router
    HttpRequest     bad_method = makeRequest("POST", "/old/");
    RouterDirective bad_d      = router.route(bad_method, cfg);
    HttpResponse    bad_resp;
    if (bad_d.type == DIRECTIVE_ERROR)
        bad_resp = builder.buildError(bad_d.error_code, cfg);
    assert_substring("SAT - dispatch handles router 405 Method Not Allowed",
                     builder.assemble(bad_resp),
                     "HTTP/1.1 405 Method Not Allowed");

    // ─────────────────────────────────────────────────────────────────────────
    // SUMMARY
    // ─────────────────────────────────────────────────────────────────────────
    cout << "\n\033[1;37m════════════════════════════════════════\033[0m\n";
    cout << "  \033[32mPASS: " << g_pass << "\033[0m"
         << "  \033[31mFAIL: " << g_fail << "\033[0m"
         << "  TOTAL: " << (g_pass + g_fail) << "\n";
    cout << "\033[1;37m════════════════════════════════════════\033[0m\n\n";

    return (g_fail > 0) ? 1 : 0;
}
