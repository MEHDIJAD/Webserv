#include "ResponseBuilder.hpp"

#include <ctime>
#include <sstream>

string ResponseBuilder::assemble(const HttpResponse &r)
{
    std::ostringstream out;
    out << HTTP_VERSION << " " << r.status_text << CRLF;
    out << "Server: " << SERVER_BANNER << CRLF;
    out << "Date: " << httpDateNow() << CRLF;


    if (r.status_code == 204)
    {
        for (map<string, string>::const_iterator it = r.headers.begin();
             it != r.headers.end();
             ++it)
            out << it->first << ": " << it->second << CRLF;
        out << CRLF;
        return out.str();
    }

    out << "Content-Length: " << itoa98(r.body.size()) << CRLF;

    if (r.headers.find("Connection") == r.headers.end()
        && r.headers.find("connection") == r.headers.end())
    {
        out << "Connection: close\r\n";
    }

    for (map<string, string>::const_iterator it = r.headers.begin();
         it != r.headers.end();
         ++it)
    {
        string lk = it->first;
        for (size_t i = 0; i < lk.size(); i++)
            lk[i] = tolower(lk[i]);
        if (lk == "content-length")
            continue;
        out << it->first << ": " << it->second << CRLF;
    }
    out << CRLF << r.body;
    return out.str();
}

string ResponseBuilder::httpDateNow()
{
    char       buf[128];
    time_t     now = time(NULL);
    struct tm *gmt = gmtime(&now);
    strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", gmt);
    return string(buf);
}

HttpResponse ResponseBuilder::buildError(int code, const ServerConfig &cfg)
{
    HttpResponse r;
    r.status_code             = code;
    r.status_text             = statusText(code);
    r.headers["Content-Type"] = "text/html";

    map<int, string>::const_iterator it = cfg.error_pages.find(code);
    if (it != cfg.error_pages.end())
    {
        ifstream f(it->second.c_str());
        if (f.is_open())
        {
            std::ostringstream ss;
            ss << f.rdbuf();
            r.body = ss.str();
            return r;
        }
    }
    std::ostringstream b;
    b << "<html><body><h1>" << r.status_text << "</h1></body></html>";
    r.body = b.str();
    return r;
}

HttpResponse ResponseBuilder::buildRedirect(int code, const string &location)
{
    HttpResponse r;
    r.status_code = code;
    if (r.status_code == 301)
        r.status_text = STATUS_301;
    else
        r.status_text = STATUS_302;

    r.headers["Location"]     = location;
    r.headers["Content-Type"] = "text/html";

    std::ostringstream body;
    body << "<html><body><h1>" << code << " Redirect</h1>"
         << "<p>Redirecting to <a href=\"" << location << "\">" << location
         << "</a></p></body></html>";
    r.body = body.str();
    return r;
}

string ResponseBuilder::statusText(int code)
{
    switch (code)
    {
        case 200:
            return STATUS_200;
        case 201:
            return STATUS_201;
        case 204:
            return STATUS_204;
        case 301:
            return STATUS_301;
        case 302:
            return STATUS_302;
        case 400:
            return STATUS_400;
        case 401:
            return STATUS_401;
        case 403:
            return STATUS_403;
        case 404:
            return STATUS_404;
        case 405:
            return STATUS_405;
        case 411:
            return STATUS_411;
        case 413:
            return STATUS_413;
        case 414:
            return "414 URI Too Long";
        case 500:
            return STATUS_500;
        case 501:
            return STATUS_501;
        case 502:
            return STATUS_502;
        case 504:
            return STATUS_504;
        case 505:
            return STATUS_505;
        default:
            return "500 Internal Server Error";
    }
}
