# Webserv vs nginx — Config Directive Reference

Every directive we parse, compared against the real nginx documentation.
Use this to defend config decisions at eval.

## Table of Contents

- [Directive Quick Reference](#directive-quick-reference)
- [How our parser works](#how-our-parser-works)
- [Server Block Directives](#server-block-directives)
  - [listen](#listen)
  - [server_name](#server_name)
  - [client_max_body_size](#client_max_body_size)
  - [error_page](#error_page)
  - [root (server level)](#root-server-level)
  - [index (server level)](#index-server-level)
- [Location Block Directives](#location-block-directives)
  - [location](#location)
  - [methods](#methods-our-custom-directive)
  - [root (location level)](#root-location-level)
  - [autoindex](#autoindex)
  - [upload_store](#upload_store-our-custom-directive)
  - [cgi_ext](#cgi_ext-our-custom-directive)
  - [cgi_binary](#cgi_binary-our-custom-directive)
  - [return](#return-redirect)
- [What we intentionally skip](#what-we-intentionally-skip)
- [Eval defense answers](#eval-defense-answers)
- [listen — Full nginx vs webserv breakdown](#listen--full-nginx-vs-webserv-breakdown)

---

## Directive Quick Reference

| Directive | One-liner |
|---|---|
| `listen` | Which port to accept connections on |
| `server_name` | Hostname matched against `Host:` for virtual hosting |
| `client_max_body_size` | Max body size — exceeded → 413 |
| `error_page` | Maps error code to custom HTML file |
| `root` (server) | Base filesystem directory, default for all locations |
| `index` (server) | File to serve for directory requests, default for all locations |
| `location` | Rules block for a URI prefix — longest match wins |
| `methods` | Allowed HTTP methods whitelist — others → 405 |
| `root` (location) | Overrides server root for this location only |
| `autoindex` | Serves directory listing when no index file exists |
| `upload_store` | Directory where POST uploads are saved |
| `cgi_ext` | Extension that triggers CGI execution |
| `cgi_binary` | Path to interpreter passed to `execve()` |
| `return` | Redirects client with 301 or 302 |

---

## How our parser works (high level)

```
ConfigParser::tokenize()   → splits file into tokens (handles {, }, ;, # comments)
ConfigParser::parse()      → top-level loop — only "server" blocks allowed
ConfigParser::parseServer() → reads server-level directives
ConfigParser::parseLocation() → reads location-level directives
```

Unknown directives → `skipUnknown()` → prints a yellow warning, skips to `;`. Server does not crash.
Duplicate directives → `fatalError()` → exits immediately. No silent overwrites.

---

## Server Block Directives

---

### `listen`
> Tells the server which port (and optional IP) to accept connections on.

**Our syntax:**
```nginx
listen 8080;
listen 127.0.0.1:8080;
```

**Our behavior:**
- Accepts `port` only → binds to `0.0.0.0:<port>`
- Accepts `host:port` → binds to `<host>:<port>`
- Port must be digits only — validated with `isalldigits()`
- Duplicate `listen` in same server block → `fatalError()`
- Valid range enforced in `validateConfigs()`: port must be 1–65535

**nginx official syntax** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_core_module.html#listen)):
```nginx
listen address[:port] [default_server] [ssl] [backlog=N] [rcvbuf=size] ...;
listen port;
listen unix:path;
```
- Default: `listen *:80` (or `*:8000` if not root)
- Context: `server`
- Supports: IPv6 `[::]:80`, Unix sockets `unix:/path`, `default_server` flag, `ssl`, `backlog`, `reuseport`

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| IPv6 | `[::]:80` | NOT supported |
| Unix sockets | `unix:/path` | NOT supported |
| `default_server` flag | yes | NOT supported |
| `ssl` flag | yes | NOT supported |
| Multiple `listen` per server | yes | NO — only one |

---

### `server_name`
> The hostname this server block responds to — matched against the `Host:` header for virtual hosting.

**Our syntax:**
```nginx
server_name localhost;
server_name site2.local;
```

**Our behavior:**
- Stores exactly one name in `server.server_name`
- Used by `Router::matchServerConfig()` — compared against the `Host:` request header
- Empty `server_name` → matches any host (default server behavior)
- Duplicate `server_name` in same server block → `fatalError()`
- Two servers with same port AND same server_name → `fatalError()` in `validateConfigs()`

**nginx official syntax** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_core_module.html#server_name)):
```nginx
server_name name ...;
```
- Default: `server_name "";`
- Context: `server`
- Supports multiple names: `server_name example.com www.example.com;`
- Supports wildcards: `server_name *.example.com;`
- Supports regex: `server_name ~^www\d+\.example\.com$;`
- Empty string `""` catches requests with no Host header

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| Multiple names | yes | NO — only one |
| Wildcards `*.example.com` | yes | NOT supported |
| Regex `~^...` | yes | NOT supported |
| No-Host fallback `""` | yes | partial (empty string matches) |

---

### `client_max_body_size`
> The maximum size of a request body — anything larger is rejected with 413 before it's fully read.

**Our syntax:**
```nginx
client_max_body_size 10m;
client_max_body_size 1m;
client_max_body_size 500k;
client_max_body_size 1048576;   # plain bytes
```

**Our behavior:**
- Parsed by `parseBodySize()` — supports `m`/`M` (megabytes), `k`/`K` (kilobytes), or plain digits (bytes)
- Stored in `server.max_body_size` as `size_t` (bytes)
- Passed to `HttpParser::parseBody()` and `unchunkBody()` as `max_body_size`
- Exceeded → `setError(req, 413, STATUS_413)` — 413 Content Too Large
- Subject quote: *"Set the maximum allowed size for client request bodies"*
- Duplicate → `fatalError()`

**nginx official syntax** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_core_module.html#client_max_body_size)):
```nginx
client_max_body_size size;
```
- Default: `client_max_body_size 1m;`
- Context: `http`, `server`, `location`
- `0` = unlimited
- Suffixes: `k`/`K` = kilobytes, `m`/`M` = megabytes, `g`/`G` = gigabytes
- Checks `Content-Length` header — if above limit, nginx returns 413 before reading the body

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| `g`/`G` gigabytes suffix | yes | NOT supported |
| `0` = unlimited | yes | NOT supported (0 = 0 bytes) |
| Per-location override | yes | server-level only |
| Checks Content-Length before reading | yes | yes (same behavior) |

---

### `error_page`
> Maps an HTTP error code to a custom HTML file — served instead of the default error response.

**Our syntax:**
```nginx
error_page 404 ./www/errors/404.html;
error_page 400 403 ./www/errors/4xx.html;   # multiple codes → same page
```

**Our behavior:**
- Stores in `server.error_pages` as `map<int, string>` — code → file path
- Codes must be 400–599, digits only — validated in `parseServer()`
- Duplicate code in same server block → `fatalError()`
- `ResponseBuilder::buildError()` checks `error_pages.count(code)` first — serves custom file if found
- Multiple codes pointing to same page: each gets its own map entry

**nginx official syntax** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_core_module.html#error_page)):
```nginx
error_page code ... [=[response]] uri;
```
- Default: —
- Context: `http`, `server`, `location`, `if in location`
- `=[response]` changes the response code: `error_page 404 =200 /empty.gif;`
- URI can be an internal redirect: `error_page 500 /50x.html;`
- Can redirect to a named location: `error_page 404 @fallback;`

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| `=[response]` code override | yes | NOT supported |
| Named location redirect `@name` | yes | NOT supported |
| Per-location `error_page` | yes | server-level only |
| External redirect (full URL) | yes | NOT supported |

---

### `root` (server level)
> The base filesystem directory — URIs are appended to this path to find the actual file. Default for all locations.

**Our syntax:**
```nginx
root ./www/site1;
```

**Our behavior:**
- Stored as `default_root` in `parseServer()` — inherited by all locations that don't define their own `root`
- Inheritance happens at the end of `parseServer()`: loops all locations, sets `loc.root = default_root` if empty
- Location with no `root` after inheritance → `fatalError()`
- Duplicate `root` in server block → `fatalError()`

**nginx official syntax** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_core_module.html#root)):
```nginx
root path;
```
- Default: `root html;`
- Context: `http`, `server`, `location`, `if in location`
- nginx appends the URI to root: `root /data; GET /images/1.png` → `/data/images/1.png`
- Can use variables: `root /data/$host;`

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| Variables in path | yes | NOT supported |
| `alias` alternative | yes | NOT supported |
| Inheritance | yes (same logic) | yes |

---

### `index` (server level)
> The file to serve when a GET request points to a directory. Default for all locations.

**Our syntax:**
```nginx
index index.html;
```

**Our behavior:**
- Stored as `default_index` — inherited by locations the same way as `root`
- Used by Executor when a GET request hits a directory
- Only one file supported
- Duplicate → `fatalError()`

**nginx official syntax** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_core_module.html#index)):
```nginx
index file ...;
```
- Default: `index index.html;`
- Context: `http`, `server`, `location`
- Supports multiple fallback files: `index index.html index.php /fallback.html;`
- nginx tries each file in order — serves first found

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| Multiple fallback files | yes | NO — only one |
| Absolute path fallback | yes | NOT supported |

---

## Location Block Directives

---

### `location`
> Defines a block of rules for URIs that start with a given prefix — the longest matching prefix wins.

**Our syntax:**
```nginx
location / { ... }
location /upload/ { ... }
location /cgi-bin/ { ... }
```

**Our behavior:**
- Only **prefix matching** — no modifiers
- Prefix must start with `/` — validated in `parseServer()`
- Duplicate prefix in same server block → `fatalError()`
- After parsing, all locations sorted longest-prefix first by `LocationSorter` comparator
- `Router::matchLocation()` does linear scan — first match wins (longest prefix wins)

**nginx official syntax** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_core_module.html#location)):
```nginx
location [ = | ~ | ~* | ^~ ] uri { ... }
location @name { ... }
```
- `=`   exact match (highest priority)
- `^~`  prefix match, stops regex search
- `~`   case-sensitive regex
- `~*`  case-insensitive regex
- none  prefix match (longest wins)
- `@`   named location (internal redirects only)

**nginx matching order:**
1. Exact `=` match → stop
2. Longest `^~` prefix → stop
3. Regex in config order (first match wins)
4. Longest prefix match

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| Exact match `=` | yes | NOT supported |
| Regex `~` / `~*` | yes | NOT supported |
| `^~` stop regex | yes | NOT supported |
| Named locations `@` | yes | NOT supported |
| Nested locations | yes | NOT supported |
| Our matching algorithm | longest prefix (same as nginx default) | same |

---

### `methods` (our custom directive)
> Whitelist of HTTP methods allowed in this location — any other method returns 405.

**Our syntax:**
```nginx
methods GET;
methods GET POST DELETE;
```

**Our behavior:**
- Stored in `loc.methods` as `vector<string>`
- Only `GET`, `POST`, `DELETE` allowed — `isValidMethod()` rejects anything else → `fatalError()`
- Router checks method against `loc.methods` — not listed → 405 Method Not Allowed
- No duplicates check (vector allows repeats — harmless)

**nginx equivalent** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_core_module.html#limit_except)):
```nginx
limit_except method ... {
    deny all;
}
```
- nginx uses `limit_except` — denies all listed methods via access rules
- Much more complex: uses allow/deny rules, not a simple whitelist
- nginx allows all methods by default — `limit_except` restricts

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| Directive name | `limit_except` | `methods` (custom) |
| Direction | deny listed methods | allow listed methods only |
| Access control integration | yes (deny/allow) | NOT supported |

---

### `root` (location level)
> Overrides the server-level root for this specific location only.

**Our syntax:**
```nginx
location /browse/ {
    root ./www/browse_files;
}
```

**Our behavior:**
- Overrides server-level `root` for this location
- `loc.root` stored directly in `LocationBlock`
- Duplicate → `fatalError()`
- If empty after inheritance → `fatalError()` — every location MUST have a root

**nginx behavior:**
- Same inheritance — location `root` overrides server `root`
- nginx appends the full URI: `root /data; GET /browse/file.txt` → `/data/browse/file.txt`
- Use `alias` if you want to strip the location prefix from the path

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| `alias` (strip prefix) | yes | NOT supported |
| Variables in path | yes | NOT supported |

---

### `autoindex`
> When `on`, serves an HTML listing of directory contents instead of returning 404 when no index file exists.

**Our syntax:**
```nginx
autoindex on;
autoindex off;
```

**Our behavior:**
- Stored as `loc.autoindex` (bool)
- Default: `false`
- When `on` and GET hits a directory with no index file → Executor generates HTML directory listing
- Subject quote: *"Enabling or disabling directory listing"*
- Duplicate → `fatalError()`
- Value must be exactly `on` or `off` — anything else → `fatalError()`

**nginx official syntax** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_autoindex_module.html#autoindex)):
```nginx
autoindex on | off;
```
- Default: `autoindex off;`
- Context: `http`, `server`, `location`
- Related: `autoindex_exact_size`, `autoindex_format` (json/xml/html), `autoindex_localtime`

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| `autoindex_exact_size` | yes (show bytes vs human) | NOT supported |
| `autoindex_format json/xml` | yes | NOT supported — HTML only |
| `autoindex_localtime` | yes | NOT supported |

---

### `upload_store` (our custom directive)
> The directory where uploaded files are saved when a POST request arrives at this location.

**Our syntax:**
```nginx
upload_store ./www/upload;
```

**Our behavior:**
- Stored in `loc.upload_store`
- When POST request arrives at this location, Executor writes `req.body` to a file in this directory
- File name generated from timestamp or request data
- No nginx equivalent — this is a **custom directive** from the 42 subject

**nginx equivalent:**
nginx has an `upload` module (third-party, not built-in) or uses `proxy_pass` to an upstream. Not comparable.

**Subject quote:** *"Make the route able to accept uploaded files and configure where they should be saved."*

---

### `cgi_ext` (our custom directive)
> The file extension that triggers CGI execution — requests ending with this extension run a script instead of serving a file.

**Our syntax:**
```nginx
cgi_ext .php;
cgi_ext .py;
```

**Our behavior:**
- Stored in `loc.cgi_ext`
- Router checks if requested URI ends with this extension → triggers CGI path
- Must be paired with `cgi_binary`
- Duplicate → `fatalError()`

**nginx equivalent:**
nginx uses `fastcgi_pass` with `fastcgi_param` to communicate with PHP-FPM via FastCGI protocol — completely different architecture. Our approach uses direct `fork()` + `exec()`.

```nginx
# nginx does it this way:
location ~ \.php$ {
    fastcgi_pass 127.0.0.1:9000;
    fastcgi_param SCRIPT_FILENAME $document_root$fastcgi_script_name;
}
```

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| Protocol | FastCGI (persistent process) | fork + exec (new process per request) |
| PHP handler | php-fpm (daemon) | php-cgi (spawned per request) |
| Performance | much higher | lower (fork cost per request) |
| Subject requirement | — | fork + exec required |

---

### `cgi_binary` (our custom directive)
> The absolute path to the interpreter that executes the CGI script — passed directly to `execve()`.

**Our syntax:**
```nginx
cgi_binary /usr/bin/php-cgi;
cgi_binary /usr/bin/python3;
```

**Our behavior:**
- Stored in `loc.cgi_binary`
- Path to the interpreter binary — passed as first argument to `execve()`
- Must be absolute path (`/usr/bin/...`) — Linux eval machine paths only
- **Never Homebrew paths** (`/opt/homebrew/...`) — eval machine is Ubuntu 22.04
- Duplicate → `fatalError()`

**nginx equivalent:** `fastcgi_pass` address — nginx doesn't exec binaries directly.

---

### `return` (redirect)
> Immediately redirects the client to another URL with a 301 (permanent) or 302 (temporary) response.

**Our syntax:**
```nginx
return 301 /;
return 302 /new-path/;
```

**Our behavior:**
- Stored as `loc.redirect_code` (int) and `loc.redirect_url` (string)
- Only `301` and `302` accepted — anything else → `fatalError()`
- Router detects redirect → `ResponseBuilder::buildRedirect()` adds `Location:` header
- Duplicate → `fatalError()`

**nginx official syntax** ([nginx.org](https://nginx.org/en/docs/http/ngx_http_rewrite_module.html#return)):
```nginx
return code;
return code URL;
return URL;
```
- Context: `server`, `location`, `if`
- Supports all 3xx codes, also 4xx/5xx (to abort with error)
- URL can be absolute: `return 301 https://example.com/;`
- Can use variables: `return 301 $scheme://example.com$request_uri;`
- `return 200 "text"` — return body directly

**Key differences:**
| Feature | nginx | Our webserv |
|---|---|---|
| Codes supported | any | 301 and 302 only |
| Absolute URLs | yes | yes |
| Variables | yes | NOT supported |
| Return with body `200 "text"` | yes | NOT supported |

---

## What we intentionally skip (nginx has it, we don't)

| nginx directive | Why we skip it |
|---|---|
| `include` | Nested config files — not required by subject |
| `upstream` | Load balancing — not required |
| `proxy_pass` | Reverse proxy — not required |
| `ssl_certificate` | HTTPS/TLS — not required |
| `gzip` | Compression — not required |
| `if` blocks | Too complex, not required |
| `rewrite` | Regex URL rewriting — not required |
| `access_log` / `error_log` | Logging — not required |
| `try_files` | Fallback file chains — not required |
| `fastcgi_pass` | FastCGI — we use fork+exec instead |
| `add_header` | Custom response headers — not required |
| `expires` | Cache control — not required |

---

## Eval defense answers

**"Why did you choose to use `methods` instead of nginx's `limit_except`?"**
> "`limit_except` is part of nginx's access control module — it denies listed methods via allow/deny rules. The 42 subject asks us to define allowed methods per location, which maps directly to a simple whitelist. We implemented `methods` as a custom directive that stores allowed methods in a vector. Any method not in the list returns 405."

**"What happens if someone puts an unknown directive in your config?"**
> "`skipUnknown()` prints a yellow warning to stderr and skips to the next semicolon. The server does not crash. This mirrors nginx's behavior of logging unknown directives without aborting."

**"What happens if root is missing from a location?"**
> "If a location has no `root` and the server block has no `root` to inherit, `parseServer()` calls `fatalError()` — the server refuses to start. This prevents silent empty-root bugs where requests would resolve to the process's current working directory."

**"How does location matching work?"**
> "After parsing, `LocationSorter` sorts all locations longest-prefix first. `Router::matchLocation()` does a linear scan — first match wins. This is equivalent to nginx's default prefix matching behavior (no modifiers)."

---

## `listen` — Full nginx vs webserv breakdown

**nginx supports:**
```nginx
listen 80;
listen 127.0.0.1:80;
listen [::]:80;                    # IPv6
listen unix:/var/run/nginx.sock;   # Unix socket
listen 80 default_server;
listen 443 ssl;
listen 80 backlog=512;
```

**Our webserv supports only:**
```nginx
listen 8080;            # port only → binds 0.0.0.0:port
listen 127.0.0.1:8080;  # host:port
```

**If an evaluator asks why:**
> "The 42 subject says to be inspired by nginx's config format, not implement it fully. `listen` with just a port or `host:port` covers all eval cases. IPv6, Unix sockets, `ssl`, and `default_server` flags are not required by the subject and are out of scope."

**What we do validate:**
- Port must be digits only → `isalldigits()` → `fatalError()` if not
- Port range 1–65535 checked in `validateConfigs()`
- Duplicate `listen` in same server block → `fatalError()`
