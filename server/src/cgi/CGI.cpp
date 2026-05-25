#include "CGI.hpp"

#include <climits>
#include <cstdlib>
#include <cstring>
#include <sstream>

#include "../../include/utils.hpp"

char **CGI::buildEnvp(const HttpRequest     &req,
                      const RouterDirective &d,
                      const ServerConfig    &cfg)
{
    vector<string> env;

    env.push_back("GATEWAY_INTERFACE=CGI/1.1");
    env.push_back("SERVER_SOFTWARE=webserv/1.0");
    env.push_back("REQUEST_METHOD=" + req.method);
    env.push_back("SERVER_PROTOCOL=" + req.version);
    env.push_back("QUERY_STRING=" + req.query_string);
    env.push_back("PATH_INFO=" + req.uri);
    env.push_back("SERVER_NAME=" + cfg.server_name);
    env.push_back("SERVER_PORT=" + itoa98(cfg.port));
    env.push_back("REMOTE_ADDR=127.0.0.1");
    env.push_back("REQUEST_URI=" + req.uri);

    char   abs_buf[PATH_MAX];
    string script_abs = d.resolved_path;
    if (realpath(d.resolved_path.c_str(), abs_buf) != NULL)
        script_abs = string(abs_buf);
    env.push_back("SCRIPT_FILENAME=" + script_abs);
    env.push_back("SCRIPT_NAME=" + req.uri);
    env.push_back("REDIRECT_STATUS=200");

    if (req.method == "POST")
        env.push_back("CONTENT_LENGTH=" + itoa98(req.body.size()));
    else
        env.push_back("CONTENT_LENGTH=0");

    map<string, string>::const_iterator ct = req.headers.find("content-type");
    if (ct != req.headers.end())
        env.push_back("CONTENT_TYPE=" + ct->second);

    for (map<string, string>::const_iterator it = req.headers.begin();
         it != req.headers.end();
         ++it)
    {
        if (it->first == "authorization")
            continue;
        if (it->first == "content-type" || it->first == "content-length")
            continue;

        string key = "HTTP_";
        for (size_t i = 0; i < it->first.size(); i++)
        {
            char c = it->first[i];
            if (c == '-')
                key += '_';
            else if (c >= 'a' && c <= 'z')
                key += (char) (c - 32);
            else
                key += c;
        }
        env.push_back(key + "=" + it->second);
    }
    char **envp = new char *[env.size() + 1];
    for (size_t i = 0; i < env.size(); i++)
    {
        envp[i] = new char[env[i].size() + 1];
        std::strcpy(envp[i], env[i].c_str());
    }
    envp[env.size()] = NULL;
    return envp;
}

void CGI::freeEnvp(char **envp)
{
    if (!envp)
        return;
    for (int i = 0; envp[i]; i++)
        delete[] envp[i];
    delete[] envp;
}

HttpResponse CGI::parseCgiOutput(const string &raw)
{
    HttpResponse r;
    r.status_code = 200;
    r.status_text = STATUS_200;

    if (raw.empty())
    {
        return r;
    }

    size_t sep     = raw.find("\r\n\r\n");
    size_t bnd_len = 4;
    if (sep == string::npos)
    {
        sep     = raw.find("\n\n");
        bnd_len = 2;
    }

    string headers_raw;
    if (sep != string::npos)
    {
        headers_raw = raw.substr(0, sep);
        r.body      = raw.substr(sep + bnd_len);
    }
    else
    {
        r.body = raw;
        return r;
    }
    std::istringstream stream(headers_raw);
    string             line;
    while (getline(stream, line))
    {
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1);
        if (line.empty())
            continue;

        size_t colon = line.find(":");
        if (colon == string::npos)
            continue;

        string key  = line.substr(0, colon);
        string val  = trim(line.substr(colon + 1));
        string lkey = toLower(key);

        if (lkey == "status")
        {
            size_t sp = val.find(' ');
            if (sp != string::npos)
                r.status_code = atoi(val.substr(0, sp).c_str());
            else
                r.status_code = atoi(val.c_str());
            r.status_text = val;
        }
        else
            r.headers[lkey] = val;
    }

    return r;
}
