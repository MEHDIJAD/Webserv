# Eval Prep — Concepts & Answers

Format for every entry: **concept → where in code → what it does → why (RFC + subject)**

---

## Youssef's Part — Router + Executor + ResponseBuilder

### The simple mental model

```
Router          = GPS       — "where do we go and how?"
Executor        = worker    — "do the actual job"
ResponseBuilder = packaging — "wrap the result into HTTP"
```

---

### Router — 5 functions

**`matchServerConfig()`** — pick the right server block

```
reads Host: header → strips port → loops configs
→ finds matching server_name + port → returns config index
→ no match → fallback to first config on that port
```

**`route()`** — the main decision maker

```
1. hasPathTraversal()   "../" in URI?          → 400
2. urlDecode()          decode %20 → space
3. hasPathTraversal()   check again after decode → 400
4. matchLocation()      find which location block matches → 404 if none
5. checkMethod()        method allowed?         → 405
6. redirect_code != 0?                          → REDIRECT
7. upload_store set?                            → UPLOAD_FILE
8. URI ends with .php/.py?                      → RUN_CGI
9. access(F_OK)         file exists?            → 404
10. access(R_OK)        readable?               → 403
11. stat() → directory?
    has index? → SERVE_STATIC (index file)
    autoindex? → SERVE_AUTOINDEX
    nothing    → 403
12. regular file?
    DELETE method → DELETE_FILE
    otherwise     → SERVE_STATIC
```

**`matchLocation()`** — longest prefix match

```
loops locations (sorted longest first by ConfigParser)
first match wins → returns pointer to LocationBlock
```

**`resolvePath()`** — build the disk path

```
root + (uri minus prefix)

GET /upload/photo.jpg, prefix=/upload/, root=./www/upload
→ strip prefix → "photo.jpg"
→ ./www/upload/photo.jpg
```

**`hasPathTraversal()`** — security check

```
checks: /../  ..%2F  %2E%2E  ..%2f
→ attacker trying to escape root → 400
```

---

### Executor — 5 functions

**`serveStatic()`** — read a file and return it

```
access(F_OK) → exists?   → 404
access(R_OK) → readable? → 403
ifstream → read entire file into body
getMimeType() → .html→text/html  .jpg→image/jpeg
→ 200 response
```

**`deleteFile()`** — delete a file

```
stat() → exists? → 404
unlink() → delete → failed? → 500
→ 204 No Content
```

**`uploadFile()`** — save POST body to disk

```
read Content-Disposition → extract filename
open file at upload_store/filename
write req.body to file
→ 201 Created + Location header
```

**`generateAutoindex()`** — HTML directory listing

```
opendir() → readdir() → loop entries
each entry: name, last modified, size
build HTML table with clickable links
→ returns HTML string
```

**`runCgi()`** — execute a script (non-blocking)

```
write req.body → temp file     (script's stdin)
pipe(pipe_out)                 (script's stdout)
fork()

  CHILD:
    dup2(temp_file  → STDIN)
    dup2(pipe_out[1] → STDOUT)
    execve(php-cgi or python3, script, envp)

  PARENT (returns immediately):
    close(pipe_out[1])
    fcntl(pipe_out[0], O_NONBLOCK)
    store: cgi_pid, cgi_stdout_fd, cgi_start
    state = EXECUTING_CGI
    → Ayman's epoll watches the pipe from here
```

---

### ResponseBuilder — 3 functions

**`assemble()`** — build the raw HTTP wire string

```
"HTTP/1.1 200 OK\r\n"
"Server: webserv\r\n"
"Date: Mon, 11 May 2026 ...\r\n"
"Content-Length: 42\r\n"
"Content-Type: text/html\r\n"
"\r\n"
"<html>...</html>"
```

Special: 204 → no Content-Length, no body (RFC 7230 §3.3).

**`buildError()`** — build an error response

```
look up cfg.error_pages[code]
→ file found → read custom HTML from disk
→ not found  → "<html><body><h1>404 Not Found</h1></body></html>"
```

**`buildRedirect()`** — build 301/302

```
Location: /new/url
body: HTML with clickable link
```

---

### Full flow end to end — one real request

```
Request: GET /browse/photo.jpg

Ayman:    recv() → HttpParser.parse() → complete → dispatch()

Router:   matchServerConfig()  → server block 0 (Host: localhost)
          route():
            matchLocation("/browse/") → found
            checkMethod("GET")        → allowed
            resolvePath()             → ./www/browse_files/photo.jpg
            access(F_OK)              → exists ✅
            access(R_OK)              → readable ✅
            stat() → regular file     → SERVE_STATIC

Executor: serveStatic()
            open file → read bytes
            getMimeType(".jpg") → "image/jpeg"
            → HttpResponse{200, body=<bytes>}

Builder:  assemble() → raw HTTP string → client.send_buffer

Ayman:    EPOLLOUT → send() → done
```

---

## Ayman's Part — The epoll Event Loop

### The simple mental model

Ayman's code is a **waiter in a restaurant**. One waiter, many tables. He doesn't stand at one table waiting — he walks around checking who needs him.

```
epoll_wait = the waiter looking around the room
EPOLLIN    = "this table needs something" (data arrived)
EPOLLOUT   = "this table is ready to receive food" (can send)
```

### The full flow — one request start to finish

```
1. SERVER STARTS
   setupSockets()
   → create socket → bind port → listen
   → register with epoll (watch for new connections)

2. CLIENT CONNECTS
   epoll fires on listen fd
   → acceptClient()
   → accept() gives us a new fd
   → fcntl(O_NONBLOCK)       ← must be non-blocking
   → add to epoll (EPOLLIN)  ← watch for data

3. CLIENT SENDS REQUEST
   epoll fires EPOLLIN on client fd
   → readClient()
   → recv() reads bytes into recv_buffer
   → HttpParser.parse()      ← Mehdi's parser
   → if not complete: return and wait for more
   → if complete: dispatch()

4. DISPATCH — decide what to do
   → router.matchServerConfig()  ← pick right server block
   → router.route()              ← get directive
   → switch:
       static file  → exec.serveStatic()
       autoindex    → exec.generateAutoindex()
       upload       → exec.uploadFile()
       delete       → exec.deleteFile()
       redirect     → builder.buildRedirect()
       CGI          → exec.runCgi() → go to step 4b
       error        → builder.buildError()
   → builder.assemble() → send_buffer
   → switch client to EPOLLOUT

4b. CGI PATH (async)
   → runCgi() forks the script, returns immediately
   → register CGI pipe with epoll (EPOLLIN)
   → epoll fires when script writes output
   → handleCgiRead() accumulates output
   → when pipe closes (EOF): parse CGI output → assemble → EPOLLOUT

5. SERVER SENDS RESPONSE
   epoll fires EPOLLOUT on client fd
   → writeClient()
   → send() drains send_buffer
   → if partial: return, wait for next EPOLLOUT
   → if fully sent:
       keep-alive? → reset everything → back to step 3
       connection: close → closeClient()

6. CLOSE CLIENT
   closeClient()
   → kill CGI if still running + waitpid()
   → close pipe fd
   → delete temp file
   → remove from epoll
   → close fd
```

### CGI timeout — runs every loop tick

```
checkCgiTimeouts()  ← called after every epoll_wait
→ for each client running CGI:
    if time > 5 seconds:
        SIGKILL + waitpid()
        send 504 Gateway Timeout
```

`epoll_wait` has a 1000ms timeout so this fires at least once per second even when no traffic arrives.

### The state machine

```
READING_HEADERS → READING_BODY → EXECUTING_CGI → WRITING_RESPONSE → DONE
                                                                       │
                                              keep-alive ←────────────┘
                                              closeClient() ←──────────┘
```

### Grade-0 rules Ayman must follow

| Rule | Where |
|---|---|
| Exactly ONE `epoll_wait()` | `epollLoop()` only |
| ONE `recv()` per event | `readClient()` — no loop |
| ONE `send()` per event | `writeClient()` — no loop |
| Never check `errno` after recv/send | FIX 2 — check return value only |
| Check BOTH `0` AND `-1` | `if (sent == 0 \|\| sent == -1)` |
| `fcntl(O_NONBLOCK)` after every `accept()` | `acceptClient()` line 238 |

### Evaluator questions

**"How does your server handle multiple clients at once?"**
> "One epoll loop watches all file descriptors simultaneously. When data arrives on any client's fd, `epoll_wait` wakes up and we handle exactly that client. No threads, no blocking — one recv() and one send() per client per event."

**"What happens if a client sends data slowly?"**
> "`readClient()` appends each recv() chunk to `recv_buffer`. The parser checks if the request is complete — if not, we return and wait. Next epoll event brings more data. The server never blocks waiting for one client."

