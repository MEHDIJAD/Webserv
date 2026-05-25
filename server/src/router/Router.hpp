#ifndef ROUTER_HPP
#define ROUTER_HPP
/**
 * @file Router.hpp
 * @brief Phase 3 — Request Router and Guards.
 * @author Youssef
 * @note Week 3 | Evaluator asks you to explain every routing decision verbally.
 *
 * @par Algorithm: Longest-Prefix Match
 *   Locations are pre-sorted longest-prefix first by ConfigParser.
 *   matchLocation() does a linear scan — first match wins.
 *   O(n) where n = number of location blocks (always tiny, < 20).
 *
 * @par Algorithm: URL Percent-Decode
 *   State machine: scan char by char.
 *   If '%': read next 2 hex chars, convert to byte, advance by 3.
 *   "/my%20file.txt" → "/my file.txt"
 *   Must decode BEFORE path traversal check.
 *
 * @par Algorithm: CGI envp Builder (in CGI.cpp)
 *   For each lowercase header key:
 *     1. uppercase all chars
 *     2. replace '-' with '_'
 *     3. prepend "HTTP_"
 *   "content-type" → "HTTP_CONTENT_TYPE=text/html"
 */
#include "../../include/WebservContracts.hpp"

class Router
{
public:
    RouterDirective route(const HttpRequest &req, const ServerConfig &config);
    int             matchServerConfig(const HttpRequest          &req,
                                      const vector<ServerConfig> &configs,
                                      int                         current_idx);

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
