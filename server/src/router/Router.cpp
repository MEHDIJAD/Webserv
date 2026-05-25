/** @file Router.cpp @author Youssef */
#include "Router.hpp"

#include <sys/stat.h>

#include <cstddef>
#include <cstdlib>

RouterDirective Router::route(const HttpRequest  &req,
                              const ServerConfig &config)
{
    RouterDirective err;

    if (hasPathTraversal(req.uri))
    {
        err.error_code = 400;
        return err;
    }
    string decoded_uri = urlDecode(req.uri);

    if (hasPathTraversal(decoded_uri))
    {
        err.error_code = 400;
        return err;
    }

    const LocationBlock *loc = matchLocation(decoded_uri, config.locations);
    if (!loc)
    {
        err.error_code = 404;
        return err;
    }
    if (!checkMethod(req.method, loc->methods))
    {
        err.error_code = 405;
        // RFC 7231 §6.5.5 — MUST generate an Allow header in 405 response
        string allow;
        for (size_t i = 0; i < loc->methods.size(); i++)
        {
            if (i > 0)
                allow += ", ";
            allow += loc->methods[i];
        }
        err.allow_str = allow;
        return err;
    }
    if (loc->redirect_code != 0)
    {
        RouterDirective direct;
        direct.type         = REDIRECT;
        direct.location_url = loc->redirect_url;
        direct.error_code   = loc->redirect_code;
        return direct;
    }
    string resolved = resolvePath(loc->root, decoded_uri, loc->prefix);

    if (req.method == "POST" && !loc->upload_store.empty())
    {
        string store = loc->upload_store;
        if (!store.empty() && store[store.size() - 1] != '/')
            store += "/";
        return RouterDirective(UPLOAD_FILE, store);
    }

    if (!loc->cgi_ext.empty() && decoded_uri.size() >= loc->cgi_ext.size()
        && decoded_uri.substr(decoded_uri.size() - loc->cgi_ext.size())
               == loc->cgi_ext)
    {
        RouterDirective d(RUN_CGI, resolved);
        d.cgi_binary = loc->cgi_binary;
        return d;
    }

    if (access(resolved.c_str(), F_OK) != 0)
    {
        err.error_code = 404;
        return err;
    }
    if (access(resolved.c_str(), R_OK) != 0)
    {
        err.error_code = 403;
        return err;
    }

    struct stat st;
    if (stat(resolved.c_str(), &st) != 0)
    {
        err.error_code = 500;
        return err;
    }

    if (S_ISDIR(st.st_mode))
    {
        if (!loc->index.empty())
        {
            string      index_path = resolved + "/" + loc->index;
            struct stat idx_st;
            if (stat(index_path.c_str(), &idx_st) == 0)
                return RouterDirective(SERVE_STATIC, index_path);
        }
        if (loc->autoindex)
            return RouterDirective(SERVE_AUTOINDEX, resolved);
        err.error_code = 403;
        return err;
    }
    if (S_ISREG(st.st_mode))
    {
        if (req.method == "DELETE")
            return RouterDirective(DELETE_FILE, resolved);

        return RouterDirective(SERVE_STATIC, resolved);
    }
    err.error_code = 501;
    return err;
}

const LocationBlock *Router::matchLocation(const string                &uri,
                                           const vector<LocationBlock> &locs)
{
    for (size_t i = 0; i < locs.size(); i++)
    {
        if (uri.substr(0, locs[i].prefix.size()) == locs[i].prefix)
            return &locs[i];
    }
    return NULL;
}

bool Router::checkMethod(const string &method, const vector<string> &allowed)
{
    for (size_t i = 0; i < allowed.size(); i++)
    {
        if (method == allowed[i])
            return true;
    }
    return false;
}

string Router::urlDecode(const string &uri)
{
    string out;
    for (size_t i = 0; i < uri.size(); i++)
    {
        if (uri[i] == '%' && i + 2 < uri.size())
        {
            char hex[3] = {uri[i + 1], uri[i + 2], '\0'};
            out += static_cast<char>(std::strtol(hex, NULL, 16));
            i += 2;
        }
        else if (uri[i] == '+')
            out += ' ';
        else
            out += uri[i];
    }
    return out;
}

string Router::resolvePath(const string &root,
                           const string &uri,
                           const string &prefix)
{
    string relative = uri.substr(prefix.size());

    if (!root.empty() && root[root.size() - 1] == '/' && !relative.empty()
        && relative[0] == '/')
        relative = relative.substr(1);

    if (!root.empty() && root[root.size() - 1] != '/' && !relative.empty()
        && relative[0] != '/')
        return root + "/" + relative;

    return root + relative;
}

int Router::matchServerConfig(const HttpRequest          &req,
                              const vector<ServerConfig> &configs,
                              int                         current_idx)
{
    if (current_idx < 0 || current_idx >= (int) configs.size())
        return 0;

    int port = configs[current_idx].port;

    string                              host;
    map<string, string>::const_iterator it = req.headers.find("host");
    if (it != req.headers.end())
        host = it->second;

    size_t colon = host.find(':');
    if (colon != string::npos)
        host = host.substr(0, colon);

    // Find a config matching BOTH the port AND the server_name
    for (size_t i = 0; i < configs.size(); i++)
    {
        if (configs[i].port == port && configs[i].server_name == host)
            return (int) i;
    }

    // Fallback: first config with the same port (default server for that port)
    for (size_t i = 0; i < configs.size(); i++)
    {
        if (configs[i].port == port)
            return (int) i;
    }

    return current_idx;
}

bool Router::hasPathTraversal(const string &path)
{
    if (path.find("/../") != string::npos)
        return true;
    if (path.size() >= 3 && path.substr(path.size() - 3) == "/..")
        return true;
    if (path.find("%2E%2E") != string::npos)
        return true;
    if (path.find("%2e%2e") != string::npos)
        return true;
    if (path.find("..%2F") != string::npos)
        return true;
    if (path.find("..%2f") != string::npos)
        return true;
    return false;
}