**"What prevents zombie processes from CGI?"**
> "`waitpid()` is called in two places: `handleCgiRead()` when the pipe closes (normal finish), and `checkCgiTimeouts()` after SIGKILL (timeout). `closeClient()` also calls it if the client disconnects mid-CGI."

**"Why is `fcntl(O_NONBLOCK)` mandatory?"**
> "If a client fd is blocking and we call recv() on it with no data ready, the entire server freezes — all other clients are stuck waiting. Non-blocking means recv() returns immediately with -1 if no data, and we move on."

---

## HTTP Versions

### Which version does webserv use?
**HTTP/1.1** — only version accepted. Anything else → **505**.

### What if the evaluator sends HTTP/1.0?
- **Where in code:** `parseRequestLine()` in `HttpParser.cpp`
- **Check:** `if (version != "HTTP/1.1")`
- **Response:** `setError(req, 505, STATUS_505 ": " + version)` → 505 HTTP Version Not Supported
- **Why:** RFC 7230 §2.6 — *"A server MUST respond with a 505 status code if the HTTP-version in a request is not supported."*
- **Also:** 42 Subject requires HTTP/1.1 only.

### Quick version cheat-sheet

| Version | Key trait | Our response |
|---|---|---|
| HTTP/0.9 | No headers, GET only | 505 |
| HTTP/1.0 | One request per TCP connection, no keep-alive | 505 |
| HTTP/1.1 | Persistent connections, Host mandatory, chunked | **Accepted** |
| HTTP/2 | Binary, multiplexed — too complex | 505 |
| HTTP/3 | UDP/QUIC | 505 |

### Why not HTTP/2?
Binary protocol, multiplexing, header compression — far more complex to implement. 42 subject only requires 1.1.

### Three things that make HTTP/1.1 different (must know)
1. **Persistent connections** — TCP stays open; Ayman's epoll loop resets to `READING_HEADERS` after each response instead of closing the fd.
2. **`Host` header is mandatory** — `parseHeaders()` returns 400 if missing. RFC 7230 §5.4.
3. **Chunked transfer encoding** — body can arrive without a known total size; `unchunkBody()` decodes it chunk by chunk. RFC 7230 §4.1.

---

## CGI — Common Gateway Interface

### What is it?
A way to serve dynamic content. Instead of returning a static file, the server executes a script and sends its output as the response.

### The full flow
```
Browser → GET /cgi-bin/hello.php
→ HttpParser parses request                (Mehdi)
→ Router sees .php extension → CGI route  (Youssef)
→ Executor::runCgi() → fork()
    ├─ Child:  exec() the script (/usr/bin/php-cgi)
    └─ Parent: stores cgi_pid, watches stdout via epoll (Ayman)
→ CGI output → ResponseBuilder wraps it → send to browser
```

### Mehdi's part — what the parser must provide for CGI

| Field | Where set | CGI env var |
|---|---|---|
| `req.uri` | `parseRequestLine()` | `PATH_INFO` / `SCRIPT_NAME` |
| `req.query_string` | split at `?` in `parseRequestLine()` | `QUERY_STRING` |
| `req.headers["content-type"]` | `parseHeaders()` | `CONTENT_TYPE` |
| `req.headers["content-length"]` | `parseHeaders()` | `CONTENT_LENGTH` |
| `req.body` | `parseBody()` / `unchunkBody()` | piped to CGI stdin |

### Chunked + CGI — subject quote
> *"For chunked requests, your server needs to un-chunk them, the CGI will expect EOF as the end of the body."*

`unchunkBody()` fully decodes the body before fork. CGI reads raw data from stdin, not chunked format.

### Evaluator questions

**"How does CGI get the query string?"**
Parser splits URI at `?` in `parseRequestLine()` → stored in `req.query_string` → Youssef passes it as `QUERY_STRING` env var. RFC 3875 §4.1.7.

**"What if CGI takes too long?"**
Youssef's `checkCgiTimeouts()` enforces `CGI_TIMEOUT_SEC` (5 seconds) → `kill(pid, SIGKILL)` → 504 Gateway Timeout.

**"What prevents zombie processes?"**
`waitpid()` called in `closeClient()` — reaps the child when the connection closes.

**"Why fork and not threads?"**
42 subject requires it. Also: fork isolates the CGI process — a crash in the script can't corrupt the server.

---

## prefix + root + index — The Three Layers (plain explanation)

### Three separate jobs

**prefix** — which requests does this location handle?
**root** — where on disk do the files live?
**index** — what to serve when the URI points to a directory?

### Layer 1 — prefix: matching rule only

```
GET /browse/photo.jpg

Is URI start == "/browse/" ?  YES → this location wins
Is URI start == "/upload/" ?  NO
Is URI start == "/" ?         YES → but /browse/ is longer → /browse/ wins
```

The prefix only decides which location block runs. It does not affect the disk path.

### Layer 2 — root: disk path formula

The router strips the prefix from the URI, then appends the rest to root:

```
resolved_path = root + (uri minus prefix)
```

Concrete examples from eval_default.conf:

```
GET /browse/photo.jpg
  prefix = /browse/
  root   = ./www/browse_files
  rest   = "photo.jpg"
  path   = ./www/browse_files/photo.jpg

GET /upload/hello.txt
  prefix = /upload/
  root   = ./www/upload
  rest   = "hello.txt"
  path   = ./www/upload/hello.txt

GET /index.html
  prefix = /
  root   = ./www/site1   (inherited from server block)
  rest   = "index.html"
  path   = ./www/site1/index.html
```

Code in `Router::resolvePath()`:
```cpp
string relative = uri.substr(prefix.size());  // strip prefix
return root + "/" + relative;                 // append to root
```

### Layer 3 — index: directory fallback

When `rest` is empty (URI is a directory), serve the index file:

```
GET /
  root  = ./www/site1
  rest  = ""  ← directory
  index = index.html
  path  = ./www/site1/index.html

GET /browse/
  root  = ./www/browse_files
  rest  = ""  ← directory
  no index set → autoindex on → show directory listing
```

### Server-level vs location-level root/index

Server-level is a default — applied to any location that doesn't define its own:

```nginx
server {
    root  ./www/site1;    # default for all locations
    index index.html;     # default for all locations

    location / {
        index index.html; # explicitly set (same value)
        # no root → inherits ./www/site1
    }

    location /browse/ {
        root ./www/browse_files; # overrides server default
        # no index → inherits index.html
    }

    location /upload/ {
        root ./www/upload; # overrides server default
        # no index → inherits index.html
    }
}
```

### Full flow in one diagram

```
Request: GET /upload/photo.jpg

STEP 1 — prefix matching
  /upload/ matches → use this location block

STEP 2 — root
  root = ./www/upload
  strip prefix → rest = "photo.jpg"
  disk path = ./www/upload/photo.jpg

STEP 3 — is it a directory?
  no  → serve the file directly
  yes → append index value → serve that file
        no index + autoindex on → show directory listing
        no index + autoindex off → 403 Forbidden
```

### Evaluator questions

**"How does your server find the file for `GET /upload/photo.jpg`?"**
> "Router matches `/upload/` prefix. `resolvePath()` strips `/upload/` from the URI, leaving `photo.jpg`, and prepends the location's root `./www/upload` → `./www/upload/photo.jpg`. Executor opens and serves that file."

**"What happens if a location has no root?"**
> "It inherits the server-level root. If the server also has no root, `fatalError()` fires at parse time — the server never starts."

**"What is the index directive for?"**
> "When the URI resolves to a directory, the server appends the index filename to serve a default file. `GET /` → `./www/site1/` is a directory → serve `./www/site1/index.html`."

---

## `root` and `index` — Server vs Location level

### What `root` does
Maps a URI to a filesystem path — the server appends the URI to root to get the file path.
```
root ./www/site1;
GET /index.html  →  ./www/site1/index.html
```

### What `index` does
The file to serve when the URI points to a directory.
```
index index.html;
GET /  →  ./www/site1/index.html
```

### Inheritance — server → location
```nginx
server {
    root ./www/site1;     # default for all locations
    index index.html;     # default for all locations

    location /upload/ {
        root ./www/upload; # overrides server root for this location only
                           # index still inherited: index.html
    }

    location /browse/ {
        # no root → inherits ./www/site1
        # no index → inherits index.html
    }
}
```

### Where in code
End of `parseServer()` in `ConfigParser.cpp`:
```cpp
if (server.locations[i].root.empty() && !default_root.empty())
    server.locations[i].root = default_root;
if (server.locations[i].index.empty() && !default_index.empty())
    server.locations[i].index = default_index;
```

