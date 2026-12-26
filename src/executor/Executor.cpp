
#include "Executor.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sstream>

#include "../cgi/CGI.hpp"
#include "../response/ResponseBuilder.hpp"

HttpResponse Executor::serveStatic(const RouterDirective &d,
                                   const ServerConfig    &cfg)
{
    HttpResponse    r;
    ResponseBuilder rbuilder;

    if (access(d.resolved_path.c_str(), F_OK) != 0)
    {
        return rbuilder.buildError(404, cfg);
    }
    if (access(d.resolved_path.c_str(), R_OK) != 0)
    {
        return rbuilder.buildError(403, cfg);
    }
    ifstream file(d.resolved_path.c_str(), ios::binary);
    if (!file.is_open())
    {
        return rbuilder.buildError(500, cfg);
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    r.body = ss.str();
    file.close();

    struct stat file_stat;
    stat(d.resolved_path.c_str(), &file_stat);
    char       date_buf[128];
    struct tm *t = gmtime(&file_stat.st_mtime);
    strftime(date_buf, sizeof(date_buf), "%a, %d %b %Y %H:%M:%S GMT", t);
    r.headers["Last-Modified"] = string(date_buf);
    r.headers["Cache-Control"] = "public, max-age=3";
    r.headers["Content-Type"]  = getMimeType(d.resolved_path);
    r.headers["Connection"]    = "keep-alive";
    r.status_code              = 200;
    r.status_text              = STATUS_200;
    return r;
}

HttpResponse Executor::deleteFile(const RouterDirective &d,
                                  const ServerConfig    &cfg)
{
    HttpResponse    r;
    struct stat     s;
    ResponseBuilder rbuilder;

    if (stat(d.resolved_path.c_str(), &s) != 0)
        return rbuilder.buildError(404, cfg);
    if (unlink(d.resolved_path.c_str()) != 0)
        return rbuilder.buildError(500, cfg);

    r.status_code = 204;
    r.status_text = STATUS_204;
    return r;
}

string Executor::generateAutoindex(const string &dir_path, const string &uri)
{
    DIR *dir = opendir(dir_path.c_str());
    if (!dir)
        return "";

    std::ostringstream html;
    html << "<!DOCTYPE html><html><head><title>Index of " << uri << "</title>"
         << "<style>table{width:100%;border-collapse:collapse;font-family:"
            "monospace;}"
         << "th,td{padding:8px;text-align:left;border-bottom:1px solid "
            "#ddd;}</style>"
         << "</head><body><h1>Index of " << uri << "</h1><hr>"
         << "<table><tr><th>File Name</th><th>Last "
            "Modified</th><th>Size</th></tr>";

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
    {
        string name = entry->d_name;
        if (name == ".")
            continue;

        string full_path = dir_path;
        if (full_path[full_path.size() - 1] != '/')
            full_path += "/";
        full_path += name;

        struct stat s;
        stat(full_path.c_str(), &s);

        char date_buf[128] = "-";
        if (name != "..")
        {
            struct tm *tm_ptr = localtime(&s.st_mtime);
            strftime(date_buf, sizeof(date_buf), "%d-%b-%Y %H:%M", tm_ptr);
        }

        string size_str = "-";
        if (entry->d_type == DT_DIR)
            name += "/";
        else
            size_str = itoa98((size_t) s.st_size);

        html << "<tr><td><a href=\"" << uri;
        if (!uri.empty() && uri[uri.size() - 1] != '/')
            html << "/";
        html << name << "\">" << name << "</a></td>"
             << "<td>" << date_buf << "</td>"
             << "<td>" << size_str << "</td></tr>";
    }
    closedir(dir);
    html << "</table><hr></body></html>";
    return html.str();
}

HttpResponse Executor::uploadFile(const RouterDirective &d,
                                  const HttpRequest     &req,
                                  const ServerConfig    &cfg)
{
    ResponseBuilder rbuilder;
    HttpResponse    r;

    string disposition;
    if (req.headers.find("content-disposition") != req.headers.end())
        disposition = req.headers.find("content-disposition")->second;

    string filename = "upload_unknown";
    size_t fn_pos   = disposition.find("filename=");
    if (fn_pos != string::npos)
    {
        fn_pos += 9;
        if (fn_pos < disposition.size() && disposition[fn_pos] == '"')
        {
            fn_pos++;
            size_t fn_end = disposition.find('"', fn_pos);
            if (fn_end != string::npos)
                filename = disposition.substr(fn_pos, fn_end - fn_pos);
        }
        else
        {
            size_t fn_end = disposition.find_first_of(" ;", fn_pos);
            if (fn_end == string::npos)
                fn_end = disposition.size();
            filename = disposition.substr(fn_pos, fn_end - fn_pos);
        }
    }
    string safe_path = d.resolved_path;
    if (!safe_path.empty() && safe_path[safe_path.length() - 1] != '/')
        safe_path += "/";
    string filepath = safe_path + filename;

    ofstream outfile(filepath.c_str(), ios::binary);
    if (!outfile.is_open())
    {
        return rbuilder.buildError(500, cfg);
    }
    outfile.write(req.body.data(), req.body.size());
    outfile.close();

    string safe_uri = req.uri;
    if (!safe_uri.empty() && safe_uri[safe_uri.length() - 1] != '/')
        safe_uri += "/";

    r.status_code             = 201;
    r.status_text             = STATUS_201;
    r.headers["Location"]     = safe_uri + filename;
    r.headers["Content-Type"] = "text/html";
    r.body = "<html><body><h1>201 Created: " + filename + "</h1></body></html>";
    return r;
}

void Executor::runCgi(const RouterDirective &d,
                      const HttpRequest     &req,
                      ClientData            &client,
                      const ServerConfig    &cfg)
{
    if (d.cgi_binary.empty())
    {
        client.response = buildCgiError(500, cfg);
        return;
    }

    string in_path =
        string(CGI_TEMP_DIR) + "cgi_in_" + itoa98((long) time(NULL));
    {
        int in_fd = open(in_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (in_fd >= 0)
        {
            if (!req.body.empty())
                write(in_fd,
                      req.body.data(),
                      req.body.size());  // disk write — safe
            close(in_fd);
        }
    }

    string binary = d.cgi_binary;
    char   abs_bin_buf[PATH_MAX];
    if (realpath(binary.c_str(), abs_bin_buf) != NULL)
        binary = string(abs_bin_buf);

    if (access(binary.c_str(), X_OK) != 0)
    {
        unlink(in_path.c_str());
        client.response = buildCgiError(500, cfg);
        return;
    }

    int pipe_out[2];
    if (pipe(pipe_out) < 0)
    {
        unlink(in_path.c_str());
        client.response = buildCgiError(500, cfg);
        return;
    }

    char *argv[3];
    argv[0] = const_cast<char *>(binary.c_str());
    argv[1] = const_cast<char *>(d.resolved_path.c_str());
    argv[2] = NULL;

    char **envp = CGI::buildEnvp(req, d, cfg);

    pid_t pid = fork();
    if (pid < 0)
    {
        CGI::freeEnvp(envp);
        close(pipe_out[0]);
        close(pipe_out[1]);
        unlink(in_path.c_str());
        client.response = buildCgiError(500, cfg);
        return;
    }

    if (pid == 0)
    {
        int in_fd_child = open(in_path.c_str(), O_RDONLY);
        if (in_fd_child >= 0)
        {
            dup2(in_fd_child, STDIN_FILENO);
            close(in_fd_child);
        }
        else
        {
            int devnull = open("/dev/null", O_RDONLY);
            if (devnull >= 0)
            {
                dup2(devnull, STDIN_FILENO);
                close(devnull);
            }
        }

        dup2(pipe_out[1], STDOUT_FILENO);
        close(pipe_out[0]);
        close(pipe_out[1]);

        size_t last_slash = d.resolved_path.rfind('/');
        if (last_slash != string::npos)
        {
            string dir  = d.resolved_path.substr(0, last_slash);
            string file = d.resolved_path.substr(last_slash + 1);
            if (!dir.empty())
                chdir(dir.c_str());
            argv[1] = const_cast<char *>(file.c_str());
        }

        execve(argv[0], argv, envp);
        exit(1);
    }

    CGI::freeEnvp(envp);
    close(pipe_out[1]);

    fcntl(pipe_out[0], F_SETFL, O_NONBLOCK);

    client.cgi_pid       = pid;
    client.cgi_stdout_fd = pipe_out[0];
    client.cgi_start     = time(NULL);
    client.cgi_in_path   = in_path;  // apahapahapaha
    client.state         = EXECUTING_CGI;

    client.recv_buffer.clear();
}

string Executor::getMimeType(const string &path)
{
    map<string, string> m;
    m[".html"] = "text/html";
    m[".css"]  = "text/css";
    m[".js"]   = "application/javascript";
    m[".json"] = "application/json";
    m[".jpg"]  = "image/jpeg";
    m[".jpeg"] = "image/jpeg";
    m[".png"]  = "image/png";
    m[".gif"]  = "image/gif";
    m[".ico"]  = "image/x-icon";
    m[".pdf"]  = "application/pdf";
    m[".txt"]  = "text/plain";
    m[".mp4"]  = "video/mp4";
    size_t dot = path.rfind('.');
    if (dot == string::npos)
        return "application/octet-stream";
    map<string, string>::iterator it = m.find(path.substr(dot));
    if (it == m.end())
        return "application/octet-stream";
    return it->second;
}

HttpResponse Executor::buildCgiError(int code, const ServerConfig &cfg)
{
    ResponseBuilder builder;
    return builder.buildError(code, cfg);
}
