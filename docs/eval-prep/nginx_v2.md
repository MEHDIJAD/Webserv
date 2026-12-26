# ConfigParser.cpp — nginx Official Docs Annotation

Every code block in order. Under each block: exact 42 subject quote + exact nginx official quote.

## Table of Contents

- [Utility Functions](#utility-functions)
  - [fatalError()](#fatalerror)
  - [tokenize()](#tokenize)
  - [consume()](#consume)
  - [expectSemicolon()](#expectsemicolon)
  - [skipUnknown()](#skipunknown)
- [parse() — Top Level](#parse--top-level)
- [parseServer() — Server Block](#parseserver--server-block)
  - [listen](#listen)
  - [server_name](#server_name)
  - [client_max_body_size](#client_max_body_size)
  - [error_page](#error_page)
  - [root (server level)](#root-server-level)
  - [location block entry](#location-block-entry)
  - [Root + Index Inheritance](#root--index-inheritance)
- [parseLocation() — Location Block](#parselocation--location-block)
  - [root (location level)](#root-location-level)
  - [index](#index)
  - [autoindex](#autoindex)
  - [methods](#methods)
  - [cgi_ext + cgi_binary](#cgi_ext--cgi_binary)
  - [upload_store](#upload_store)
  - [return (redirect)](#return-redirect)
- [parseBodySize()](#parsebodysize)
- [validateConfigs()](#validateconfigs)
- [Eval Questions](#eval-questions)

---

## Utility Functions

---

### fatalError()

```cpp
void ConfigParser::fatalError(const string& msg) {
    cerr << RED << "[ERROR] " << msg << RESET_COLOR << endl;
    exit(1);
}
```

**42 Subject:** *(no direct quote — design decision)*
The subject says the server must parse a config file in nginx format. Any config error at startup must stop the server from running in a broken state.

**nginx official:** nginx does the same — on a config error it prints the error and exits before binding any ports. Our `fatalError()` mirrors this: one error = clean exit with a message.

**Why:** ~30 call sites all use this one function. One format, one color, one exit point. Without it every error would repeat `cerr + exit` scattered everywhere.

---

### tokenize()

```cpp
// Strip comments
size_t comment = line.find('#');
if (comment != string::npos)
    line = line.substr(0, comment);
```

**42 Subject:** *(no direct quote)*
The subject shows config examples with `#` comments in them (e.g., `# comment`).

**nginx official:** From nginx.org config guide:
> "A simple directive starts with the name and parameters separated by spaces and ends with a semicolon (;). A block directive has the same structure as a simple directive, but instead of the semicolon it ends with a set of additional instructions surrounded by braces ({ and }). If a block directive can have other directives inside braces, it is called a context (...). Comments can begin with the # sign."

```cpp
if (c == '{' || c == '}' || c == ';')
    content += ' ', content += c, content += ' ';
```

**nginx official:** Braces and semicolons are delimiter tokens in nginx config syntax — they are not part of values. Surrounding them with spaces makes `server{` tokenize as two tokens: `server` and `{`.

```cpp
std::istringstream ss(content);
string word;
while (ss >> word)
    tokens.push_back(word);
```

**Why:** `ss >> word` skips ALL whitespace (spaces, tabs, newlines). Every token in the vector is guaranteed non-empty and non-whitespace — `consume()` can never return `""`.

---

### consume()

```cpp
if (pos >= tokens.size())
    fatalError("unexpected end of file while parsing: " + context);
return tokens[pos++];
```

**42 Subject:** *(no direct quote — design decision)*
**nginx official:** *(no direct equivalent — our token-advance safety wrapper)*
**Why:** If the config file is truncated (missing closing brace, missing value), this gives a clear error showing WHERE parsing stopped — instead of an out-of-bounds crash.

---

### expectSemicolon()

```cpp
if (pos >= tokens.size() || tokens[pos] != ";")
    fatalError("expected ';', got: '" + got + "'");
++pos;
```

**nginx official:** From nginx.org:
> "A simple directive starts with the name and parameters separated by spaces and **ends with a semicolon (;)**."

Every directive ends with `;`. Missing one usually means a typo or missing value.

---

### skipUnknown()

```cpp
cerr << BOLD_YELLOW << "[WARN] Unknown directive: '"
     << key << "' — skipping" << RESET_COLOR << endl;
while (pos < tokens.size() && tokens[pos] != ";")
    ++pos;
```

**nginx official:** nginx logs unknown directives as errors but the behavior described in the nginx config guide implies forward compatibility is valued. Unknown directives should warn but not crash so the server can still start.

**Why:** Don't crash on unknown directives — warn and skip to the next `;`. This is how nginx handles directives from modules that aren't loaded: it doesn't abort parsing.

---

## parse() — Top Level

```cpp
if (token == "server")
{
    string brace = consume(tokens, pos, "server opening brace");
    if (brace != "{")
        fatalError("expected '{' after 'server', got: '" + brace + "'");
    ServerConfig server;
    parseServer(tokens, pos, server);
    configs.push_back(server);
}
else
    fatalError("unexpected token at top level: '" + token + "'");
```

**42 Subject:** §IV.3 — *"Your program will take a configuration file as argument, or use a default path. [...] Take the example of the NGINX configuration file for its format and possible configuration values."*
Only `server {}` blocks are valid at top level — everything else is a fatal error.

**nginx official:** From nginx.org architecture description:
> "nginx consists of modules which are controlled by directives specified in the configuration file. Directives are divided into simple directives and block directives. [...] The main context contains the events and http blocks."

In nginx the `http {}` block contains `server {}` blocks. We skip the `http {}` wrapper — our top level IS the http context.

```cpp
validateConfigs(configs);
```

**Why:** Run AFTER all server blocks are parsed. Cross-server checks (duplicate port+name) require seeing ALL blocks first — impossible mid-parse.

```cpp
std::sort(configs[i].locations.begin(), configs[i].locations.end(), LocationSorter());
```

**42 Subject:** §IV.3 — *"Specify rules or configurations on a URL/route (no regex required)."*

**nginx official:** From nginx.org on location matching:
> "nginx first checks prefix locations and selects the one with the longest matching prefix."

We sort longest-prefix first so Youssef's linear scan always picks the most specific match.

---

## parseServer() — Server Block

---

### listen

```cpp
size_t colon = val.find(':');
if (colon != string::npos)
{
    server.host = val.substr(0, colon);
    server.port = stoi98(val.substr(colon + 1));
}
else
{
    server.host = "0.0.0.0";
    server.port = stoi98(val);
}
```

**42 Subject:** §IV.3 — *"Define all the interface:port pairs on which your server will listen to."*
Also eval sheet: *"Setup multiple servers with different ports."*

**nginx official syntax:**
```
listen address[:port];
listen port;
listen unix:path;
```
> Default: `listen *:80 | *:8000;`
> Context: `server`
> "Sets the address and port for IP [...] on which the server will accept requests. Both address and port, or only address or only port can be specified."

**Key difference from nginx:** nginx supports IPv6 `[::]:80`, Unix sockets `unix:/path`, `ssl`, `http2`, `reuseport`, `backlog=N`. We support only `port` or `host:port`. That covers all eval cases.

```cpp
if (!isalldigits(port))
    fatalError("listen: port must be a number, got: '" + port + "'");
```

**Why:** `atoi("abc")` returns 0 silently. We reject non-numeric ports explicitly so the error message is clear.

```cpp
if (seen.listen) fatalError("duplicate 'listen' in server block");
```

**nginx official:** nginx allows multiple `listen` per server block. We allow only one — the subject doesn't require multi-listen and it simplifies the code.

---

### server_name

```cpp
if (pos < tokens.size() && tokens[pos] != ";")
    server.server_name = consume(tokens, pos, "server_name value");
expectSemicolon(tokens, pos);
```

**42 Subject:** §IV.3 — *"You can have other rules or configuration information in your file (e.g., a server name for a website if you plan to implement virtual hosts)."*
Eval sheet: *"Setup multiple servers with different hostnames (use curl --resolve)."*

**nginx official syntax:**
```
server_name name ...;
```
> Default: `server_name "";`
> Context: `server`
> "Sets names of a virtual server. [...] Server names can include an asterisk ('*') replacing the first or last part of a name (wildcard names). It is also possible to use regular expressions in server names, preceding the name with a tilde ('~')."

**Key difference from nginx:** nginx supports multiple names, wildcards, regex. We store exactly one string in `server.server_name`. That covers all eval cases (exact name match against `Host:` header).

---

### client_max_body_size

```cpp
server.max_body_size = parseBodySize(val);
```

**42 Subject:** §IV.3 — *"Set the maximum allowed size for client request bodies."*
Eval sheet: *"Limit the client body (curl -X POST ...)."*

**nginx official syntax:**
```
client_max_body_size size;
```
> Default: `client_max_body_size 1m;`
> Context: `http`, `server`, `location`
> "Sets the maximum allowed size of the client request body. If the size in a request exceeds the configured value, the 413 (Request Entity Too Large) error is returned to the client. Setting size to 0 disables checking of client request body size."

**Key difference from nginx:** nginx checks `Content-Length` header before reading body. We do the same. nginx also supports `g`/`G` gigabyte suffix and `0` = unlimited — we don't.

---

### error_page

```cpp
vector<string> args;
while (pos < tokens.size() && tokens[pos] != ";")
    args.push_back(consume(tokens, pos, "error_page args"));

string path = args.back();
for (size_t i = 0; i < args.size() - 1; ++i) {
    int error_code = stoi98(args[i]);
    if (error_code < 400 || error_code > 599)
        fatalError("error_page: code must be 400-599 ...");
    if (server.error_pages.count(error_code))
        fatalError("duplicate error_page code: ...");
    server.error_pages[error_code] = path;
}
```

**42 Subject:** §IV.1 — *"Your server must have default error pages if none are provided."*
Eval sheet: *"Setup a default error page (try to change the error 404)."*

**nginx official syntax:**
```
error_page code ... [=response] uri;
```
> Default: —
> Context: `http`, `server`, `location`, `if in location`
> "Defines the URI that will be shown for the specified errors. [...] It is possible to change the response code to another using the '=response' syntax."

**`args.back()` pattern:** All tokens except the last are error codes; the last is the file path. This supports `error_page 404 500 /error.html;` — mapping multiple codes to one file, same as nginx.

**`400–599` range:** Only 4xx and 5xx make sense as custom error pages. A custom page for 200 would never be shown by the error mechanism.

**Key difference from nginx:** nginx supports `=[response]` code override, named location `@name` redirect, external URL redirect. We store path only in `map<int, string>`.

---

### root (server level)

```cpp
default_root = consume(tokens, pos, "root value");
```

**42 Subject:** §IV.3 — *"Directory where the requested file should be located (e.g., if URL /kapouet is rooted to /tmp/www, URL /kapouet/pouic/toto/pouet will search for /tmp/www/pouic/toto/pouet)."*

**nginx official syntax:**
```
root path;
```
> Default: `root html;`
> Context: `http`, `server`, `location`, `if in location`
> "Sets the root directory for requests. [...] A path to the file is constructed by merely adding a URI to the value of the root directive. If a URI has to be modified, the alias directive should be used."

**Why `default_root` not directly on `server`:** Server-level root is stored in a local variable and inherited by locations in a second pass (see Root Inheritance below). nginx does the same — child location blocks inherit unset values from their parent context.

---

### location block entry

```cpp
string prefix = consume(tokens, pos, "location prefix");
if (prefix.empty() || prefix[0] != '/')
    fatalError("location: prefix must start with '/' ...");

for (size_t i = 0; i < server.locations.size(); ++i)
    if (server.locations[i].prefix == loc.prefix)
        fatalError("duplicate location: '" + loc.prefix + "'");

server.locations.push_back(loc);
```

**42 Subject:** §IV.3 — *"Specify rules or configurations on a URL/route (no regex required)."*

**nginx official syntax:**
```
location [ = | ~ | ~* | ^~ ] uri { ... }
location @name { ... }
```
> Context: `server`, `location`
> "Sets configuration depending on a request URI. [...] nginx first checks prefix locations and selects the one with the longest matching prefix. Then regular expressions are checked in order of appearance."

**nginx matching order:**
1. Exact `=` match → stop
2. Longest `^~` prefix → stop
3. Regex in config order
4. Longest prefix match

**Our matching:** Only step 4 — longest prefix match (no `=`, no regex, no `^~`). The subject says *"no regex required"*.

**Prefix must start with `/`:** From RFC 7230 §5.3.1 — URI origin-form always begins with `/`. A prefix without `/` could never match any real request.

**Duplicate prefix → fatalError:** Two locations with the same prefix make the second one unreachable. Reject at startup.

---

### Root + Index Inheritance

```cpp
for (size_t i = 0; i < server.locations.size(); ++i)
{
    if (server.locations[i].root.empty() && !default_root.empty())
        server.locations[i].root = default_root;
    if (server.locations[i].index.empty() && !default_index.empty())
        server.locations[i].index = default_index;
}
for (size_t i = 0; i < server.locations.size(); ++i)
    if (server.locations[i].root.empty())
        fatalError("location '" + server.locations[i].prefix + "' has no root directive");
```

**nginx official:** nginx inherits directives from the enclosing context. Location blocks inherit `root`, `index`, `error_page` etc. from the server block if not overridden.

**Security:** If a location still has no root after inheritance → `fatalError()`. Without a root, the executor resolves paths relative to the server's CWD — which means `GET /main.cpp` would serve your source code to anyone.

---

## parseLocation() — Location Block

---

### root (location level)

```cpp
loc.root = consume(tokens, pos, "root value");
```

**42 Subject:** §IV.3 — *"Directory where the requested file should be located."*

**nginx official:** Same as server-level root, but overrides server root for this location only. nginx appends the full URI to root: `root /data; GET /browse/file.txt → /data/browse/file.txt`. Use `alias` if you want to strip the location prefix — we don't support `alias`.

---

### index

```cpp
loc.index = consume(tokens, pos, "index value");
```

**42 Subject:** §IV.3 — *"Default file to serve when the requested resource is a directory."*
Eval sheet: *"Try to get a default file to answer if the request is a directory."*

**nginx official syntax** (from ngx_http_index_module):
```
index file ...;
```
> Default: `index index.html;`
> Context: `http`, `server`, `location`
> "Defines files that will be used as an index. The file name can contain variables. Files are checked in the specified order. The last element of the list can be a file with an absolute path."

**Key difference from nginx:** nginx supports multiple fallback files checked in order. We store one file only — enough for the eval.

---

### autoindex

```cpp
if (val != "on" && val != "off")
    fatalError("autoindex: must be 'on' or 'off' ...");
loc.autoindex = (val == "on");
```

**42 Subject:** §IV.3 — *"Enabling or disabling directory listing."*
Eval sheet: *"Try to list a directory."*

**nginx official syntax:**
```
autoindex on | off;
```
> Default: `autoindex off;`
> Context: `http`, `server`, `location`
> "Enables or disables the directory listing output."

**Key difference from nginx:** nginx supports `autoindex_exact_size`, `autoindex_format` (json/xml/html), `autoindex_localtime`. We generate plain HTML only.

---

### methods

```cpp
while (pos < tokens.size() && tokens[pos] != ";") {
    string method = consume(tokens, pos, "method value");
    if (!isValidMethod(method))
        fatalError("methods: '" + method + "' is not allowed — use GET, POST, DELETE");
    loc.methods.push_back(method);
}
```

**42 Subject:** §IV.3 — *"List of accepted HTTP methods for the route."*
Eval sheet: *"Setup a list of methods accepted by a certain route (e.g. try to DELETE something when it's not allowed)."*

**nginx equivalent** (not a direct equivalent — different mechanism):
```
limit_except method ... { deny all; }
```
nginx's `limit_except` denies listed methods. Our `methods` whitelist does the opposite — only listed methods are allowed. The result is the same: unlisted methods return 405.

**Only GET, POST, DELETE:** The 42 subject requires only these three. `isValidMethod()` rejects anything else at parse time so you can't accidentally allow `PATCH` or `OPTIONS`.

---

### cgi_ext + cgi_binary

```cpp
loc.cgi_ext    = consume(tokens, pos, "cgi_ext value");
loc.cgi_binary = consume(tokens, pos, "cgi_binary value");
```

**42 Subject:** §IV.3 — *"Execution of CGI, based on file extension (for example .php)."*
Also: *"Your server should support at least one CGI (php-CGI, Python, and so forth)."*
Also: *"The CGI should be run in the correct directory for relative path file access."*

**nginx equivalent** (completely different architecture):
```nginx
location ~ \.php$ {
    fastcgi_pass 127.0.0.1:9000;
    fastcgi_param SCRIPT_FILENAME $document_root$fastcgi_script_name;
}
```
nginx uses FastCGI (persistent process via PHP-FPM). We use `fork()` + `execve()` — one new process per request. The subject explicitly requires fork+exec.

**Linux-only paths:** `/usr/bin/php-cgi`, `/usr/bin/python3`. Never Homebrew paths — eval machine is Ubuntu 22.04.

---

### upload_store

```cpp
loc.upload_store = consume(tokens, pos, "upload_store value");
```

**42 Subject:** §IV.3 — *"Make the route able to accept uploaded files and configure where they should be saved."*
Eval sheet: *"Upload a file to the server and then get it back."*

**nginx equivalent:** No built-in nginx equivalent. nginx uses `proxy_pass` to an upstream or a third-party upload module. Our `upload_store` is a **custom directive** from the 42 subject.

---

### return (redirect)

```cpp
loc.redirect_code = stoi98(code);
if (loc.redirect_code != 301 && loc.redirect_code != 302)
    fatalError("return: code must be 301 or 302 ...");
loc.redirect_url = consume(tokens, pos, "return url");
if (loc.redirect_url.empty() || loc.redirect_url == ";")
    fatalError("return: URL cannot be empty");
```

**42 Subject:** §IV.3 — *"HTTP redirection."*
Eval sheet: *"Try a redirected URL."*

**nginx official syntax:**
```
return code [text];
return code URL;
return URL;
```
> Context: `server`, `location`, `if`
> "Stops processing and returns the specified code to a client. [...] Starting from version 0.8.42, it is possible to specify either a redirect URL (for codes 301, 302, 303, 307, and 308) or the response body text (for other codes)."

**Only 301 and 302:** These are the two redirect codes required by the eval sheet. 301 = permanent (browser caches it), 302 = temporary (browser re-checks each time). Other 3xx codes (303, 307, 308) are not required.

**Empty URL → fatalError:** An empty redirect URL would send `Location:` with no value — browsers handle this unpredictably. Reject at parse time.

---

## parseBodySize()

```cpp
if (value.empty()) {return 1048576;}
```

**nginx official:** Default `client_max_body_size 1m;` = 1,048,576 bytes. We match this default.

```cpp
bool hasUnit = (unit == 'M' || unit == 'm' || unit == 'K' || unit == 'k');
string num = hasUnit ? value.substr(0, value.size() - 1) : value;

if (unit == 'M' || unit == 'm') multiplier = 1024 * 1024;
else if (unit == 'K' || unit == 'k') multiplier = 1024;
```

**nginx official:** The `client_max_body_size` directive accepts size values with suffix:
> Suffixes `k` or `K` for kilobytes, `m` or `M` for megabytes, `g` or `G` for gigabytes.

We support `k`/`K` and `m`/`M`. Both upper and lowercase, matching nginx exactly. We don't support `g`/`G` (not needed for eval).

```cpp
if (!isalldigits(num))
    fatalError("client_max_body_size: invalid number in '" + value + "'");
```

**Why:** `strtoul("abc", ...)` returns 0 silently. We reject non-numeric values explicitly.

---

## validateConfigs()

```cpp
if (configs[i].port <= 0 || configs[i].port > 65535)
    fatalError("invalid port ...");
```

**TCP standard:** Port 0 is reserved by the OS. Port 65535 is the maximum (16-bit unsigned integer). Ports outside 1–65535 cannot be bound.

**42 Subject eval sheet:** *"In the configuration, try to setup the same port multiple times. It should not work."*

```cpp
if (configs[i].port == configs[j].port &&
    configs[i].server_name == configs[j].server_name)
    fatalError("duplicate server: port ... with server_name ...");
```

**42 Subject eval sheet:** *"In the configuration, try to setup the same port multiple times. It should not work."*

**nginx official:** nginx rejects duplicate (port, server_name) pairs. Two server blocks with the same port + same server_name are indistinguishable — the router cannot choose between them.

**Important:** Same port + DIFFERENT server_name = allowed. That is virtual hosting — the whole point of `server_name`.

---

## Eval Questions

These are questions you asked or things that come up at eval. Know all of these.

---

**Q: Why do we use `methods` instead of nginx's `limit_except`?**
> `limit_except` is part of nginx's access control module — it denies listed methods via allow/deny rules. The 42 subject asks us to define allowed methods per location, which maps directly to a simple whitelist. We implemented `methods` as a custom directive that stores allowed methods in a vector. Any method not in the list returns 405.

---

**Q: What happens if someone puts an unknown directive in your config?**
> `skipUnknown()` prints a yellow warning to stderr and skips to the next semicolon. The server does not crash. This mirrors nginx's behavior of logging unknown directives without aborting.

---

**Q: What happens if root is missing from a location?**
> If a location has no `root` and the server block has no `root` to inherit, `parseServer()` calls `fatalError()` — the server refuses to start. This prevents silent empty-root bugs where requests would resolve to the process's CWD, potentially exposing source code.

---

**Q: How does location matching work?**
> After parsing, `LocationSorter` sorts all locations longest-prefix first. `Router::matchLocation()` does a linear scan — first match wins. This is equivalent to nginx's default prefix matching behavior (no modifiers). The subject says "no regex required."

---

**Q: Why only 301 and 302 for redirects?**
> The eval sheet only tests `return 301 URL;` and `return 302 URL;`. 301 = Moved Permanently (browser caches it — search engines update their index). 302 = Found (temporary — browser re-requests from original URL next time). Other 3xx codes are out of scope.

---

**Q: What is virtual hosting and how does your code implement it?**
> Virtual hosting means multiple websites on the same IP:port, distinguished by the `Host:` header. Ayman accepts the connection. My parser extracts the `Host:` header. Youssef's `matchServerConfig()` compares it against each `ServerConfig.server_name`. The matched index is stored in `client.server_idx`. Example: `site1.local:8080` → config[0], `site2.local:8080` → config[1] — same port, different config blocks, different roots.

---

**Q: What does `server_name ""` (empty) mean?**
> An empty `server_name` is a catch-all — it matches any `Host:` header that doesn't match a more specific server block. Useful as a default server.

---

**Q: Why does your parser call `fatalError()` on duplicate directives when nginx just uses the last value?**
> nginx silently uses the last value. We reject duplicates loudly at startup so there's no ambiguity at eval. A duplicate `listen` or `root` is almost always a typo — failing fast with a clear error message is better than silently picking one value.

---

**Q: What is the `ServerSeenFlags` struct?**
> A struct of bools, one per singleton directive (`listen`, `server_name`, `root`, etc.). When a directive is first parsed, its flag is set true. If it appears again → `fatalError()`. It's the duplicate-detection mechanism.

---

**Q: How does the config file get from disk to your data structures?**
> 3-step pipeline:
> 1. `tokenize()` — reads file line by line, strips comments, pads `{`/`}`/`;` with spaces, splits by whitespace into a flat `vector<string>`
> 2. `parse()` → `parseServer()` → `parseLocation()` — consumes tokens one by one, builds `ServerConfig` and `LocationBlock` structs
> 3. `validateConfigs()` + `sort()` — cross-server validation and longest-prefix sort

---

**Q: What exactly does `client_max_body_size 10m;` do in your code?**
> `parseBodySize("10m")` extracts `"10"`, multiplier = 1024*1024, returns 10,485,760. This is stored in `ServerConfig.max_body_size`. Ayman passes it to `HttpParser::parse()` on every recv. The parser checks it in `parseBody()` and `unchunkBody()` — if the body exceeds this, it sends 413 Content Too Large.