### The fatal case
Location has no `root` AND server has no `root` → `fatalError()` — server refuses to start.

### Evaluator questions

**"What if a location has no root?"**
Inherits from server block. If server also has none → `fatalError()` at startup.

**"What if root is an empty string?"**
Never happens — `fatalError()` catches it at parse time before the server starts.

**"What's the difference between server-level and location-level root?"**
Server-level `root` is a default — applied to every location that doesn't define its own. Location-level `root` overrides it for that specific prefix only.

---

## `client_max_body_size` — Body size limit

### What it protects against
- **Memory exhaustion** — unbounded body buffered in RAM → crash
- **Disk exhaustion** — unlimited uploads fill disk → server can't write

Subject quote: *"Set the maximum allowed size for client request bodies."*

### Two enforcement points in `HttpParser.cpp`

| Line | Where | Why |
|---|---|---|
| 177 | `parseBody()` — Content-Length path | Size known upfront → reject before reading |
| 221 | `unchunkBody()` — chunked path | No Content-Length → check running total after each chunk: `total_size + chunk_size > max_body_size` |

Two checks because chunked encoding bypasses Content-Length entirely — without line 221, a chunked upload ignores the limit.

### How `parseBodySize()` calculates bytes

```
"10m"     → last char 'm' → num=10  × 1024×1024 = 10,485,760 bytes
"500k"    → last char 'k' → num=500 × 1024      =    512,000 bytes
"1048576" → last char '6' → no unit → num × 1   =  1,048,576 bytes
```

Steps: peek last char → strip unit → multiply number by multiplier → store as `size_t` bytes in `server.max_body_size`.

### Evaluator question

**"What if I set `client_max_body_size 0`?"**
`0 × multiplier = 0` — every POST body is rejected, even empty ones. nginx treats `0` as unlimited. We don't — it's a known difference.

---

## Location prefix — how matching works

### What the prefix is
The path after `location` — compared against the incoming URI to decide which block handles the request.
```nginx
location /upload/ { ... }
#         ^^^^^^^^ prefix
```

### Matching rule — longest prefix wins
```
GET /cgi-bin/py/hello.py

Sorted prefixes (longest first):
  /cgi-bin/py/   ← matches first → wins
  /cgi-bin/
  /upload/
  /browse/
  /errors/
  /old/
  /              ← also matches but never reached
```

`LocationSorter` sorts all locations longest-prefix first after parsing.
`Router::matchLocation()` does a linear scan — first match wins.

### Parser rule
```cpp
if (prefix.empty() || prefix[0] != '/')
    fatalError("location: prefix must start with '/', got: ...");
```
Prefix must start with `/`. Duplicate prefix in same server → `fatalError()`.

---

## How prefix + root + index fit together

Three layers that stack when a request arrives:

```
server {
    root ./www/site1;      # LAYER 1 — where files live (default)
    index index.html;      # LAYER 2 — what to serve for directories (default)

    location /upload/ {    # LAYER 3 — which URIs match this block
        root ./www/upload; # overrides LAYER 1 for this prefix only
    }
}
```

### The 3 questions the server asks in order

```
GET /upload/photo.jpg

1. Which location matches?
   → prefix matching → /upload/ wins

2. Where on disk is the file?
   → root (location or inherited) + URI
   → ./www/upload + /upload/photo.jpg
   → ./www/upload/upload/photo.jpg

3. Is the URI a directory?
   → no  → serve the file directly
   → yes → serve root/index file
```

### Evaluator question

**"How does your server know which file to serve for `GET /`?"**
> "The URI `/` matches location `/`. That location inherits `root ./www/site1` from the server block. `/` is a directory, so we append the `index` value → `./www/site1/index.html` and serve it."

**"What happens if two locations match the same URI?"**
> "Longest prefix wins. `/cgi-bin/py/` beats `/cgi-bin/` for `/cgi-bin/py/hello.py`. `LocationSorter` guarantees the order — no ambiguity."

---

## epoll and the Event Loop

### What problem epoll solves
Without epoll: one thread per client → 100 clients = 100 threads all blocking on `recv()`. Doesn't scale, and the subject forbids threads.

epoll lets **one thread watch thousands of file descriptors** and only wake up when one is actually ready.

### The loop in 4 steps
```
1. epoll_wait()        → block until something happens on any fd
2. For each event:
   - new connection?  → accept() + add new fd to epoll
   - data to read?    → recv() → feed to HttpParser
   - ready to write?  → send() the response
   - CGI ready?       → read CGI stdout
3. Go back to step 1
```

### Grade-0 rules — evaluator will check these

| Rule | Why |
|---|---|
| Exactly **one** `epoll_wait()` in the codebase | Two loops = undefined behavior under load |
| ONE `recv()` per client per event | Never loop on recv — return and wait for next event |
| ONE `send()` per client per event | Same reason |
| **Never** check `errno` after `recv`/`send` | Subject forbids it explicitly |
| Always check return for `0` AND `-1` | `0` = client disconnected, `-1` = error |
| `fcntl(O_NONBLOCK)` after every `accept()` | Blocking fd in epoll loop = server freeze |

### Your parser's role in the loop
`HttpParser::parse()` is called on every `recv()` event. It never blocks — it either:
- Returns silently → incomplete data, wait for more
- Sets `req.is_complete = true` → Ayman routes the request
- Sets `req.error_code` + `req.is_complete` → Ayman sends error response

`is_complete` is the handoff signal between your parser and Ayman's loop.

### Evaluator questions

**"Why epoll and not select or poll?"**
> "epoll is O(1) per event and scales to thousands of fds. `select` has a hardcoded 1024 fd limit and is O(n). `poll` has no fd limit but is still O(n). epoll is Linux-native and the correct tool for this."

**"What happens if you block inside the epoll loop?"**
> "All other clients freeze. One slow operation blocks everyone — that's why every read/write is non-blocking and we return immediately if data isn't ready."

**"How many `epoll_wait()` calls are in your code?"**
> "Exactly one — in `Server::epollLoop()`. The subject requires it and we can verify: `grep -rn epoll_wait src/ | wc -l` returns 1."

---

## `Host` header — Missing and Duplicate

### RFC 7230 §5.4 — exact requirement

> *"A server MUST respond with a 400 (Bad Request) status code to any HTTP/1.1 request message that lacks a Host header field and to any request message that contains more than one Host header field."*

Two cases, both → 400.

### Case 1 — Missing Host (checked after all headers parsed)

```cpp
if (req.headers.count("host") == 0) {
    setError(req, 400, "400 Bad Request: Missing mandatory 'Host' header");
    return;
}
```

### Case 2 — Duplicate Host (checked inline during parsing)

```cpp
if (key == "host" && req.headers.count("host") > 0) {
    setError(req, 400, "400 Bad Request: Duplicate Host header");
    return;
}
req.headers[key] = trim(line.substr(colon + 1));
```

Without this check, `map::operator[]` silently overwrites the first value with the second — no error, attacker's value wins.

### Why duplicate Host is dangerous

```
GET / HTTP/1.1
Host: localhost
Host: evil.com
```

A proxy might use the first (`localhost`) to route the request. Your server without the check would use the last (`evil.com`) for virtual host selection. Disagreement between proxy and backend — same class of attack as HTTP Request Smuggling but for the Host header.

### Evaluator questions

**"What happens if a request has no Host header?"**
> "400 Bad Request — checked at the end of `parseHeaders()`. RFC 7230 §5.4 mandates it."

**"What if there are two Host headers?"**
> "400 Bad Request — detected inline during header parsing. The moment a second `host` key is seen and one already exists in the map, `setError(400)` fires immediately. Without this, the map would silently overwrite the first value."

---

## Virtual Hosting

### What it is
One server, multiple websites, same port — the server picks the right site based on the `Host:` header.

```
curl -H "Host: localhost"   http://localhost:8080/  → site1 (root ./www/site1)
curl -H "Host: site2.local" http://localhost:8080/  → site2 (root ./www/site2)
```

### How it works in your code
```
1. Request arrives on port 8080
2. Ayman maps the accepted fd → server index (which listening socket)
3. Router::matchServerConfig() compares req.headers["host"]
   against each ServerConfig.server_name
4. Match found → use that ServerConfig for routing
5. No match → fall back to first server block on that port (nginx default)
```

### Your eval config — two virtual hosts
```nginx
server {
    listen 8080;
    server_name localhost;    # Host: localhost → this block
    root ./www/site1;
}

server {
    listen 8081;
    server_name site2.local;  # Host: site2.local → this block
    root ./www/site2;
}
```

