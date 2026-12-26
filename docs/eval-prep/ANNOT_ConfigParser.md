# ConfigParser.cpp — Line Annotations

Every decision explained: what the line does, why it exists, where the rule comes from.

## Table of Contents

- [Directive Reference — Mandatory vs Optional](#directive-reference)
- [fatalError()](#fatalerror)
- [tokenize()](#tokenize)
- [consume()](#consume)
- [expectSemicolon()](#expectsemicolon)
- [skipUnknown()](#skipunknown)
- [parse() — top level](#parse--top-level)
- [parseServer() — ServerSeenFlags](#parseserver--serverseenflags)
- [listen](#listen)
- [server_name](#server_name)
- [client_max_body_size](#client_max_body_size)
- [error_page](#error_page)
- [root (server level)](#root-server-level)
- [location parsing](#location-parsing)
- [Root inheritance + missing root security trap](#root-inheritance--missing-root-security-trap)
- [parseLocation() — autoindex](#parselocation--autoindex)
- [parseLocation() — methods](#parselocation--methods)
- [parseLocation() — cgi_ext + cgi_binary](#parselocation--cgi_ext--cgi_binary)
- [parseLocation() — return (redirect)](#parselocation--return-redirect)
- [parseBodySize()](#parsebodysize)
- [validateConfigs()](#validateconfigs)
- [Summary Table](#summary-table)

---

## Directive Reference — Mandatory vs Optional

### Server block directives

| Directive | Mandatory? | Default if absent | Exact subject line |
|---|---|---|---|
| `listen` | **YES** | none — fatalError if missing | *"Define all the interface:port pairs on which your server will listen to"* — §IV.3 |
| `server_name` | Optional | `""` (catch-all) | *"You can have other rules or configuration information in your file (e.g., a server name for a website if you plan to implement virtual hosts)"* — §IV.3 |
| `client_max_body_size` | Optional | `1048576` (1MB) | *"Set the maximum allowed size for client request bodies"* — §IV.3 |
| `error_page` | Optional | default HTML from ResponseBuilder | *"Your server must have default error pages if none are provided"* — §IV.1 |
| `root` | Optional at server level | none — **must** be set here or in every location | *"Directory where the requested file should be located"* — §IV.3 |
| `index` | Optional | none | *"Default file to serve when the requested resource is a directory"* — §IV.3 |
| `location` | **YES** — at least one | none | *"Specify rules or configurations on a URL/route (no regex required)"* — §IV.3 |

### Location block directives

| Directive | Mandatory? | Default if absent | Exact subject line |
|---|---|---|---|
| `root` | **YES** (or inherited from server) | fatalError if still empty | *"Directory where the requested file should be located (e.g., if URL /kapouet is rooted to /tmp/www, URL /kapouet/pouic/toto/pouet will search for /tmp/www/pouic/toto/pouet)"* — §IV.3 |
| `methods` | Optional | all methods allowed | *"List of accepted HTTP methods for the route"* — §IV.3 |
| `index` | Optional | none | *"Default file to serve when the requested resource is a directory"* — §IV.3 |
| `autoindex` | Optional | `false` | *"Enabling or disabling directory listing"* — §IV.3 |
| `upload_store` | Optional | none | *"Uploading files from the clients to the server is authorized, and storage location is provided"* — §IV.3 |
| `cgi_ext` | Optional | none | *"Execution of CGI, based on file extension (for example .php)"* — §IV.3 |
| `cgi_binary` | Optional | none | *"Your server should support at least one CGI (php-CGI, Python, and so forth)"* — §IV.3 |
| `return` | Optional | none | *"HTTP redirection"* — §IV.3 |

### Eval-required coverage

| Eval sheet test | Directive needed | Exact subject line |
|---|---|---|
| Multiple servers, different ports | `listen` | *"Your server must be able to listen to multiple ports to deliver different content"* — §IV.1 |
| Multiple servers, different hostnames | `server_name` | *"Setup multiple servers with different hostnames (use curl --resolve)"* — eval sheet |
| Default error page | `error_page` | *"Your server must have default error pages if none are provided"* — §IV.1 |
| Limit client body | `client_max_body_size` | *"Set the maximum allowed size for client request bodies"* — §IV.3 |
| Routes to different directories | `location` + `root` | *"Specify rules or configurations on a URL/route"* — §IV.3 |
| Default file for directory | `index` | *"Default file to serve when the requested resource is a directory"* — §IV.3 |
| Methods allowed per route | `methods` | *"List of accepted HTTP methods for the route"* — §IV.3 |
| Directory listing | `autoindex on` | *"Enabling or disabling directory listing"* — §IV.3 |
| Upload file + get it back | `upload_store` | *"Uploading files from the clients to the server is authorized"* — §IV.3 |
| CGI GET and POST | `cgi_ext` + `cgi_binary` | *"Execution of CGI, based on file extension"* — §IV.3 |
| Redirect URL | `return` | *"HTTP redirection"* — §IV.3 |
| Same port twice must fail | `validateConfigs()` | *"In the configuration, try to setup the same port multiple times. It should not work"* — eval sheet |
| Chunked body → un-chunk for CGI | `unchunkBody()` | *"For chunked requests, your server needs to un-chunk them, the CGI will expect EOF as the end of the body"* — §IV.3 |
| CGI run in correct directory | `cgi_binary` + `chdir` | *"The CGI should be run in the correct directory for relative path file access"* — §IV.3 |

---

## fatalError()

```cpp
cerr << RED << "[ERROR] " << msg << RESET_COLOR << endl;
exit(1);
```
> Single exit point for all config errors (~30 call sites). One format, one colour, one place to change. Without this, every error would repeat the same `cerr + exit` pattern scattered across every function.
> **Design/DRY** — eliminates repetition, consistent error messages at startup.

---

## tokenize()

```cpp
size_t comment = line.find('#');
if (comment != string::npos)
    line = line.substr(0, comment);
```
> Strip everything from `#` to end of line. nginx uses `#` as the comment character — config files must support inline comments.
> **nginx config format** — `#` starts a comment to end of line.

```cpp
if (c == '{' || c == '}' || c == ';')
    content += ' ', content += c, content += ' ';
```
> Surround `{`, `}`, `;` with spaces so they become separate tokens. Without this, `server{` tokenizes as one word instead of two (`server` and `{`), and the parser would never recognize the `server` keyword.
> **nginx config syntax** — braces and semicolons are delimiter tokens, not part of values.

```cpp
std::istringstream ss(content);
string word;
while (ss >> word)
    tokens.push_back(word);
```
> `ss >> word` skips ALL whitespace (spaces, tabs, newlines). This guarantees every token in the vector is a non-empty, non-whitespace string — `consume()` can never return `""`.
> **Design** — simplest possible lexer for this grammar; whitespace is irrelevant in nginx config.

---

## consume()

```cpp
if (pos >= tokens.size())
    fatalError("unexpected end of file while parsing: " + context);
return tokens[pos++];
```
> Guards every token access. If the config file is truncated (missing a closing brace, missing a value), this gives a clear error with the context string showing WHERE parsing was when EOF hit — instead of an out-of-bounds crash.
> **Design** — safe token advance with contextual error messages.

---

## expectSemicolon()

```cpp
if (pos >= tokens.size() || tokens[pos] != ";")
    fatalError("expected ';', got: '" + got + "'");
```
> Every directive in nginx config ends with `;`. This enforces that rule. Missing `;` usually means a typo or a missing value — the error shows what was found instead.
> **nginx config format** — every directive must end with `;`.

---

## skipUnknown()

```cpp
cerr << BOLD_YELLOW << "[WARN] Unknown directive: '" << key << "' — skipping"
while (pos < tokens.size() && tokens[pos] != ";")
    ++pos;
```
> When an unknown directive is found, warn and skip to the next `;`. Don't crash. This is how nginx handles unknown directives — log a warning, keep parsing.
> **nginx behavior** — unknown directives produce a warning, not a fatal error (forward compatibility).

---

## parse() — top level

```cpp
if (token == "server")
```
> At the top level of a nginx config, only `server {}` blocks are valid. Everything else is a fatal error. This mirrors nginx where the top level (inside `http {}`) only contains `server` blocks.
> **42 Subject** — config file contains `server {}` blocks.
> **nginx behavior** — top-level scope only allows specific block types.

```cpp
validateConfigs(configs);
```
> Run after ALL server blocks are parsed, not during parsing. This allows cross-server checks — comparing every server against every other (e.g. duplicate port+name). Can't do this mid-parse because later blocks haven't been seen yet.

```cpp
std::sort(configs[i].locations.begin(), configs[i].locations.end(), LocationSorter());
```
> Sort each server's locations longest-prefix first. Youssef's router does a linear scan — the first match wins. The most specific (longest) prefix must come first, otherwise `/images/` would match before `/images/small/`.
> **nginx behavior** — longest-prefix match for location blocks.
> **42 Subject** — *"Setup routes in a server to different directories."*

---

## parseServer() — ServerSeenFlags

```cpp
ServerSeenFlags seen;
```
> A struct of bools, one per singleton directive (`listen`, `server_name`, `root`, etc.). When a directive is first parsed, its flag is set true. If it appears again, `fatalError()` is called. nginx silently uses the last value — we reject duplicates loudly so there's no ambiguity at eval.
> **Design** — strict validation catches config mistakes at startup.

---

## listen

```cpp
size_t colon = val.find(':');
if (colon != string::npos) {
    server.host = host;
    server.port = stoi98(port);
} else {
    server.host = "0.0.0.0";
    server.port = stoi98(val);
}
```
> nginx `listen` accepts `8080` (port only) or `127.0.0.1:8080` (host:port). We detect the `:` and handle both forms. When no host is given, `"0.0.0.0"` binds to all network interfaces — the nginx default.
> **nginx behavior** — `listen 80;` binds 0.0.0.0:80 by default.
> **42 Subject** — *"Setup multiple servers with different ports."*

```cpp
if (!isalldigits(port))
    fatalError("listen: port must be a number, got: '" + port + "'");
```
> Port must be numeric. A non-numeric port would silently become 0 with `atoi()` — we reject it explicitly.
> **TCP standard** — port is a 16-bit unsigned integer (1–65535).

---

## server_name

```cpp
server.server_name = consume(tokens, pos, "server_name value");
```
> Stores the virtual host name. Youssef's router matches the HTTP `Host:` header against this value to select which `ServerConfig` handles the request. Multiple `server {}` blocks can share a port if their `server_name` values differ.
> **RFC 7230 §5.4** — `Host` header is mandatory in HTTP/1.1 and used for virtual hosting.
> **nginx behavior** — `server_name` is the virtual host identifier.
> **42 Subject** — *"Setup multiple servers with different hostnames."*

---

## client_max_body_size

```cpp
server.max_body_size = parseBodySize(val);
```
> Parses the body size limit and stores it in `ServerConfig`. HttpParser reads `max_body_size` during `parseBody()` to enforce the 413 limit. The value goes from config → `ServerConfig.max_body_size` → `parse(max_body_size, ...)` → `parseBody()` → 413 check.
> **42 Subject** — *"Limit the client body (curl -X POST …)."*
> **nginx** — `client_max_body_size` directive, default 1MB.

---

## error_page

```cpp
if (error_code < 400 || error_code > 599)
    fatalError("error_page: code must be 400-599 ...");
```
> Only 4xx (client errors) and 5xx (server errors) make sense as custom error pages. A custom page for 200 or 301 would never be served by the error page mechanism.
> **HTTP standard** — error pages apply to error responses only.

```cpp
if (server.error_pages.count(error_code))
    fatalError("duplicate error_page code: " + itoa98(error_code));
server.error_pages[error_code] = path;
```
> `map::count()` returns 1 if the key exists, 0 if not — O(log n). Prevents the same error code being mapped to two different files, which would be ambiguous.
> **42 Subject** — *"Setup default error page (try to change the error 404)."*
> **nginx behavior** — `error_page 404 /404.html;`

```cpp
string path = args.back();
for (size_t i = 0; i < args.size() - 1; ++i) { ... }
```
> All args except the last are error codes; the last is the file path. This supports `error_page 404 500 /error.html;` mapping multiple codes to one file — same as nginx syntax.
> **nginx behavior** — `error_page 404 500 502 /error.html;` is valid.

---

## root (server level)

```cpp
default_root = consume(tokens, pos, "root value");
```
> Server-level `root` is stored separately as `default_root`. It is not set directly on `ServerConfig` — instead it is inherited by every location that doesn't define its own `root` in the second pass (lines 213–222).
> **nginx behavior** — server-level directives are inherited by child location blocks.

---

## location parsing

```cpp
if (prefix.empty() || prefix[0] != '/')
    fatalError("location: prefix must start with '/' ...");
```
> URI paths in HTTP always start with `/` (origin-form). A location prefix that doesn't start with `/` could never be matched by any real request.
> **RFC 7230 §5.3.1** — *"origin-form = absolute-path ['?' query]"* where absolute-path starts with `/`.

```cpp
for (size_t i = 0; i < server.locations.size(); ++i)
    if (server.locations[i].prefix == loc.prefix)
        fatalError("duplicate location: '" + loc.prefix + "'");
```
> Two locations with the same prefix create an ambiguous routing situation — the router always picks the first, making the second unreachable. We fail at startup instead of silently ignoring it. Check runs AFTER `parseLocation()` returns so the full block is parsed first.
> **nginx behavior** — duplicate location prefixes are rejected.

---

## Root inheritance + missing root security trap

```cpp
if (server.locations[i].root.empty() && !default_root.empty())
    server.locations[i].root = default_root;
```
> Inherit the server-level root into any location that didn't define its own. nginx does this automatically — child blocks inherit unset values from the parent context.
> **nginx behavior** — location inherits root from server if not overridden.

```cpp
if (server.locations[i].root.empty())
    fatalError("location '" + server.locations[i].prefix + "' has no root directive");
```
> If a location still has no root after inheritance, it is a fatal error. Without a root, the executor calls `access("./main.cpp")` — relative to the server's CWD — which would serve source code files to anyone with a GET request.
> **Security** — empty root = CWD exposure = source code leak.

---

## parseLocation() — autoindex

```cpp
if (val != "on" && val != "off")
    fatalError("autoindex: must be 'on' or 'off' ...");
loc.autoindex = (val == "on");
```
> Exactly `on` or `off` — nothing else. nginx uses the same strict two-value validation. Default is `false` (set in the `LocationBlock` constructor).
> **nginx behavior** — `autoindex on;` / `autoindex off;`
> **42 Subject** — *"Try to list a directory."*

---

## parseLocation() — methods

```cpp
if (!isValidMethod(method))
    fatalError("methods: '" + method + "' is not allowed — use GET, POST, DELETE");
loc.methods.push_back(method);
```
> Only GET, POST, DELETE are valid — reject anything else at parse time. Youssef's router checks `loc.methods` and returns 405 if the request method is not listed.
> **RFC 7231 §6.5.5** — *"405 Method Not Allowed: the method is known but not supported for this resource."*
> **42 Subject** — *"Setup a list of methods accepted for a certain route."*

---

## parseLocation() — cgi_ext + cgi_binary

```cpp
loc.cgi_ext    = consume(tokens, pos, "cgi_ext value");
loc.cgi_binary = consume(tokens, pos, "cgi_binary value");
```
> `cgi_ext` maps a file extension (`.php`, `.py`) to the binary that runs it. When a request URI ends with `cgi_ext`, Youssef forks and calls `execve(cgi_binary, ...)`. Linux-only paths: `/usr/bin/php-cgi`, `/usr/bin/python3` — never Homebrew paths (eval machine is Ubuntu 22.04).
> **RFC 3875** — CGI/1.1 specifies the environment variables and I/O protocol.
> **42 Subject** — *"The server is working fine using a CGI."*

---

## parseLocation() — return (redirect)

```cpp
if (loc.redirect_code != 301 && loc.redirect_code != 302)
    fatalError("return: code must be 301 or 302 ...");
```
> Only 301 and 302 are supported. These are the two redirect codes required by the subject eval sheet. Other 3xx codes (303, 307, 308) are not needed.
> **RFC 7231 §6.4.2** — 301 Moved Permanently.
> **RFC 7231 §6.4.3** — 302 Found.
> **42 Subject** — *"Try a redirected URL."*

```cpp
if (loc.redirect_url.empty() || loc.redirect_url == ";")
    fatalError("return: URL cannot be empty");
```
> An empty redirect URL would send `Location:` with no value — browsers handle this unpredictably. Reject at parse time.
> **RFC 7231 §6.4** — *"The server MUST generate a Location header field in the response."*

---

## parseBodySize()

```cpp
if (value.empty()) {return 1048576;}
```
> Default 1MB (1,048,576 bytes) when no value is given. This is the nginx default for `client_max_body_size`.
> **nginx** — default `client_max_body_size` is 1MB.

```cpp
bool hasUnit = (unit == 'M' || unit == 'm' || unit == 'K' || unit == 'k');
...
if (unit == 'M' || unit == 'm') multiplier = 1024 * 1024;
else if (unit == 'K' || unit == 'k') multiplier = 1024;
```
> Supports `10m` (10MB), `512k` (512KB), or plain bytes. Both upper and lowercase accepted. This matches nginx's `client_max_body_size` syntax exactly.
> **nginx behavior** — `client_max_body_size 10m;` = 10 × 1024 × 1024 bytes.

---

## validateConfigs()

```cpp
if (configs[i].port <= 0 || configs[i].port > 65535)
    fatalError("invalid port ...");
```
> TCP port 0 is reserved by the OS and cannot be bound. Ports above 65535 don't exist (16-bit unsigned integer limit). The eval sheet tests: *"try to setup the same port multiple times — it should not work."*
> **TCP standard** — valid port range is 1–65535.

```cpp
if (configs[i].port == configs[j].port &&
    configs[i].server_name == configs[j].server_name)
    fatalError("duplicate server: port ... with server_name ...");
```
> Two server blocks with the same port AND same server_name are indistinguishable — the router has no way to choose between them. Note: same port + DIFFERENT server_name is allowed (that's virtual hosting — the whole point of `server_name`).
> **42 Subject** — *"In the configuration, try to setup the same port multiple times. It should not work."*
> **nginx behavior** — duplicate (port, server_name) pairs are rejected.

---

## Summary Table

| Code / Variable | What it does | Subject rule | RFC | nginx |
|---|---|---|---|---|
| `fatalError()` | Single error exit point | — | — | convention |
| `line.find('#')` strip | Remove inline comments | — | — | `#` comment char |
| `{ } ;` space padding | Isolate delimiter tokens | — | — | nginx grammar |
| `ss >> word` | Whitespace-insensitive tokenize | — | — | standard |
| `consume()` EOF guard | Safe token advance | — | — | — |
| `expectSemicolon()` | Every directive ends with `;` | — | — | nginx grammar |
| `skipUnknown()` | Warn, don't crash on unknown | — | — | nginx behavior |
| `token == "server"` only | Only server blocks at top level | 42 Subject | — | nginx structure |
| `validateConfigs()` after parse | Cross-server checks | 42 Subject | — | — |
| `std::sort` + `LocationSorter` | Longest prefix first | 42 Subject | — | nginx routing |
| `ServerSeenFlags` | Reject duplicate directives | Design | — | strict |
| `host:port` parse in listen | Support both formats | 42 Subject | — | nginx `listen` |
| default `host = "0.0.0.0"` | Bind all interfaces | — | — | nginx default |
| `server_name` | Virtual hosting key | 42 Subject | RFC 7230 §5.4 | `server_name` |
| `max_body_size = parseBodySize()` | Body size limit | 42 Subject | — | `client_max_body_size` |
| error_page 400–599 range | Error codes only | 42 Subject | HTTP standard | `error_page` |
| `error_pages.count()` dedup | Reject duplicate codes | Design | — | — |
| `args.back()` = path pattern | Multi-code error page | — | — | nginx syntax |
| `default_root` inheritance | Location inherits from server | — | — | nginx context |
| empty root → fatalError | Security: no CWD exposure | Security | — | required |
| prefix must start with `/` | URI origin-form rule | — | RFC 7230 §5.3.1 | required |
| duplicate prefix → fatalError | Ambiguous routing rejected | Design | — | nginx behavior |
| `autoindex on\|off` only | HTML directory listing | 42 Subject | — | `autoindex` |
| `loc.methods` validation | 405 if method not listed | 42 Subject | RFC 7231 §6.5.5 | — |
| `cgi_ext` + `cgi_binary` | CGI by file extension | 42 Subject | RFC 3875 | nginx CGI |
| `return` 301 or 302 only | Redirect codes | 42 Subject | RFC 7231 §6.4.2/3 | nginx `return` |
| redirect URL not empty | Location header must have value | — | RFC 7231 §6.4 | required |
| default `1048576` bytes | 1MB default body limit | — | — | nginx default |
| M/K suffix in body size | Human-readable size units | — | — | nginx syntax |
| port 1–65535 check | Valid TCP port range | 42 Subject | TCP standard | — |
| duplicate (port+server_name) | Same combo = can't route | 42 Subject | — | nginx behavior |
