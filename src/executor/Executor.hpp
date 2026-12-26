#ifndef EXECUTOR_HPP
#define EXECUTOR_HPP

#include "../../include/WebservContracts.hpp"

class Executor
{
public:
    HttpResponse serveStatic(const RouterDirective &d, const ServerConfig &cfg);
    HttpResponse deleteFile(const RouterDirective &d, const ServerConfig &cfg);
    HttpResponse uploadFile(const RouterDirective &d,
                            const HttpRequest     &req,
                            const ServerConfig    &cfg);
    string generateAutoindex(const string &path, const string &uri);
    void   runCgi(const RouterDirective &d,
                  const HttpRequest     &req,
                  ClientData            &client,
                  const ServerConfig    &cfg);

private:
    string getMimeType(const string &path);
    HttpResponse buildCgiError(int code, const ServerConfig &cfg);
};
#endif