### What your parser validates
- Same port + same `server_name` → `fatalError()` in `validateConfigs()` — duplicate virtual hosts rejected at startup
- `Host:` header stored lowercase in `req.headers["host"]` — normalized by `parseHeaders()`
- Missing `Host:` header → 400 immediately

### RFC 7230 §5.4 — exact quotes

> *"A client MUST send a Host header field in all HTTP/1.1 request messages."*

> *"A server MUST respond with a 400 (Bad Request) status code if an HTTP/1.1 request message is received without a Host header field or with more than one Host header field."*

### Evaluator questions

**"How does your server handle two sites on the same port?"**
> "Each server block has a `server_name`. The `Host:` header in every HTTP/1.1 request is compared against all `server_name` values by `Router::matchServerConfig()`. The matching `ServerConfig` handles the request."

**"What if no `server_name` matches the `Host:` header?"**
> "We fall back to the first server block that matches the port — same as nginx default behavior."

**"What if a request has no `Host:` header?"**
> "Our parser returns 400 Bad Request immediately. RFC 7230 §5.4 is explicit: *'A server MUST respond with a 400 status code if an HTTP/1.1 request is received without a Host header field.'*"

---

## Redirects — 301 vs 302 and what 101 is

### The concept

Both 301 and 302 tell the browser "go somewhere else." The difference is permanence:

```
301 Moved Permanently
  → "This URL is gone forever. Update your bookmarks.
     Next time, go directly to the new URL — don't even ask me."
  → Browser caches the redirect. Never asks again.

302 Found (Moved Temporarily)
  → "This URL works but right now go here instead.
     Come back and ask me again next time."
  → Browser does NOT cache. Asks every time.
```

### Real world examples

```
301 — http://example.com → https://example.com
      (permanent upgrade to HTTPS — never go back)

302 — /login → /dashboard
      (after login, redirect to dashboard — /login still works tomorrow)
```

### In your config

```nginx
location /old/ {
    return 301  /;   # /old/ is gone forever → go to /
}
```

Browser hits `/old/` → server sends:
```http
HTTP/1.1 301 Moved Permanently
Location: /
```
Browser immediately requests `/` and never asks about `/old/` again.

### In your code — the flow

```
Router sees loc->redirect_code != 0
→ returns RouterDirective with redirect_code + redirect_url
→ Server calls ResponseBuilder::buildRedirect(code, url)
→ sends Location: header with the new URL
```

### All redirect codes at a glance

| Code | Name | Cached? | Method preserved? |
|---|---|---|---|
| 301 | Moved Permanently | Yes | No — browser may change POST→GET |
| 302 | Found (temporary) | No | No — browser may change POST→GET |
| 303 | See Other | No | Always GET |
| 307 | Temporary Redirect | No | Yes — POST stays POST |
| 308 | Permanent Redirect | Yes | Yes — POST stays POST |

You only implement 301 and 302 — the subject explicitly requires only those two.

### What is 101?

101 Switching Protocols — browser asks to switch from HTTP to a different protocol:

```
Browser → server:
  GET /chat HTTP/1.1
  Upgrade: websocket
  Connection: Upgrade

Server → browser:
  HTTP/1.1 101 Switching Protocols
  Upgrade: websocket

After this: HTTP is gone. Both sides speak WebSocket.
```

You don't implement 101 — correct. 101 is for WebSocket and HTTP/2 upgrades. The subject only requires HTTP/1.1. The evaluator will not test for it.

### Evaluator questions

**"What is the difference between 301 and 302?"**
> "301 is permanent — the browser caches it and never asks the old URL again. 302 is temporary — the browser redirects but asks again on the next visit. We implement both via the `return` directive in location blocks."

**"How does your server send a redirect?"**
> "The config parser stores `redirect_code` and `redirect_url` in the `LocationBlock`. The Router checks `loc->redirect_code != 0` and returns a `RouterDirective` with those values. `ResponseBuilder::buildRedirect()` assembles the response with a `Location:` header."

**"Why don't you support 307 or 308?"**
> "The subject explicitly only mentions `return 301` and `return 302`. Our parser rejects any other redirect code with `fatalError()` — we don't implement what the subject doesn't require."

**"What is 101 Switching Protocols?"**
> "It's the response to a protocol upgrade request — used for WebSocket connections. The client asks to switch from HTTP to WebSocket, the server agrees with 101, and from that point HTTP is no longer spoken. We don't implement it — the subject is HTTP/1.1 only, no WebSocket support required."

---

## `unchunkBody()` — Step-by-step trace

### Chunked format rule

```
<size in hex>\r\n<data>\r\n   ← repeat for each chunk
0\r\n\r\n                     ← end marker
```

### Input — raw chunked string from the network

```
"5\r\nHello\r\n3\r\nBye\r\n0\r\n\r\n"
```

### Iteration 1

```
pos = 0

find "\r\n" from pos=0  →  crlf_pos = 1
hex_str = "5"
chunk_size = hex2size("5") = 5

chunk_size != 0  →  not the end
total_size(0) + chunk_size(5) = 5 ≤ max_body_size  →  ok

data_start = crlf_pos(1) + 2 = 3
read 5 bytes from pos 3  =  "Hello"

req.body.append("Hello")   →  req.body = "Hello"
total_size = 5
pos = 3 + 5 + 2 = 10
```

### Iteration 2

```
pos = 10

find "\r\n" from pos=10  →  crlf_pos = 11
hex_str = "3"
chunk_size = hex2size("3") = 3

chunk_size != 0  →  not the end
total_size(5) + chunk_size(3) = 8 ≤ max_body_size  →  ok

data_start = crlf_pos(11) + 2 = 13
read 3 bytes from pos 13  =  "Bye"

req.body.append("Bye")   →  req.body = "HelloBye"
total_size = 8
pos = 13 + 3 + 2 = 18
```

### Iteration 3

```
pos = 18

find "\r\n" from pos=18  →  crlf_pos = 19
hex_str = "0"
chunk_size = 0  →  END MARKER

req.is_complete = true
return
```

### Final result

```
req.body        = "HelloBye"
req.is_complete = true
```

The wire format `"5\r\nHello\r\n3\r\nBye\r\n0\r\n\r\n"` becomes clean decoded body `"HelloBye"`. The CGI and executor never see chunk sizes or `\r\n` separators — just the raw data.

---

## The partial-delivery guard in `unchunkBody()`

```cpp
if (chunked.length() < data_start + chunk_size + 2)
    break;
```

### What it guards against

TCP can split a chunk across multiple packets. The size header arrives first, then the data comes later:

```
Client sends chunk: "5\r\nHello\r\n"
TCP delivers only:  "5\r\nHel"      ← "lo\r\n" hasn't arrived yet
```

Without the guard:

```
data_start = 3
chunk_size = 5

req.body.append(chunked.substr(3, 5))
→ tries to read 5 bytes from pos 3
→ only "Hel" exists (3 bytes)
→ reads truncated garbage  ❌
```

With the guard:

```
chunked.length() = 7
data_start + chunk_size + 2 = 3 + 5 + 2 = 10

7 < 10  →  TRUE  →  break
```

We break without setting `is_complete`. Ayman's epoll loop waits. Next `epoll_wait()` fires when the rest arrives, `parseBody()` runs again with a fuller buffer, the check passes, we read all 5 bytes cleanly.

### Why `+ 2`

Each chunk's data is followed by `\r\n` — those 2 bytes must also be present in the buffer before we can safely read the chunk and advance `pos` past it.

```
format: <size>\r\n<data>\r\n
                        ^^^^  these must exist too
```

### Evaluator question

**"What happens if a chunk arrives split across two TCP packets?"**
> "`unchunkBody()` checks that the full chunk data plus its trailing `\r\n` is present before reading. If not, it breaks out of the loop without setting `is_complete` — the epoll loop waits for more data and calls `parseBody()` again when the rest arrives."

---

## `req.body.clear()` in `unchunkBody()` — Why it's there

### What it protects against

`unchunkBody()` decodes the raw chunked wire format and rebuilds `req.body` by appending each chunk's payload:

```cpp
req.body.append(chunked.substr(data_start, chunk_size));
```

If `req.body` already had anything in it before this loop, the decoded data gets appended on top of it:

```
req.body = "GARBAGE"     ← leftover from somewhere

unchunkBody() without clear():
  req.body.append("Hello")
  req.body.append("Bye")

Result: req.body = "GARBAGEHelloBye"  ❌
```

### Why `req.body` could have data in it

`parseBody()` is called every time `epoll_wait()` fires — meaning the same request can trigger it multiple times as TCP delivers data in pieces. Today `unchunkBody()` is only called once (when the full `"0\r\n\r\n"` terminator is detected), but any future refactor where it's called earlier would silently corrupt the body without the `clear()`.

