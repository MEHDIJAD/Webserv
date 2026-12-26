#include <iostream>
#include <algorithm>
#include "Router.hpp"

#define RESET   "\033[0m"
#define BOLD    "\033[1m"
#define DIM     "\033[2m"
#define RED     "\033[31m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"
#define CYAN    "\033[36m"
#define BLUE    "\033[34m"
#define MAGENTA "\033[35m"
#define WHITE   "\033[97m"

// ── helpers ──────────────────────────────────────────────────────────────────

static bool locSorter(const LocationBlock &a, const LocationBlock &b)
{
    return a.prefix.size() > b.prefix.size(); // longest prefix first
}

static LocationBlock makeLocation(const string         &prefix,
                                  const string         &root,
                                  const vector<string> &methods,
                                  bool                  autoindex  = false,
                                  const string         &index      = "",
                                  const string         &upload     = "",
                                  const string         &cgi_ext    = "",
                                  const string         &cgi_bin    = "",
                                  int                   redir_code = 0,
                                  const string         &redir_url  = "")
{
    LocationBlock loc;
    loc.prefix        = prefix;
    loc.root          = root;
    loc.methods       = methods;
    loc.autoindex     = autoindex;
    loc.index         = index;
    loc.upload_store  = upload;
    loc.cgi_ext       = cgi_ext;
    loc.cgi_binary    = cgi_bin;
    loc.redirect_code = redir_code;
    loc.redirect_url  = redir_url;
    return loc;
}

static ServerConfig buildConfig()
{
    ServerConfig cfg;
    cfg.port        = 8080;
    cfg.server_name = "localhost";

    vector<string> get;        get.push_back("GET");
    vector<string> get_post;   get_post.push_back("GET");   get_post.push_back("POST");
    vector<string> get_delete; get_delete.push_back("GET"); get_delete.push_back("DELETE");
    vector<string> all;        all.push_back("GET"); all.push_back("POST"); all.push_back("DELETE");

    // /uploads/  — POST + GET, upload_store set
    cfg.locations.push_back(makeLocation("/uploads/", "./uploads", get_post,
                                         false, "", "./uploads/"));

    // /cgi-bin/  — GET + POST, CGI .py
    cfg.locations.push_back(makeLocation("/cgi-bin/", "./www/cgi-bin", get_post,
                                         false, "", "", ".py", "/usr/bin/python3"));

    // /redirect/ — 301 redirect to /index.html
    cfg.locations.push_back(makeLocation("/redirect/", "", get,
                                         false, "", "", "", "", 301, "/index.html"));

    // /files/    — GET + DELETE, autoindex on
    cfg.locations.push_back(makeLocation("/files/", "./www", get_delete, true));

    // /api/      — GET POST DELETE
    cfg.locations.push_back(makeLocation("/api/", "./www/api", all));

    // /          — GET only, index file
    cfg.locations.push_back(makeLocation("/", "./www", get,
                                         false, "index.html"));

    // sort longest prefix first (ConfigParser does this in the real project)
    std::sort(cfg.locations.begin(), cfg.locations.end(), locSorter);

    return cfg;
}

// ── print helpers ─────────────────────────────────────────────────────────────

static const char *typeName(DirectiveType t)
{
    switch (t)
    {
        case SERVE_STATIC:    return "SERVE_STATIC";
        case SERVE_AUTOINDEX: return "SERVE_AUTOINDEX";
        case UPLOAD_FILE:     return "UPLOAD_FILE";
        case DELETE_FILE:     return "DELETE_FILE";
        case RUN_CGI:         return "RUN_CGI";
        case REDIRECT:        return "REDIRECT";
        default:              return "DIRECTIVE_ERROR";
    }
}

static void printResult(const RouterDirective &d)
{
    if (d.type == DIRECTIVE_ERROR)
    {
        std::cout << RED << BOLD << "[ERROR " << d.error_code << "]" << RESET;
        if (d.error_code == 400)
            std::cout << "  path traversal detected";
        else if (d.error_code == 404)
            std::cout << "  not found";
        else if (d.error_code == 403)
            std::cout << "  forbidden";
        else if (d.error_code == 405)
            std::cout << "  method not allowed — Allow: " << YELLOW << d.allow_str << RESET;
        std::cout << std::endl;
        return;
    }

    if (d.type == REDIRECT)
    {
        std::cout << YELLOW << BOLD << "[REDIRECT " << d.error_code << "]" << RESET
                  << "  → " << CYAN << d.location_url << RESET << std::endl;
        return;
    }

    const char *color = GREEN;
    if (d.type == DELETE_FILE)  color = RED;
    if (d.type == RUN_CGI)      color = MAGENTA;
    if (d.type == UPLOAD_FILE)  color = BLUE;

    std::cout << color << BOLD << "[" << typeName(d.type) << "]" << RESET
              << "  " << d.resolved_path;

    if (d.type == RUN_CGI)
        std::cout << DIM << "  (binary: " << d.cgi_binary << ")" << RESET;

    std::cout << std::endl;
}

