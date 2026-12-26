#ifndef CGI_HPP
#define CGI_HPP

#include "../../include/WebservContracts.hpp"

class CGI {
public:

    static char**        buildEnvp(const HttpRequest& req,
                                   const RouterDirective& d,
                                   const ServerConfig& cfg);
    static void          freeEnvp(char** envp);


    static HttpResponse  parseCgiOutput(const string& raw);
};
#endif