### Why Ayman's reset doesn't make it redundant

Ayman resets the whole request with `client.request = HttpRequest()` — but that happens **between** requests after the response is sent. The `clear()` in `unchunkBody()` runs **during** the current request's parse cycle. They fire at completely different times.

### Evaluator question

**"Why do you call `req.body.clear()` at the start of `unchunkBody()`?"**
> "`unchunkBody()` builds the body by appending each chunk's payload to `req.body`. If anything was already in `req.body` before the call, it would be prepended to the decoded output — corrupting it silently. The `clear()` is a zero-cost safety guard that ensures we always start from a clean slate regardless of what happened before."

---

## HTTP Request Smuggling — Why chunked check is first

### The rule — RFC 7230 §3.3.3

> *"If a message is received with both a Transfer-Encoding and a Content-Length header field, the Transfer-Encoding overrides the Content-Length."*

In `parseBody()`, the `transfer-encoding: chunked` check (line 158) runs before the `content-length` check (line 170). If both headers are present, `content-length` is ignored entirely.

### What is HTTP Request Smuggling?

An attack where a **proxy** and a **back-end server** disagree on where one request ends — so the attacker's body becomes the start of the next request.

```
[Browser] → [Proxy] → [Webserv]
```

Attacker sends one TCP stream with both headers:
```http
POST / HTTP/1.1
Content-Length: 13
Transfer-Encoding: chunked

0\r\n\r\nSMUGGLED
```

| Who reads it | Uses | Sees |
|---|---|---|
| Proxy | `Content-Length: 13` | Body = `0\r\n\r\nSMUGGLED` → 1 request |
| Webserv | `Transfer-Encoding: chunked` | `0\r\n\r\n` = end of body; `SMUGGLED` = **start of next request** |

`SMUGGLED` gets silently prepended to the next real user's request — attacker hijacks it.

### How our parser is protected

Chunked check runs first → RFC §3.3.3 satisfied → if both headers present, only chunked is used → no ambiguity, no smuggling window.

### Evaluator questions

**"Why does your parser check `Transfer-Encoding` before `Content-Length`?"**
> "RFC 7230 §3.3.3 says Transfer-Encoding overrides Content-Length when both are present. Checking chunked first ensures we follow that rule. It also eliminates the ambiguity that HTTP Request Smuggling exploits."

**"What is HTTP Request Smuggling?"**
> "An attack where a proxy uses Content-Length and the back-end uses Transfer-Encoding, so they disagree on request boundaries. The attacker crafts a body that the back-end reads as the start of the next request — hijacking another user's session. Our parser avoids this by always prioritising Transfer-Encoding per RFC 7230."

---

## nginx Full Config Structure — Where our config fits

### nginx complete hierarchy

```
# /etc/nginx/nginx.conf

# ── MAIN CONTEXT (global) ─────────────────────────────
user  www-data;
worker_processes  auto;
pid   /run/nginx.pid;

# ── EVENTS BLOCK ──────────────────────────────────────
events {
    worker_connections  1024;
}

# ── HTTP BLOCK ────────────────────────────────────────
http {
    include       mime.types;
    default_type  application/octet-stream;
    keepalive_timeout  65;

    # ── SERVER BLOCK ──────────────────────────────────
    server {
        listen       80;
        server_name  example.com;
        root         /var/www/html;

        # ── LOCATION BLOCK ────────────────────────────
        location / {
            index index.html;
        }
    }
}

# ── STREAM BLOCK (raw TCP/UDP — not HTTP) ─────────────
stream { ... }
```

### Where our config sits in this hierarchy

Our config file is **server block level and below only** — the outer layers are skipped:

```
nginx full:    main → events → http → server → location
our webserv:                          server → location
```

### Why we don't have the outer blocks

| nginx block | What it does | Our equivalent |
|---|---|---|
| `main` | OS-level: worker processes, user, PID file | Single process, hardcoded — no daemonizing |
| `events` | epoll tuning: `worker_connections`, edge vs level | Hardcoded in `Server.cpp` — `SOMAXCONN`, `EPOLLIN` |
| `http` | Shared HTTP settings: MIME types, keepalive, logging | Hardcoded constants — `SERVER_BANNER`, `CGI_TIMEOUT_SEC` |
| `server` | Virtual host definition | Our top-level block ✅ |
| `location` | Per-path routing rules | Our location blocks ✅ |

### Evaluator question

**"Your config has no `http` block — nginx requires one. Why?"**
> "Our config starts at the server block level. The subject doesn't require `main`, `events`, or `http` contexts — those nginx blocks tune multi-process behavior, OS socket options, and shared HTTP middleware. Our server is single-process, epoll is configured in code, and HTTP settings are constants. The subject says 'take inspiration from nginx' — we took the server and location blocks, which are the parts that configure routing behavior."

---

## Duplicate Config Directives — Why we reject them

### What nginx does

nginx's behavior with duplicate simple directives (like two `root` in the same block) is **"last one wins" silently**. No error, no warning — the second value overwrites the first. From nginx docs:

> *"If a directive is specified at the same level multiple times, the second occurrence overrides the first."*

### Why our parser is deliberately stricter

We reject duplicates with `fatalError()` at parse time. Three reasons:

1. **Fail-fast over silent corruption** — two `listen` lines in the same server block is almost certainly a typo. Crashing loudly at startup is safer than silently ignoring one.
2. **Deterministic behavior** — the subject says the server must be configured via the config file. Ambiguous configs produce undefined behavior. We resolve ambiguity by refusing it.
3. **The subject does not require nginx compatibility** — it says "take inspiration from nginx", not "replicate nginx exactly". We chose the stricter, safer subset.

### Evaluator questions

**"Why does your parser error on duplicate `root`? nginx doesn't."**
> "nginx silently keeps the last value — that's a known source of misconfiguration bugs. We chose to fail at parse time instead. Same principle as a compiler rejecting a redeclared variable. The subject says take inspiration from nginx, not copy it exactly."

**"What if I put two `listen` lines in the same server block?"**
> "`fatalError()` is called immediately with the message `duplicate 'listen' in server block`. The server prints the error and exits before any socket is opened."

---

## `ServerSeenFlags` / `LocationSeenFlags` — The `seen` struct

### What it is

Two small structs declared inside `ConfigParser` — one for server blocks, one for location blocks. Each field is a `bool`, one per directive, initialized to `false`.

```cpp
struct ServerSeenFlags {
    bool listen, server_name, max_body_size, root, index;
    ServerSeenFlags() : listen(false), server_name(false),
        max_body_size(false), root(false), index(false) {}
};
```

### How it works

Instantiated on the stack at the start of each `parseServer()` / `parseLocation()` call:

```cpp
ServerSeenFlags seen;   // resets for every new server block
// ...
if (key == "listen") {
    if (seen.listen) fatalError("duplicate 'listen' in server block");
    seen.listen = true;
    // parse the value
}
```

Check before set — if the flag is already `true`, the directive was seen before → `fatalError()`. If `false`, set it and continue.

### Why this pattern and not alternatives

| Alternative | Problem |
|---|---|
| Check if field already has a value | Fails for `autoindex` — both `on` and `off` are valid values, you can't tell if it was explicitly set or just defaulted |
| `set<string>` of seen keys | Heap allocation per parse call; slower; requires `.count()` lookup |
| Bitmask `int` | Requires bit shifts, hard to read, error-prone |
| `seen` struct of bools | Stack allocation, zero overhead, self-documenting field names |

The struct is the cleanest option in C++98 — readable, fast, and resets automatically every time a new block starts parsing (stack variable).

### Evaluator questions

**"What is `ServerSeenFlags`?"**
> "A small struct of bools — one flag per directive. Allocated on the stack at the start of each server block parse. Before accepting a directive, the parser checks its flag. If already true, the directive appeared twice → `fatalError()`. If false, set it and parse the value. It resets automatically for every new server block because it's a local variable."

**"Why not just check if the field has a non-zero value?"**
> "That fails for `autoindex` — both `on` and `off` are valid non-default values. A bool field that defaults to `false` and `autoindex off` looks identical. The `seen` flag separates 'user explicitly set this' from 'still at default'."

**"Why not use a `set<string>`?"**
> "The struct is simpler and zero-overhead — named fields instead of string lookups, stack-allocated instead of heap. And it's already there from the first parse pass, so no extra data structure is needed."

---

## `listen` directive — What we handle vs nginx

### What nginx supports

