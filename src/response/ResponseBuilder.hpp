#ifndef RESPONSE_BUILDER_HPP
#define RESPONSE_BUILDER_HPP

#include "../../include/WebservContracts.hpp"

class ResponseBuilder
{
public:
    string assemble(const HttpResponse &r);
    HttpResponse buildError(int code, const ServerConfig &cfg);
    HttpResponse buildRedirect(int code, const string &location);
    string httpDateNow();

private:
    string statusText(int code);
};
#endif
