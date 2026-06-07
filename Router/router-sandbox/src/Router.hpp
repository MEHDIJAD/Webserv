#ifndef ROUTER_HPP
#define ROUTER_HPP

#include "structs.hpp"

class Router
{
public:
    RouterDirective route(const HttpRequest &req, const ServerConfig &config);

private:
    const LocationBlock *matchLocation(const string                &uri,
                                       const vector<LocationBlock> &locs);
    bool   checkMethod(const string &method, const vector<string> &allowed);
    string urlDecode(const string &uri);
    bool   hasPathTraversal(const string &path);
    string resolvePath(const string &root,
                       const string &uri,
                       const string &prefix);
};

#endif