```
listen 127.0.0.1:8000;   # IP:port
listen 127.0.0.1;         # IP only (default port 80)
listen 8000;              # port only (all interfaces)
listen *:8000;            # wildcard + port
listen localhost:8000;    # hostname:port
listen unix:/tmp/s.sock;  # UNIX domain socket
```

### What our parser handles

| Format | Result |
|---|---|
| `listen 8000;` | `host = "0.0.0.0"`, `port = 8000` ✅ |
| `listen 127.0.0.1:8000;` | `host = "127.0.0.1"`, `port = 8000` ✅ |
| `listen localhost:8000;` | `getaddrinfo("localhost")` resolves it — works as side effect ✅ |
| `listen 127.0.0.1;` | No colon, `isalldigits` fails → `fatalError("port must be a number")` ❌ |
| `listen *:8000;` | `getaddrinfo("*")` fails at runtime ❌ |
| UNIX socket path | Not supported ❌ |

### Why we don't support the rest

The 42 subject specifies `listen <port>` — port only. It never mentions IP-only syntax, wildcard `*`, hostname forms, or UNIX domain sockets. The eval config only ever uses `listen 8080;` and `listen 8081;`.

UNIX sockets and wildcard forms are nginx production features for reverse proxies and system services. The subject is about HTTP/1.1 over TCP — those forms are out of scope.

### Why `getaddrinfo()` instead of `inet_addr()`

`setupSockets()` uses `getaddrinfo()` to resolve `server.host` before `bind()`. This means hostname forms like `localhost:8080` resolve transparently as a side effect — we didn't implement DNS resolution, `getaddrinfo()` does it for free.

### Evaluator questions

**"Why doesn't your server support `listen 127.0.0.1;` (IP only)?"**
> "The subject specifies `listen <port>`. IP-only syntax without a port is a nginx extension we didn't implement — it's out of scope for the project."

**"What happens if I put `listen *:8000;` in the config?"**
> "`getaddrinfo(\"*\")` will fail at runtime and the server throws a `std::runtime_error` caught in `main()` — clean exit with an error message. The subject never requires wildcard syntax."

**"nginx supports UNIX sockets in `listen` — why don't you?"**
> "UNIX domain sockets are for inter-process communication on the same machine — reverse proxy setups where nginx forwards to a local backend. The subject is HTTP/1.1 over TCP. UNIX sockets are out of scope."

---

## `client_max_body_size` — Why no `g` suffix

### What nginx supports

nginx accepts `k`/`K`, `m`/`M`, and `g`/`G` suffixes. We support `k`/`K` and `m`/`M` only.

### What happens with `1g`

`isalldigits` fails on `g` → `fatalError("client_max_body_size: invalid unit in '1g' — use M, K, or plain bytes")` → server exits cleanly.

### Why `g` is a deliberate omission

1. **The subject never mentions it.** No unit is specified in the subject. `m` and `k` cover every realistic eval scenario.
2. **The eval config only uses `10m` and `1m`.** No eval test will ever write `1g`.
3. **A gigabyte body limit defeats the purpose of the directive.** `client_max_body_size` protects against memory exhaustion. Our implementation buffers the entire body in a `string` in RAM. Allowing a 1GB limit means the server would exhaust memory before the limit is ever enforced.
4. **Plain bytes still work as a fallback.** `1073741824` is valid — the no-unit path handles any byte count. The workaround exists.

### Evaluator questions

**"Why doesn't your parser support `client_max_body_size 1g`?"**
> "The subject and eval config only use `m` and `k`. We support those plus plain bytes — which covers every realistic case. A gigabyte body limit would defeat the purpose of the directive: our server buffers the full body in RAM, so a 1GB limit would exhaust memory before the limit kicks in. If a specific byte count is needed, plain bytes work: `1073741824` is valid."

**"But nginx supports `g` — why don't you?"**
> "nginx is a production reverse proxy that uses disk-backed temporary files for large bodies — it doesn't hold them in RAM. Our implementation buffers the body in a `string`. Supporting `g` while silently crashing on large values would be worse than rejecting it with a clear error message."

---

## Why only `root` is checked for empty in `parseServer()`

```cpp
for (size_t i = 0; i < server.locations.size(); ++i)
    if (server.locations[i].root.empty())
        fatalError("location '" + server.locations[i].prefix + "' has no root directive");
```

`root` is the only directive that is absolutely required for a location to function — without it, the server has no idea where on disk to look for files.

Every other directive has a safe default or is optional:

| Directive | If missing |
|---|---|
| `root` | No default possible — server cannot resolve any path → fatal |
| `index` | Optional — autoindex can take over, or serve file directly |
| `methods` | Optional — could default to GET only |
| `autoindex` | Optional — defaults to off |
| `cgi_ext` | Optional — means no CGI for this location |
| `upload_store` | Optional — means no upload for this location |

`root` is the only one with no fallback. If it's empty and the server-level default is also empty, the path resolution formula breaks completely:

```
resolved_path = root + (uri minus prefix)
             = "" + "/index.html"
             = "/index.html"   ← absolute path — could serve ANY file on the system
```

An empty root either crashes or becomes a security hole — serving files from the filesystem root `/`. That's why it's the only directive worth a `fatalError()` check.

### Evaluator question

**"Why do you only check `root` for empty and not other directives?"**
> "`root` is the only directive with no safe default — every other directive is optional or has a fallback. Without `root`, `resolvePath()` produces an absolute path starting from `/`, which could expose the entire filesystem. We catch this at parse time before any socket opens."

---

## Header Size Limit — RFC 7230 §3.2.5

### The rule

> *"A server that receives a request header field, or set of fields, larger than it wishes to process MUST respond with an appropriate 4xx status code. Ignoring such header fields would increase the server's vulnerability to request smuggling attacks."*

The correct status code is **431 Request Header Fields Too Large** (RFC 6585 §5), or plain **400**.

### What your code does

Nothing — this is a real gap. `parseHeaders()` loops through every header with no size check:

```cpp
while (pos < raw.length()) {
    // no check: how long is this line?
    // no check: how many headers total?
    // no check: how large is the total header section?
    req.headers[key] = trim(line.substr(colon + 1));
}
```

A request with a 100MB header value would be read entirely into `req.headers` — no rejection.

### Why it is acceptable for 42

The eval sheet does not test for oversized headers. The subject requires `client_max_body_size` for the body — no equivalent directive for headers. The indirect protection is that `recv()` reads `BUFFER_SIZE` bytes per call, so the OS and TCP buffer limits slow down a large header attack in practice.

### Evaluator question

**"What happens if a client sends a very large header?"**
> "We don't implement a header size limit — the subject doesn't require 431 and the eval sheet doesn't test it. We enforce `client_max_body_size` on the body per RFC 7231 §6.5.11. A production fix would be one check at the top of the header parsing loop: `if (line.length() > 8192) → 400`."

---

## RFC 7230 §2.6 — Protocol Versioning, phrase by phrase

> *"HTTP uses a `<major>.<minor>` numbering scheme to indicate versions of the protocol."*

**Simple:** The version is two numbers separated by a dot. `HTTP/1.1` = major 1, minor 1. Major changes break compatibility. Minor changes add features but stay compatible.

---

> *"`HTTP-version = HTTP-name "/" DIGIT "." DIGIT` — `HTTP-name = "HTTP"` case-sensitive"*

**Simple:** The version string must be exactly `HTTP/1.1` — uppercase, no spaces. `http/1.1` or `Http/1.1` are invalid. Your parser checks `version != "HTTP/1.1"` — this is why.

---

> *"The version of an HTTP message is indicated by an HTTP-version field in the first line of the message."*

**Simple:** The version lives in the request line only — `GET / HTTP/1.1`. Nowhere else. No header carries the version.

---

> *"A server MUST NOT send a version to which it is not conformant."*

**Simple:** Your server only speaks HTTP/1.1, so it must only send `HTTP/1.1` in responses. Never send `HTTP/2.0` in a response if you don't implement HTTP/2.

---

> *"A server can send a 505 (HTTP Version Not Supported) response if it wishes to refuse service for the client's major protocol version."*

**Simple:** If the client sends `HTTP/2.0` or `HTTP/1.0`, you are allowed to reject it with 505. Your parser does exactly this — anything not `HTTP/1.1` gets a 505 immediately.

---

> *"A client SHOULD send a request version equal to the highest version to which the client is conformant."*

**Simple:** Browsers send `HTTP/1.1` because that is what they support. Your server expects exactly that.

---

### What this means in your code

```cpp
// RFC 7230 §2.6 — server MUST respond 505 for unsupported HTTP-version
if (version != "HTTP/1.1") {
    setError(req, 505, STATUS_505 ": " + version);
```

