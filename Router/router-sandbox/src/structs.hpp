#ifndef STRUCTS_HPP
#define STRUCTS_HPP

#include <string>
#include <vector>
#include <map>

using std::string;
using std::vector;
using std::map;

struct LocationBlock {
    string         prefix;
    vector<string> methods;
    string         root;
    bool           autoindex;
    string         index;
    string         upload_store;
    string         cgi_ext;
    string         cgi_binary;
    string         redirect_url;
    int            redirect_code;

    LocationBlock() : autoindex(false), redirect_code(0) {}
};

struct ServerConfig {
    string                host;
    int                   port;
    string                server_name;
    map<int, string>      error_pages;
    size_t                max_body_size;
    vector<LocationBlock> locations;

    ServerConfig() : port(8080), max_body_size(1048576) {}
};

struct HttpRequest {
    string              method;
    string              uri;
    string              query_string;
    string              version;
    map<string, string> headers;
    string              body;
    bool                is_complete;
    int                 error_code;
    int                 server_idx;

    HttpRequest() : is_complete(false), error_code(0), server_idx(0) {}
};

enum DirectiveType {
    SERVE_STATIC,
    SERVE_AUTOINDEX,
    UPLOAD_FILE,
    DELETE_FILE,
    RUN_CGI,
    REDIRECT,
    DIRECTIVE_ERROR
};

struct RouterDirective {
    DirectiveType type;
    string        resolved_path;
    string        location_url;
    string        cgi_binary;
    string        allow_str;
    int           error_code;

    RouterDirective() : type(DIRECTIVE_ERROR), error_code(500) {}
    RouterDirective(DirectiveType t, const string &p)
        : type(t), resolved_path(p), error_code(0) {}
};

#endif
