#ifndef HTTP_PARSER_HPP
#define HTTP_PARSER_HPP

#include "../../include/WebservContracts.hpp"

class HttpParser
{
public:
    void parse(const string &raw_buffer, size_t max_body_size, HttpRequest &request);

private:
    void parseRequestLine(const string &line, HttpRequest &req);
    void parseHeaders(const string &raw, HttpRequest &req);
    void parseBody(const string &buf, size_t body_start, size_t max_body_size, HttpRequest &req);
    void unchunkBody(const string &chunked, HttpRequest &req, size_t max_body_size);
    void setError(HttpRequest &req, int code, const string &msg);
    static string toLowerStr(const string &s) { return toLower(s); }
};

#endif 