You accept exactly one version string. Everything else — `HTTP/1.0`, `HTTP/2.0`, `http/1.1`, `HTTP/1.2` — gets 505. RFC §2.6 gives you the right to do this.

---

## Parse HTTP as bytes, not Unicode — RFC 7230 §3

### The rule

> *"A recipient MUST parse an HTTP message as a sequence of octets in an encoding that is a superset of US-ASCII. Parsing an HTTP message as a stream of Unicode characters creates security vulnerabilities."*

**Your parser reads raw bytes. Never treat HTTP as text.**

### Why it matters

`\n` in ASCII is byte `0x0A`. In some Unicode encodings, a multi-byte character can accidentally contain `0x0A` as part of its bytes — not as an actual newline, just as a coincidence inside a longer character.

If you parse as Unicode, the string library might see `0x0A` inside a multi-byte character and treat it as a newline separator — splitting the message at the wrong place. An attacker crafts a request that looks harmless to the parser but gets split differently by the server.

### Your code is already compliant

```cpp
char buf[BUFFER_SIZE];
ssize_t n = recv(fd, buf, BUFFER_SIZE, 0);  // raw bytes from socket
client.recv_buffer.append(buf, n);          // stored as raw bytes

raw_buffer.find("\r\n\r\n")  // looks for exact bytes 0x0D 0x0A 0x0D 0x0A
```

`std::string` in C++ stores raw bytes — not Unicode. `find("\r\n")` looks for the exact bytes `0x0D 0x0A`. No Unicode interpretation, no multibyte surprises.

### Evaluator question

**"How does your parser handle non-ASCII characters in requests?"**
> "We never decode the HTTP stream as Unicode. `recv()` gives raw bytes into a `char` buffer, stored in `std::string` as-is. We search for specific byte sequences like `\r\n`. A non-ASCII byte in a header value lands in `req.headers` as-is without interpretation — RFC 7230 §3 requires exactly this."

---

## 301 vs 302 — Why only these two and what they mean

### What the subject actually says

> *"HTTP redirection."*

No specific codes. The eval sheet says: *"Try a redirected URL."* Also no specific codes. Supporting 301 and 302 was a design decision, not a subject requirement.

### What 301 and 302 mean

**301 — Moved Permanently**

The old URL is dead. Gone. Never coming back.
```
You type:  http://mysite.com/old-page
Server:    "Go to /new-page, and never come back here again"
Browser:   saves the redirect, next time goes directly to /new-page
           without even asking the server
```
> "I moved, update your address book."

**302 — Found (Moved Temporarily)**

The old URL still works, just not right now.
```
You type:  http://mysite.com/sale
Server:    "Go to /black-friday for now"
Browser:   goes there, but next time will ask the server again
           in case the answer changed
```
> "I'm not home right now, try next door."

### Real world examples

```
301 — http://example.com  →  https://example.com
      permanent upgrade to HTTPS — never go back

302 — /login  →  /dashboard
      after login, redirect to dashboard — /login still works tomorrow
```

### In your config

```nginx
location /old/ {
    return 301  /;   ← /old/ is gone forever, go to /
}
```

### Why not 303, 307, 308

| Code | Extra requirement | Why skipped |
|---|---|---|
| 303 See Other | Always redirect to GET regardless of original method | POST-redirect-GET pattern — subject doesn't require it |
| 307 Temporary Redirect | Must preserve original method (POST stays POST) | Requires tracking original method — subject doesn't ask for it |
| 308 Permanent Redirect | Same as 307 but permanent | Same reason |

301 and 302 cover every redirect scenario the eval tests. The eval sheet just says "try a redirected URL" — both codes pass.

### Evaluator question

**"Why do you only support 301 and 302?"**
> "The subject says 'HTTP redirection' with no specific codes. We support 301 (permanent) and 302 (temporary) — the two fundamental redirect codes covering every eval scenario. We excluded 307 and 308 because they require preserving the original HTTP method across the redirect, which adds complexity the subject never asks for. The eval sheet just says 'try a redirected URL' — our `return 301 /` handles that."

---

## `generateAutoindex()` — Line by line

### Where it fits in the pipeline

```
GET /browse/ HTTP/1.1

Router:
  matchLocation("/browse/") → found
  stat() → it's a directory
  no index file → autoindex on → SERVE_AUTOINDEX

dispatch():
  case SERVE_AUTOINDEX:
    html = exec.generateAutoindex(dir_path, uri)
    → put html in response body → send to browser
```

Browser requested a directory, no `index.html`, `autoindex on` set — instead of 403, generate an HTML page listing all files.

### Line by line

```cpp
DIR *dir = opendir(dir_path.c_str());
if (!dir)
    return "";
```
`opendir()` opens a directory for reading — like `cd` but in code. Returns NULL if path doesn't exist or no permission → returns empty string → 500.

---

```cpp
std::ostringstream html;
html << "<!DOCTYPE html><html><head><title>Index of " << uri << "</title>"
```
`ostringstream` = string builder, faster than `+` concatenation. `<!DOCTYPE html>` tells browser this is HTML5. `<title>` = text shown in browser tab.

---

```cpp
<style>table{width:100%...}</style>
```
Inline CSS. `border-collapse:collapse` removes double borders between cells. `font-family:monospace` gives the classic directory listing look.

---

```cpp
<h1>Index of /browse/</h1><hr>
<table><tr><th>File Name</th><th>Last Modified</th><th>Size</th></tr>
```
Page header and table column names. `<hr>` = horizontal line. `<th>` = bold header cell.

---

```cpp
struct dirent *entry;
while ((entry = readdir(dir)) != NULL)
```
`readdir()` reads one directory entry at a time. Returns NULL when done. `dirent` struct contains the filename and type.

---

```cpp
string name = entry->d_name;
if (name == ".")
    continue;
```
`d_name` = filename. Skip `.` (current directory — pointless to show). Keep `..` (parent — useful for navigation).

---

```cpp
string full_path = dir_path;
if (full_path[full_path.size() - 1] != '/')
    full_path += "/";
full_path += name;
```
Build full disk path: `./www/browse_files/photo.jpg`. Needed for `stat()` to get file metadata.

---

```cpp
struct stat s;
stat(full_path.c_str(), &s);
```
`stat()` fills `s` with file metadata — size, last modified time, type.

---

```cpp
char date_buf[128] = "-";
if (name != "..")
{
    struct tm *tm_ptr = localtime(&s.st_mtime);
    strftime(date_buf, sizeof(date_buf), "%d-%b-%Y %H:%M", tm_ptr);
}
```
`s.st_mtime` = last modified as Unix timestamp (seconds since 1970). `localtime()` converts to year/month/day. `strftime()` formats it as `12-May-2026 14:30`. `..` shows `-` — its modified time is meaningless.

---

```cpp
string size_str = "-";
if (entry->d_type == DT_DIR)
    name += "/";
else
    size_str = itoa98((size_t) s.st_size);
```
`DT_DIR` = this entry is a directory → append `/` to name. Directories show `-` for size. Files show byte count.

---

```cpp
html << "<tr><td><a href=\"" << uri;
if (!uri.empty() && uri[uri.size() - 1] != '/')
    html << "/";
html << name << "\">" << name << "</a></td>"
     << "<td>" << date_buf << "</td>"
     << "<td>" << size_str << "</td></tr>";
```
One table row per file. `<a href="/browse/photo.jpg">photo.jpg</a>` = clickable link. href built from `uri` + filename so clicking navigates to the file.

---

```cpp
closedir(dir);
html << "</table><hr></body></html>";
return html.str();
```
Always close the directory handle. Close HTML tags. `html.str()` converts `ostringstream` to `std::string` and returns it.

### What the browser sees

```
Index of /browse/
─────────────────────────────────────
File Name       Last Modified    Size
../             -                -
photos/         12-May-2026      -
readme.txt      11-May-2026      1024
logo.png        10-May-2026      48392
```

---

## Why `server_name` only takes one value

### What nginx supports

```nginx
server {
    server_name example.com www.example.com api.example.com;
}
```

One block answers to multiple names. nginx stores them as a list internally.

### What your code supports

```nginx
server {
    server_name example.com;   ← exactly one name
}
```

`ServerConfig.server_name` is a `string` — not a `vector<string>`. The parser reads one token after `server_name` then expects `;`.

### Why — two reasons

**1. The subject doesn't require it:**
> *"Set up multiple servers with different server names."*

Multiple server names = multiple server blocks, one name each. The subject never says "multiple names per block."

**2. The eval config only uses one name per block:**
```nginx
server { listen 8080; server_name localhost; }
server { listen 8081; server_name site2.local; }
```

### What happens if the evaluator tries two names

```nginx
server_name example.com www.example.com;
```