static void printLocations(const ServerConfig &cfg)
{
    std::cout << DIM << "\nLocation blocks (sorted longest-prefix first):\n" << RESET;
    for (size_t i = 0; i < cfg.locations.size(); i++)
    {
        const LocationBlock &l = cfg.locations[i];
        std::cout << DIM << "  [" << i << "] " << CYAN << l.prefix << RESET
                  << DIM << "  root=" << l.root;
        for (size_t m = 0; m < l.methods.size(); m++)
            std::cout << "  " << l.methods[m];
        if (l.redirect_code)
            std::cout << "  →" << l.redirect_code << " " << l.redirect_url;
        if (!l.cgi_ext.empty())
            std::cout << "  cgi=" << l.cgi_ext;
        if (!l.upload_store.empty())
            std::cout << "  upload=" << l.upload_store;
        if (l.autoindex)
            std::cout << "  autoindex=on";
        if (!l.index.empty())
            std::cout << "  index=" << l.index;
        std::cout << RESET << "\n";
    }
    std::cout << std::endl;
}

// ── main ──────────────────────────────────────────────────────────────────────

int main(int argc, char *argv[])
{
    std::cout << BOLD << CYAN
              << "==============================\n"
              << "  Router Sandbox\n"
              << "==============================\n" << RESET;

    ServerConfig cfg = buildConfig();
    printLocations(cfg);

    if (argc == 1)
    {
        // run all built-in test cases
        struct { const char *method; const char *uri; const char *label; } tests[] = {
            { "GET",    "/index.html",          "serve static file" },
            { "GET",    "/about.html",          "serve another file" },
            { "GET",    "/",                    "directory → index file" },
            { "GET",    "/files/",              "directory → autoindex" },
            { "POST",   "/uploads/photo.jpg",   "upload file" },
            { "GET",    "/cgi-bin/hello.py",    "run CGI script" },
            { "GET",    "/redirect/anything",   "301 redirect" },
            { "DELETE", "/files/old.html",      "delete file (404 — not on disk)" },
            { "DELETE", "/index.html",          "DELETE not allowed on /" },
            { "POST",   "/index.html",          "POST not allowed on /" },
            { "GET",    "/../etc/passwd",        "path traversal raw" },
            { "GET",    "/%2E%2E/etc/passwd",   "path traversal encoded" },
            { "GET",    "/nonexistent.html",    "file not found" },
            { "GET",    "/api/users",           "api route" },
            { NULL, NULL, NULL }
        };

        for (int i = 0; tests[i].method != NULL; i++)
        {
            HttpRequest req;
            req.method = tests[i].method;
            req.uri    = tests[i].uri;

            std::cout << WHITE << tests[i].method << RESET
                      << "  " << YELLOW << tests[i].uri << RESET
                      << DIM << "  (" << tests[i].label << ")" << RESET << "\n";

            Router          router;
            RouterDirective d = router.route(req, cfg);
            std::cout << "  → ";
            printResult(d);
            std::cout << "\n";
        }
    }
    else if (argc == 3)
    {
        // single test: ./router METHOD URI
        HttpRequest req;
        req.method = argv[1];
        req.uri    = argv[2];

        std::cout << WHITE << req.method << RESET
                  << "  " << YELLOW << req.uri << RESET << "\n  → ";

        Router          router;
        RouterDirective d = router.route(req, cfg);
        printResult(d);
    }
    else
    {
        std::cout << "Usage:\n"
                  << "  ./router              # run all tests\n"
                  << "  ./router METHOD URI   # test one route\n"
                  << "Examples:\n"
                  << "  ./router GET /index.html\n"
                  << "  ./router POST /uploads/file.txt\n"
                  << "  ./router GET /../etc/passwd\n";
    }

    return 0;
}
