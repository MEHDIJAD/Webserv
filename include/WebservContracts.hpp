#ifndef WEBSERV_CONTRACTS_HPP
#define WEBSERV_CONTRACTS_HPP

#include "const.hpp"
#include "utils.hpp"

struct LocationBlock
{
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

    LocationBlock()
        : autoindex(false)
        , redirect_code(0)
    {
    }
};

struct LocationSorter
{
    bool operator()(const LocationBlock &a, const LocationBlock &b) const
    {
        return a.prefix.size() > b.prefix.size();
    }
};

struct ServerConfig
{
    string                host;
    int                   port;
    string                server_name;
    map<int, string>      error_pages;
    size_t                max_body_size;
    vector<LocationBlock> locations;

    ServerConfig()
        : port(8080)
        , max_body_size(1048576)
    {
    }
};

struct HttpRequest
{
    string              method;
    string              uri;
    string              query_string;
    string              version;
    map<string, string> headers;
    string              body;
    bool                is_complete;
    int                 error_code;
    int                 server_idx;

    HttpRequest()
        : is_complete(false)
        , error_code(0)
        , server_idx(0)
    {
    }
};

struct HttpResponse
{
    int                 status_code;
    string              status_text;
    map<string, string> headers;
    string              body;

    HttpResponse()
        : status_code(0)
    {
    }
};

enum ClientState
{
    READING_HEADERS,
    READING_BODY,
    EXECUTING_CGI,
    WRITING_RESPONSE,
};

enum DirectiveType
{
    SERVE_STATIC,
    SERVE_AUTOINDEX,
    UPLOAD_FILE,
    DELETE_FILE,
    RUN_CGI,
    REDIRECT,
    DIRECTIVE_ERROR
};

struct RouterDirective
{
    DirectiveType type;
    string        resolved_path;
    string        location_url;
    string        cgi_binary;
    string        allow_str;
    int           error_code;

    RouterDirective()
        : type(DIRECTIVE_ERROR)
        , error_code(500)
    {
    }

    RouterDirective(DirectiveType t, const string &p)
        : type(t)
        , resolved_path(p)
        , error_code(0)
    {
    }
};

struct ClientData
{
    int          fd;
    ClientState  state;
    string       recv_buffer;
    string       send_buffer;
    size_t       bytes_sent;
    HttpRequest  request;
    HttpResponse response;
    int          cgi_pid;
    int          cgi_stdout_fd;
    time_t       cgi_start;
    string       cgi_in_path;
    int          server_idx;

    ClientData()
        : fd(-1)
        , state(READING_HEADERS)
        , bytes_sent(0)
        , cgi_pid(0)
        , cgi_stdout_fd(-1)
        , cgi_start(0)
        , cgi_in_path("")
        , server_idx(0)
    {
    }
};

#endif