Parser reads `example.com` → checks for `;` → finds `www.example.com` instead → `fatalError("expected ';', got: 'www.example.com'")` → server exits with a clear error.

### Evaluator question

**"Why doesn't your server support multiple server names per block?"**
> "The subject asks for multiple servers with different server names — meaning multiple server blocks, one name each. We implement exactly that. `server_name` is a single string because the subject never requires one block to answer to multiple names. If two names are put on one line, the parser rejects it with a clear error — undefined behavior is worse than a clean refusal."

---

## Chunked Transfer-Encoding — Test Results

All 14 tests passed. Run with: `./webserv config/test_chunked.conf` then `python3 tests/test_chunked.py`

### Group 1 — Valid chunked bodies

| Test | Chunk format | Expected | Result |
|---|---|---|---|
| Single chunk | `5\r\nHello\r\n0\r\n\r\n` | 201 | PASS |
| Two chunks | `Hello` + `World` | 201 | PASS |
| Uppercase hex | `A\r\nHelloWorld\r\n` (A=10) | 201 | PASS |
| Mixed case hex | `b\r\nHelloWorld!\r\n` (b=11) | 201 | PASS |
| Empty body | `0\r\n\r\n` immediately | 201 | PASS |

### Group 2 — Malformed hex → 400

| Test | Bad chunk size | Expected | Result |
|---|---|---|---|
| Non-hex chars | `XZ` | 400 | PASS |
| Special chars | `5!` | 400 | PASS |
| Beyond F | `G` | 400 | PASS |
| Negative sign | `-5` | 400 | PASS |

### Group 3 — Exceeds max_body_size (limit = 20 bytes) → 413

| Test | Total bytes | Expected | Result |
|---|---|---|---|
| At limit (14 bytes) | 14 < 20 | 201 | PASS |
| Two chunks (12+12=24) | 24 > 20 | 413 | PASS |
| Single chunk (25) | 25 > 20 | 413 | PASS |

### Group 4 — Edge cases

| Test | Scenario | Expected | Result |
|---|---|---|---|
| GET + TE header | GET ignores Transfer-Encoding | 200 | PASS |
| Both TE + CL | Transfer-Encoding wins (RFC 7230 §3.3.3) | 201 | PASS |

---

## HTTP/1.0 vs HTTP/1.1 — Differences

| Feature | HTTP/1.0 | HTTP/1.1 |
|---|---|---|
| Persistent connections | No — one request per TCP | Yes — default keep-alive |
| `Host` header | Optional | **Mandatory** |
| Chunked encoding | No | Yes |
| Virtual hosting | Impossible | Built-in via `Host` |
| Pipelining | No | Yes |
| Range requests | No | Yes |
| Cache-Control | Basic | Full |
| Status codes | ~16 | 40+ |
| Methods | GET, HEAD, POST | + DELETE, PUT, OPTIONS... |

The subject requires virtual hosting — impossible without the mandatory `Host` header, which only exists in HTTP/1.1.

---

## Duplicate `Content-Length` header — RFC 7230 §3.3.2

### The rule — RFC 7230 §3.3.2 exact quote

> *"If a message is received that has multiple Content-Length header fields with field-values consisting of the same decimal value, or a single Content-Length header field with a field value containing a list of identical decimal values (e.g., "Content-Length: 42, 42"), indicating that duplicate Content-Length header fields have been generated or combined by an upstream message processor, then the recipient MUST either reject the message as invalid or replace the duplicated field-values with a single valid Content-Length field containing that decimal value prior to determining the message body length or forwarding the message."*

### Simple version

The RFC covers two cases:

**Case 1 — two separate headers with the same value:**
```
Content-Length: 42\r\n
Content-Length: 42\r\n   ← duplicate, same value
```
The RFC says this might have been generated accidentally by a proxy combining headers. MUST either reject or deduplicate.

**Case 2 — one header with a comma-separated list:**
```
Content-Length: 42, 42   ← same value twice in one header
```
Same rule applies.

**Case 3 — two headers with DIFFERENT values (the dangerous one):**
```
Content-Length: 0\r\n
Content-Length: 50\r\n   ← different values
```
Not covered by this paragraph — covered by the next paragraph which says MUST reject immediately. Two different values means proxy and server disagree on body size — core of HTTP Request Smuggling:

Proxy reads `0` → thinks request is done.
Server reads `50` → reads 50 bytes from the next request → hijacked.

### What the code did before the fix

`map::operator[]` silently overwrote the first value with the second — no error, attacker's value wins:

```
Content-Length: 5\r\n
Content-Length: 100\r\n   ← overwrites silently

parseBody() reads target_size = 100
bytes_received = 5 < 100 → waits forever or reads into next request
```

### The fix

```cpp
// RFC 7230 §3.3.2 — MUST reject message with multiple Content-Length values
if (key == "content-length" && req.headers.count("content-length") > 0) {
    setError(req, 400, "400 Bad Request: Duplicate Content-Length header");
    return;
}
```

Same pattern as the duplicate Host fix — detected inline during header parsing, fires immediately on the second occurrence.

### Evaluator question

**"What happens if a request has two Content-Length headers?"**
> "400 Bad Request — detected inline during `parseHeaders()`. RFC 7230 §3.3.2 requires rejecting it. Two values create proxy/backend disagreement on body size — the mechanism behind HTTP Request Smuggling. We catch it the same way we catch duplicate Host."

---

## Transfer-Encoding: chunked — Real world scenario

### When is chunked used?

When the server does not know the total size of the data before it starts sending. `Content-Length` is impossible — you can't put the size in the header if you don't know it yet.

### Real scenario — live stock price feed

A browser opens a page showing live stock prices. The server streams updates as they arrive from the exchange — no idea how many will come or when the stream ends.

```
Browser → GET /stocks/live HTTP/1.1
          Host: nasdaq.com
```

Server uses chunked because total bytes is unknown:

```
HTTP/1.1 200 OK
Transfer-Encoding: chunked

1A\r\n
{"AAPL": 189.45, ...}\r\n

18\r\n
{"TSLA": 242.10, ...}\r\n

1C\r\n
{"GOOGL": 178.32, ...}\r\n

0\r\n
\r\n              ← user closes tab → server sends this to end
```

Each chunk is one price update. The `0\r\n\r\n` only arrives when the server closes the stream.

### Other real world scenarios

| Scenario | Why size is unknown |
|---|---|
| Live stock/crypto prices | Updates arrive unpredictably |
| Server-Sent Events (SSE) | Stream never ends until user leaves |
| Large file compressed on the fly | Can't know compressed size before compressing |
| Database query with unknown row count | Results streamed as DB returns them |
| Video transcoding | Output size unknown until encoding finishes |
| AI text generation (ChatGPT streaming) | Tokens generated one by one in real time |

### The ChatGPT example

When ChatGPT streams its response word by word — that is chunked transfer encoding. Each word or sentence is one chunk. The server has no idea how long the answer will be before generating it. `Content-Length` is impossible. Chunked is the only option.

### Evaluator question

**"Why does HTTP need chunked transfer encoding at all?"**
> "Some responses have no defined total size before the server starts sending — live feeds, streaming, on-the-fly compression. Without chunked encoding, the server would have to buffer the entire response in memory first, calculate the size, then send. Chunked lets the server start sending immediately and signal the end with a zero-size chunk."

---

## CDN — Content Delivery Network

### The problem without a CDN

Your server is in Paris. A user in Tokyo requests your website. Every request travels Paris → Tokyo and back — ~400ms per round trip.

```
Tokyo user → Paris server → Tokyo user
             ← 400ms total →
```

### What a CDN does

A CDN is a network of servers spread worldwide. They store copies of your static files (images, CSS, JS, videos). Users get files from the nearest CDN server — not your origin server.

```
Tokyo user → CDN server in Tokyo → user
             ← 5ms total →
```

### How it works

```
First request  → CDN fetches from your origin server → stores a copy
All future     → CDN serves the copy from nearest location
               → your server is never hit again for that file
```

Your main server = **origin**. CDN servers = **edge servers** (they sit at the "edge" of the internet, close to users).

### What CDN serves vs does not serve

| CDN serves | CDN does NOT serve |
|---|---|
| Images, videos | Dynamic API responses |
| CSS, JS files | User-specific data |
| HTML pages (sometimes) | Database queries |
| Fonts | Login/auth responses |

### Relation to webserv

Your webserv serves static files directly — no CDN. In production, a CDN would sit in front of it, absorbing 90% of traffic. Your server only handles the 10% that can't be cached.

**One sentence:** A CDN is a worldwide network of servers that store copies of your files close to users so they download fast without hitting your main server.

---
