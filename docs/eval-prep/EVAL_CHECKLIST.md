# Eval Checklist — Line by Line

Format: requirement → what to say/do → how to test on your machine.
Go through these one at a time during the defense.

## Table of Contents

- [Code Review](#code-review) — [1] Siege · [2] HTTP basics · [3] I/O Multiplexing · [4] epoll · [5] one epoll_wait · [6–11] Grade-0 checks · [12] Compilation
- [Configuration](#configuration) — [13] ports · [14] hostnames · [15] error page · [16] body limit · [17] routes · [18] index · [19] methods
- [Basic Checks](#basic-checks) — [20] GET/POST/DELETE · [21] unknown requests · [22] status codes · [23] upload
- [CGI](#cgi) — [24] CGI works · [25] correct directory · [26] GET+POST · [27] error handling · [28] no crash
- [Browser Check](#browser-check) — [29] headers · [30] static site · [31] wrong URL · [32] autoindex · [33] redirect
- [Port Issues](#port-issues) — [34] multiple ports · [35] same port twice · [36] common ports
- [Siege & Stress Test](#siege--stress-test) — [37] availability · [38] memory · [39] hanging connections
- [Bonus](#bonus) — [B1] cookies · [B2] multiple CGI

---

## Code Review

---

### [1] Siege installation
> *"Launch the installation of siege with homebrew."*

**Test name:** `siege-install`
**Tests module:** none — evaluator installs the tool, you do nothing
**What evaluator checks:** that siege is available for stress testing later

**What it is:** Siege is a stress testing tool. Evaluator installs it — you do nothing here.
**On eval machine (Ubuntu):** `sudo apt install siege`
**On your Mac:** already installed at `/usr/local/bin/siege`

**How to test on your Mac:**
```bash
# terminal 1 — start server
./webserv config/eval_default.conf

# terminal 2 — run siege
siege -b -c 50 -t 30S http://localhost:8080/
```
**What to look for:** `Availability: >= 99.50%` and `Failed transactions: 0`

---

### [2] Basics of an HTTP server
> *"Ask explanations about the basics of an HTTP server."*

**Test name:** `http-architecture-explanation`
**Tests module:** the whole pipeline — ConfigParser → Server → HttpParser → Router → Executor → ResponseBuilder
**What evaluator checks:** that you understand the full request lifecycle and can explain it step by step without reading from notes

**What to say (in order):**
```
1. Read config file → parse server blocks and location blocks
2. Bind a socket to each port → listen for connections
3. epoll watches all fds at once (one thread, non-blocking)
4. Client connects → accept() → add fd to epoll
5. Data arrives → recv() → HttpParser parses the HTTP request
6. is_complete = true → Router picks the right location block
7. Executor handles the request (serve file, CGI, upload, delete)
8. ResponseBuilder builds the HTTP response
9. send() sends it back → keep-alive or close
```

**One sentence answer:**
> "Our server is a single-threaded, non-blocking event loop using epoll. It parses a nginx-style config file, accepts connections, parses HTTP/1.1 requests, routes them to the right handler, and sends back responses — all without ever blocking."

**How to test on your Mac:**
```bash
./webserv config/eval_default.conf
curl -v http://localhost:8080/         # full request/response
curl -v http://localhost:8080/missing  # 404
```

---

### [3] What function did you use for I/O Multiplexing?
> *"Ask what function the group used for I/O Multiplexing."*

**Test name:** `io-multiplexing-function`
**Tests module:** `src/server/Server.cpp` — `epollLoop()`
**What evaluator checks:** that you know which syscall you used and why it's better than select/poll

**Answer:** `epoll` — specifically `epoll_create()`, `epoll_ctl()`, and `epoll_wait()`.

> "We use epoll — the Linux kernel's I/O multiplexing interface. It lets us watch all client file descriptors simultaneously in a single thread without blocking."

**The three functions:**

| Function | What it does |
|---|---|
| `epoll_create()` | Creates the epoll instance — returns an fd |
| `epoll_ctl()` | Adds/removes/modifies fds to watch |
| `epoll_wait()` | Blocks until at least one fd is ready — returns the events |

**If asked why epoll and not select/poll:**
> "epoll is O(1) per event. `select` is O(n) and capped at 1024 fds. `poll` is O(n) with no fd limit. epoll is the correct choice for a production-grade server on Linux."

---

### [4] How does epoll work?
> *"Ask for an explanation of how does select() (or equivalent) work."*

**Test name:** `epoll-mechanics-explanation`
**Tests module:** `src/server/Server.cpp` — `epollLoop()`, `epoll_ctl()` calls
**What evaluator checks:** that you can explain the kernel-level behavior — not just "we call epoll_wait"

**What to say:**
> "epoll works in three steps. `epoll_create()` creates a kernel structure that tracks which fds we care about. `epoll_ctl()` registers each client fd with the events we want — EPOLLIN for read, EPOLLOUT for write. `epoll_wait()` blocks until at least one fd is ready — it returns only the ready fds, so we never waste time checking fds that have nothing to do."

**Key point the evaluator wants to hear:**
> "We only act on fds that are READY — we never loop over all clients blindly."

**Event flags:**

| Flag | Meaning |
|---|---|
| `EPOLLIN` | fd has data to read → call `recv()` |
| `EPOLLOUT` | fd ready to write → call `send()` |
| `EPOLLERR` | error on fd → close client |
| `EPOLLHUP` | client hung up → close client |

**How to show the evaluator:**
```bash
grep -n "epoll" src/server/Server.cpp | head -20
```

---

### [5] Only one epoll_wait? How is accept/read/write managed?
> *"Ask if they use only one select() (or equivalent) and how they've managed the server to accept and the client to read/write."*

**Test name:** `single-epoll-wait-verification`
**Tests module:** `src/server/Server.cpp` — the entire loop, `accept()`, `fcntl()`, `recv()`, `send()`
**What evaluator checks:** exactly one `epoll_wait()` in the whole project, and that accept/recv/send all happen inside it

**Part 1 — one epoll_wait:**
> "Yes — exactly one `epoll_wait()` in the entire codebase, inside `Server::epollLoop()`. Verify: `grep -rn epoll_wait src/ | wc -l` returns 1."

**Part 2 — how accept and read/write are managed:**
> "The listening socket is registered in epoll like any client fd. When `epoll_wait()` returns an event on the listen fd, we call `accept()`, set the new fd to `O_NONBLOCK` with `fcntl()`, and register it in epoll. For client fds, EPOLLIN → `recv()`, EPOLLOUT → `send()` — one call per event, then back to `epoll_wait()`."

**The flow:**
```
epoll_wait() returns events
    ├─ event on listen_fd  → accept() → fcntl(O_NONBLOCK) → epoll_ctl(ADD)
    ├─ EPOLLIN on client   → recv() → feed HttpParser
    ├─ EPOLLOUT on client  → send() response
    └─ EPOLLERR/HUP        → close client fd
back to epoll_wait()
```

**How to show the evaluator:**
```bash
grep -rn "epoll_wait" src/
grep -rn "accept" src/server/Server.cpp
```

---

### [6] ⚠️ GRADE 0 — epoll_wait checks read AND write at the same time?
> *"The select() should be in the main loop and should check fds for read and write AT THE SAME TIME. If not, grade is 0."*

**Test name:** `grade0-read-write-same-epoll`
**Tests module:** `src/server/Server.cpp` — `epollLoop()` — must see EPOLLIN and EPOLLOUT both handled in one loop
**What evaluator checks:** that there is NOT two separate epoll loops (one for reads, one for writes)

**What they check:** `epoll_wait()` handles both `EPOLLIN` and `EPOLLOUT` in one call — not two separate loops.

**What to say:**
> "Our single `epoll_wait()` handles both read and write events simultaneously. Client fds are registered with `EPOLLIN` to detect incoming data, and switched to `EPOLLOUT` when a response is ready — all within the same loop."

**Verify on your machine:**
```bash
grep -rn "epoll_wait" src/ | wc -l         # must return 1
grep -rn "EPOLLIN\|EPOLLOUT" src/server/   # must appear in same loop
```

---

### [7] ⚠️ GRADE 0 — Only one read/write per client per epoll_wait()?
> *"There should be only one read or one write per client per select(). Ask to show the code from select() to the read and write of a client."*

**Test name:** `grade0-one-recv-one-send-per-event`
**Tests module:** `src/server/Server.cpp` — `readClient()` (one recv) and `writeClient()` (one send)
**What evaluator checks:** no while loop around recv/send — one syscall per epoll event, then return to epoll_wait

**What they check:** For each epoll event, exactly one `recv()` OR one `send()` — never both, never in a loop.

**What to say:**
> "For each event from `epoll_wait()`, we call either one `recv()` or one `send()` — never both, never in a loop. If recv() returns less data than expected we store it and wait for the next EPOLLIN. If send() doesn't finish we track the offset and wait for the next EPOLLOUT."

**Walk the evaluator through:**
```
epoll_wait() → event on fd
    → EPOLLIN  → exactly ONE recv()  → return to epoll_wait()
    → EPOLLOUT → exactly ONE send()  → return to epoll_wait()
```

**Verify:**
```bash
grep -n "recv\|send" src/server/Server.cpp | grep -v "//"
# recv should appear exactly once, send exactly once
```

---

### [8] ⚠️ GRADE 0 — If error on recv/send, is the client removed?
> *"Search for all read/recv/write/send on a socket and check that, if an error is returned, the client is removed."*

**Test name:** `grade0-close-on-recv-send-error`
**Tests module:** `src/server/Server.cpp` — return value check after `recv()` and `send()`, `closeClient()` call
**What evaluator checks:** both 0 and -1 from recv/send trigger closeClient — not just one of them

**What they check:** Every `recv()` and `send()` checks for both `0` (disconnect) and `-1` (error) — both trigger `closeClient()`.

**What to say:**
> "Every `recv()` and `send()` return value is checked for both `0` and `-1`. `0` means the client closed the connection — we close the fd. `-1` means an error — we also close the fd. In both cases `closeClient()` removes the fd from epoll and cleans up all state."

**Verify:**
```bash
grep -A5 "recv(" src/server/Server.cpp
grep -A5 "send(" src/server/Server.cpp
# both 0 and -1 must trigger closeClient()
```

---

### [9] ⚠️ GRADE 0 — Are BOTH 0 and -1 checked on recv/send?
> *"Check if the returned value is correctly checked — checking only -1 or 0 is not enough, both should be checked."*

**Test name:** `grade0-check-both-zero-and-minus-one`
**Tests module:** `src/server/Server.cpp` — the exact if-condition after recv/send
**What evaluator checks:** literally reads the if-condition — needs to see `n == 0 || n == -1` or equivalent

**The trap:**
```cpp
// WRONG — only -1
if (recv(fd, buf, SIZE, 0) == -1) closeClient(fd);

// WRONG — only 0
if (recv(fd, buf, SIZE, 0) == 0) closeClient(fd);

// CORRECT — both
int n = recv(fd, buf, SIZE, 0);
if (n == 0 || n == -1) closeClient(fd);
```

**What to say:**
> "`0` means the client disconnected cleanly — TCP FIN received. `-1` means a socket error. We handle both with `closeClient()`. Checking only `-1` would leave zombie connections from clients that disconnected cleanly."

**Verify:**
```bash
grep -n "recv\|send" src/server/Server.cpp | grep -v "//"
# show evaluator the exact lines where both cases are handled
```

---

### [10] ⚠️ GRADE 0 — Is errno checked after recv/send?
> *"If errno is checked after read/recv/write/send, the grade is 0 and the evaluation process ends now."*

**Test name:** `grade0-no-errno-after-io`
**Tests module:** `src/server/Server.cpp` — grep for errno near recv/send
**What evaluator checks:** `errno` must never appear right after recv or send — return value is enough

**Must NOT exist in your code:**
```cpp
recv(fd, buf, SIZE, 0);
if (errno == EAGAIN) { ... }   // ← instant grade 0
```

**What to say:**
> "We never check `errno` after `recv` or `send`. We rely entirely on the return value — `0` for disconnect, `-1` for error, positive for bytes transferred."

**Verify:**
```bash
grep -n "errno" src/server/Server.cpp
# must return zero results near recv/send
```

---

### [11] ⚠️ GRADE 0 — Any fd read/written without going through epoll?
> *"Writing or reading ANY file descriptor without going through select() is strictly FORBIDDEN."*

**Test name:** `grade0-no-io-outside-epoll`
**Tests module:** `src/server/Server.cpp` — every recv/send call, all branches
**What evaluator checks:** recv/send on sockets only happens inside the epoll event handler — never speculatively

**The violation:**
```cpp
int fd = accept(...);
recv(fd, buf, SIZE, 0);  // ← called immediately without epoll — FORBIDDEN
```

**Exception:** `read()` on regular disk files and CGI pipes is fine — epoll only applies to sockets.

**What to say:**
> "Every `recv()` and `send()` on a socket is called only after `epoll_wait()` signals it's ready. The only `read()` calls outside epoll are on disk files and CGI stdout pipes — those are not sockets."

**Verify:**
```bash
grep -rn "recv\|send" src/ | grep -v "//"
# every result must be inside the epoll event handler
```

---

### [12] Compilation — no re-link issue?
> *"The project must compile without any re-link issue."*

**Test name:** `makefile-no-relink`
**Tests module:** `Makefile` — dependency tracking with `-MMD -MP`, `.d` files
**What evaluator checks:** `make` → `make` produces "Nothing to be done" — no spurious recompilation

**What to say:**
> "Our Makefile uses `-MMD -MP` flags which auto-generate `.d` dependency files per source file. Running `make` twice — the second time produces 'Nothing to be done'."

**Verify:**
```bash
make re   # clean rebuild — must succeed with no errors
make      # second run — must say "Nothing to be done"
head -5 Makefile  # must show -Wall -Wextra -Werror -std=c++98
```

---

## Configuration

---

### [13] Multiple servers with different ports
> *"Setup multiple servers with different ports."*

**Test name:** `config-multiple-ports`
**Tests module:** `src/config/ConfigParser.cpp` — `parse()`, `parseServer()` for each server block; `src/server/Server.cpp` — bind loop
**What evaluator checks:** each port binds independently; requests to port 8080 and 8081 return different content

**Your config:**
```nginx
server { listen 8080; server_name localhost; ... }
server { listen 8081; server_name site1.local; ... }
server { listen 8081; server_name site2.local; ... }
```

**What to say:**
> "Each server block has its own `listen` port. Ayman's server binds a socket per unique port. `validateConfigs()` rejects duplicate port + server_name combinations at startup."

**Test:**
```bash
./webserv config/eval_default.conf
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/  # 200
curl -s -o /dev/null -w "%{http_code}" http://localhost:8081/  # 200
curl http://localhost:9999/  # connection refused — correct
```

---

### [14] Multiple servers with different hostnames (virtual hosting)
> *"Setup multiple servers with different hostnames (use: curl --resolve example.com:80:127.0.0.1 http://example.com/)."*

**Test name:** `config-virtual-hosting`
**Tests module:** `src/router/Router.cpp` — `matchServerConfig()` reads `req.headers["host"]`; `src/parser/HttpParser.cpp` — stores `Host:` header
**What evaluator checks:** same port, different `Host:` header → different server block → different root → different content

**What to say:**
> "Virtual hosting works via the `Host:` header. `Router::matchServerConfig()` compares `req.headers[\"host\"]` against each `server_name`. RFC 7230 §5.4: server MUST return 400 if Host header is missing."

**Test:**
```bash
./webserv config/eval_default.conf

# site1.local on port 8081
curl -v --resolve site1.local:8081:127.0.0.1 http://site1.local:8081/

# site2.local on port 8081 — different content
curl -v --resolve site2.local:8081:127.0.0.1 http://site2.local:8081/
```

---

### [15] Default error page
> *"Setup default error page (try to change the error 404)."*

**Test name:** `config-custom-error-page`
**Tests module:** `src/config/ConfigParser.cpp` — `error_page` directive; `src/response/ResponseBuilder.cpp` — `buildError()` checks `error_pages.count(code)`
**What evaluator checks:** 404 response body is your custom HTML, not a generic fallback

**Your config:**
```nginx
error_page 404 ./www/errors/404.html;
```

**What to say:**
> "`ResponseBuilder::buildError()` checks `error_pages.count(code)` first — if found, serves that file. Otherwise generates a default HTML response."

**Test:**
```bash
curl -v http://localhost:8080/this-does-not-exist
# body should be your custom 404.html, not a generic response
```

---

### [16] Limit client body size
> *"Limit the client body (use: curl -X POST -H "Content-Type: plain/text" --data "BODY IS HERE...")."*

**Test name:** `config-body-size-limit`
**Tests module:** `src/parser/HttpParser.cpp` — `parseBody()` line ~177 and `unchunkBody()` line ~221 — both check against `max_body_size`
**What evaluator checks:** server returns 413 before processing the body, not after

**What to say:**
> "`client_max_body_size` is enforced in `parseBody()` for Content-Length requests, and in `unchunkBody()` for chunked requests. Both return 413 Content Too Large — body is rejected before being written to disk."

**To demo — set a tiny limit temporarily:**
```nginx
client_max_body_size 10;   # 10 bytes
```

**Test:**
```bash
curl -X POST -H "Content-Type: plain/text" \
     --data "this is longer than 10 bytes" \
     http://localhost:8080/upload/
# expect: 413 Content Too Large
```

---

### [17] Routes to different directories
> *"Setup routes in a server to different directories."*

**Test name:** `config-location-routing`
**Tests module:** `src/config/ConfigParser.cpp` — `root` per location; `src/router/Router.cpp` — longest-prefix match; `src/executor/Executor.cpp` — path resolution
**What evaluator checks:** different URI prefixes resolve to different filesystem roots

**What to say:**
> "Each location block has its own `root` — or inherits from the server block. `LocationSorter` sorts by longest prefix first. URI is stripped of the prefix, remainder appended to root."

**Test:**
```bash
curl -v http://localhost:8080/         # root: ./www/site1 → index.html
curl -v http://localhost:8080/browse/  # root: ./www/site1 (inherited), serves ./www/site1/browse/
curl -v http://localhost:8080/cgi-bin/ # root: ./cgi-bin
```

---

### [18] Default file for directory requests
> *"Setup a default file to search for if you ask for a directory."*

**Test name:** `config-index-directive`
**Tests module:** `src/config/ConfigParser.cpp` — `index` directive (inherited from server block); `src/executor/Executor.cpp` — appends index filename when URI is a directory
**What evaluator checks:** requesting `/` or any directory URI returns the index file, not a 404

**What to say:**
> "The `index` directive sets the default file served when a URI points to a directory. Inherited from server block if not set in location. Executor appends the index filename to root and serves it."

**Test:**
```bash
curl -v http://localhost:8080/
# expect: 200 + index.html content

curl -v http://localhost:8080/browse/
# autoindex on + no index.html → directory listing, not 404
```

**If asked: index vs autoindex priority:**
> "We try index file first. If missing and autoindex on → directory listing. If autoindex off → 404."

---

### [19] Methods whitelist per route
> *"Setup a list of methods accepted for a certain route (try to delete with and without permission)."*

**Test name:** `config-methods-whitelist`
**Tests module:** `src/config/ConfigParser.cpp` — `methods` directive; `src/router/Router.cpp` — method check against `loc.methods`
**What evaluator checks:** method not in list → 405 with `Allow:` header listing permitted methods

**Your config:**
```nginx
location / { methods GET; }
location /upload/ { methods POST DELETE; }
```

**What to say:**
> "`methods` is a whitelist stored in `loc.methods` as a vector. Router checks the request method — not listed → 405 Method Not Allowed."

**Test with permission:**
```bash
curl -v -X DELETE http://localhost:8080/upload/somefile.txt
# expect: 204 or 404
```

**Test without permission:**
```bash
curl -v -X DELETE http://localhost:8080/
# expect: 405 Method Not Allowed

curl -v -X POST --data "test" http://localhost:8080/
# expect: 405 Method Not Allowed
```

---

## Basic Checks

---

### [20] GET, POST, DELETE all work
> *"GET, POST and DELETE requests should work."*

**Test name:** `basic-three-methods`
**Tests module:** `src/executor/Executor.cpp` — three separate branches: `serveStatic()`, `handleUpload()`, `handleDelete()`
**What evaluator checks:** each method returns the right status code and produces the right side effect

**What to say:**
> "GET serves files from disk. POST writes body to `upload_store` and returns 201. DELETE removes the file and returns 204. All three handled by separate branches in the Executor."

**Test:**
```bash
# GET
curl -v http://localhost:8080/

# POST — upload text body
curl -v -X POST -H "Content-Type: text/plain" \
     --data "hello world" http://localhost:8080/upload/

# DELETE (use a real file from upload dir)
ls www/upload/
curl -v -X DELETE http://localhost:8080/upload/<filename>
```

---

### [21] Unknown requests must not crash the server
> *"UNKNOWN requests should not result in a crash."*

**Test name:** `basic-unknown-method-no-crash`
**Tests module:** `src/parser/HttpParser.cpp` — `parseRequestLine()` — rejects unknown methods with 501; `src/server/Server.cpp` — loop continues after error
**What evaluator checks:** server stays alive after a bad method — send another request and get a normal response

**What to say:**
> "Unknown methods are caught in `parseRequestLine()` — anything other than GET, POST, DELETE returns 501 Not Implemented. `setError()` sets `is_complete = true` → clean error response, not a crash."

**Test:**
```bash
curl -v -X PATCH http://localhost:8080/    # 501
curl -v -X PUT http://localhost:8080/      # 501
curl -v -X BLABLA http://localhost:8080/   # 501
curl -v http://localhost:8080/             # 200 — server still alive
```

---

### [22] Every test returns appropriate status code
> *"For every test you should receive the appropriate status code."*

**Test name:** `basic-status-codes`
**Tests module:** `src/response/ResponseBuilder.cpp` — every build function sets the right status; `src/parser/HttpParser.cpp` — parser sets `error_code`
**What evaluator checks:** you know every status code cold and can trigger each one on demand

**Status codes to know cold:**

| Code | Meaning | Trigger |
|---|---|---|
| 200 | OK | GET file found |
| 201 | Created | POST upload succeeded |
| 204 | No Content | DELETE succeeded |
| 301 | Moved Permanently | `return 301 /url` in config |
| 302 | Found | `return 302 /url` in config |
| 400 | Bad Request | Malformed request / missing Host |
| 403 | Forbidden | File exists but no read permission |
| 404 | Not Found | File not on disk |
| 405 | Method Not Allowed | Method not in `methods` list |
| 411 | Length Required | POST with no Content-Length or Transfer-Encoding |
| 413 | Content Too Large | Body exceeds `client_max_body_size` |
| 501 | Not Implemented | Unknown method |
| 505 | HTTP Version Not Supported | Not HTTP/1.1 |

**Quick test all at once:**
```bash
curl -s -o /dev/null -w "%{http_code}\n" http://localhost:8080/              # 200
curl -s -o /dev/null -w "%{http_code}\n" http://localhost:8080/missing       # 404
curl -s -o /dev/null -w "%{http_code}\n" -X DELETE http://localhost:8080/    # 405
curl -s -o /dev/null -w "%{http_code}\n" -X PATCH http://localhost:8080/     # 501
curl -s -o /dev/null -w "%{http_code}\n" http://localhost:8080/old/          # 301
```

---

### [23] Upload a file and get it back
> *"Upload some file to the server and get it back."*

**Test name:** `basic-upload-and-retrieve`
**Tests module:** `src/executor/Executor.cpp` — `handleUpload()` writes body to `upload_store`; `serveStatic()` reads it back
**What evaluator checks:** file stored on disk with correct content, retrievable by GET at same path

**What to say:**
> "POST writes `req.body` to the `upload_store` directory. GET retrieves it from the same path. The file is stored as-is — no transformation."

**Test:**
```bash
# upload
curl -v -X POST -H "Content-Type: text/plain" \
     --data "hello from eval" http://localhost:8080/upload/

# check file was created
ls ./www/upload/

# retrieve it
curl -v http://localhost:8080/upload/<filename>
# expect: "hello from eval"
```

---

## CGI

---

### [24] Server works fine using CGI
> *"The server is working fine using a CGI."*

**Test name:** `cgi-basic-execution`
**Tests module:** `src/executor/Executor.cpp` — `runCgi()` forks + execve; `src/server/Server.cpp` — `checkCgiTimeouts()`, reads CGI stdout via epoll
**What evaluator checks:** CGI script executes and returns a valid HTTP response (status line + headers + body)

**What to say:**
> "CGI is triggered when the URI matches `cgi_ext`. Executor forks, the child execs the binary with the script path as argv[1], environment variables are set from request headers. The parent reads CGI stdout via epoll and builds the response."

**Test:**
```bash
curl -v http://localhost:8080/cgi-bin/hello.php
curl -v http://localhost:8080/cgi-bin/py/hello.py
# expect: 200 + CGI script output
```

---

### [25] CGI runs in the correct directory
> *"The CGI should be run in the correct directory for relative path file access."*

**Test name:** `cgi-chdir-correctness`
**Tests module:** `src/executor/Executor.cpp` — `chdir()` call in child process before `execve()`
**What evaluator checks:** a CGI script that opens a relative path file (`./data.txt`) finds it correctly

**What to say:**
> "After fork, the child process calls `chdir()` to the directory containing the script before `exec()`. This means relative file paths inside the script resolve correctly — a script in `/cgi-bin/` that opens `./data.txt` finds it in `./cgi-bin/data.txt`."

**Test:**
```bash
# a CGI script that reads a relative path file
curl -v http://localhost:8080/cgi-bin/hello.php
# if it returns expected output, chdir to cgi-bin worked
```

---

### [26] CGI works with GET and POST
> *"You have to test the CGI with GET and POST methods."*

**Test name:** `cgi-get-and-post`
**Tests module:** `src/executor/Executor.cpp` — sets `QUERY_STRING` for GET, writes body to pipe for POST; `src/parser/HttpParser.cpp` — splits query string at `?`
**What evaluator checks:** GET passes query string via env; POST passes body via stdin — both work

**GET — query string passed via QUERY_STRING env var:**
```bash
curl -v "http://localhost:8080/cgi-bin/hello.php?name=mehdi&age=21"
# CGI sees QUERY_STRING=name=mehdi&age=21
```

**POST — body passed via stdin:**
```bash
curl -v -X POST -H "Content-Type: application/x-www-form-urlencoded" \
     --data "name=mehdi&age=21" \
     http://localhost:8080/cgi-bin/hello.php
# CGI reads body from stdin, sees CONTENT_LENGTH and CONTENT_TYPE env vars
```

**What to say:**
> "For GET, `req.query_string` (split at `?` by parser) is passed as `QUERY_STRING`. For POST, `req.body` is written to a temp file and piped to CGI stdin. `CONTENT_LENGTH` and `CONTENT_TYPE` come from the parsed headers."

---

### [27] CGI error handling — infinite loop and bad scripts
> *"Test with files containing errors to see if error handling works."*

**Test name:** `cgi-timeout-and-error`
**Tests module:** `src/server/Server.cpp` — `checkCgiTimeouts()` sends SIGKILL after `CGI_TIMEOUT_SEC`; `src/executor/Executor.cpp` — checks exit code
**What evaluator checks:** server returns 504 on timeout (not hang forever), 502 on bad script (not crash)

**Infinite loop test:**
```bash
# infinite.php has while(true){} — server must kill it
curl --max-time 10 http://localhost:8080/cgi-bin/infinite.php
# expect: 504 Gateway Timeout after 5 seconds
```

**Script with error (non-zero exit):**
```bash
curl -v http://localhost:8080/cgi-bin/crash.php
# expect: 502 Bad Gateway
```

**What to say:**
> "`checkCgiTimeouts()` runs on every epoll iteration. If `time(NULL) - client.cgi_start > CGI_TIMEOUT_SEC` (5 seconds), it sends `SIGKILL` to the CGI process and returns 504. A non-zero exit or empty output returns 502 Bad Gateway."

---

### [28] Server never crashes — error always visible
> *"The server should never crash and an error should be visible in case of a problem."*

**Test name:** `server-resilience-no-crash`
**Tests module:** `src/parser/HttpParser.cpp` — `setError()` on any bad input; `src/server/Server.cpp` — error path always calls `closeClient()`, never exits
**What evaluator checks:** garbage input, partial requests, abrupt disconnects — server keeps running and returns an error response

**What to say:**
> "Every error path in the parser calls `setError()` which sets `error_code` and `is_complete = true` — the epoll loop always sends an error response, never hangs. CGI errors return 502 or 504. The server process itself has no `exit()` call in the request handling path."

**Test:**
```bash
# send garbage request line
printf "GARBAGE\r\n\r\n" | nc localhost 8080
# expect: 400 or 501, server keeps running

# abrupt disconnect mid-headers
python3 -c "import socket; s=socket.socket(); s.connect(('127.0.0.1',8080)); s.send(b'GET / HTTP/1.1\r\n'); s.close()"
# expect: server keeps running

# verify server still alive
curl -v http://localhost:8080/
```

---

## Browser Check

---

### [29] Connect with browser — check headers
> *"Use the reference browser. Open network tab, connect to server, look at request and response headers."*

**Test name:** `browser-inspect-headers`
**Tests module:** `src/response/ResponseBuilder.cpp` — sets Content-Type, Content-Length headers; `src/parser/HttpParser.cpp` — parses all request headers
**What evaluator checks:** response has correct Content-Type and Content-Length; request headers (Host, User-Agent) were accepted

**What to do:**
1. Open browser → F12 → Network tab
2. Go to `http://localhost:8080/`
3. Click the request → Headers tab
4. Show evaluator: Request Headers (Host, User-Agent, Accept...) and Response Headers (Content-Type, Content-Length...)

**What to say:**
> "The browser sends a standard HTTP/1.1 request with Host header — our parser accepts it. The response includes Content-Type and Content-Length headers built by ResponseBuilder."

---

### [30] Serve a fully static website
> *"It should be compatible to serve a fully static website."*

**Test name:** `browser-static-site`
**Tests module:** `src/executor/Executor.cpp` — `serveStatic()` reads file from disk; `src/response/ResponseBuilder.cpp` — MIME type detection from extension
**What evaluator checks:** HTML, CSS, images all load correctly in the browser — MIME types are correct

**What to do:** Open browser to `http://localhost:8080/` — show a complete page with HTML, CSS, images loading correctly.

**What to say:**
> "GET requests serve any file type from disk. The MIME type is set in the Content-Type header based on file extension — html→text/html, css→text/css, jpg→image/jpeg, etc."

---

### [31] Wrong URL — proper error response
> *"Try a wrong URL on the server."*

**Test name:** `browser-wrong-url-404`
**Tests module:** `src/executor/Executor.cpp` — `serveStatic()` calls `access()` to check file exists; `src/response/ResponseBuilder.cpp` — `buildError(404)`
**What evaluator checks:** custom 404 page is shown (not a blank page or crash)

```bash
curl -v http://localhost:8080/this-does-not-exist
# expect: 404 + custom error page body
```

In browser: go to `http://localhost:8080/doesnotexist` — should show your custom 404 page.

---

### [32] List a directory — autoindex
> *"Try to list a directory."*

**Test name:** `browser-autoindex-listing`
**Tests module:** `src/executor/Executor.cpp` — `generateAutoindex()` builds HTML with `opendir/readdir`; `src/router/Router.cpp` — returns `SERVE_AUTOINDEX` directive
**What evaluator checks:** directory listing is a valid HTML page with clickable links to files

```bash
curl -v http://localhost:8080/browse/
# expect: 200 + HTML directory listing (autoindex on in config)
```

In browser: navigate to `http://localhost:8080/browse/` — should show clickable file list.

**What to say:**
> "When `autoindex on` and the URI is a directory with no index file, the Executor generates an HTML page listing directory contents using `opendir()` and `readdir()`. File sizes and dates are included."

---

### [33] Redirected URL
> *"Try a redirected URL."*

**Test name:** `browser-redirect`
**Tests module:** `src/config/ConfigParser.cpp` — `return` directive; `src/router/Router.cpp` — returns `REDIRECT` directive; `src/response/ResponseBuilder.cpp` — `buildRedirect()` adds `Location:` header
**What evaluator checks:** response is 301/302 with `Location:` header, browser follows it automatically

```bash
curl -v http://localhost:8080/old/
# expect: 301 Moved Permanently + Location: /

curl -v -L http://localhost:8080/old/
# -L follows the redirect automatically → final 200
```

**What to say:**
> "`return 301 /` in the location block stores `redirect_code=301` and `redirect_url=/`. Router detects it → `ResponseBuilder::buildRedirect()` adds `Location:` header and returns 301."

---

## Port Issues

---

### [34] Multiple ports with different websites in browser
> *"Setup multiple ports and use different websites. Use browser to verify."*

**Test name:** `ports-two-sites-in-browser`
**Tests module:** `src/server/Server.cpp` — bind loop per unique port; `src/config/ConfigParser.cpp` — multiple server blocks
**What evaluator checks:** 8080 and 8081 show visibly different content in the browser

**Test:**
- Open `http://localhost:8080/` in browser → shows site1 content
- Open `http://localhost:8081/` in browser → shows site2 content (different root)

---

### [35] Same port twice in config must not work
> *"Try to setup the same port multiple times. It should not work."*

**Test name:** `config-duplicate-port-rejected`
**Tests module:** `src/config/ConfigParser.cpp` — `validateConfigs()` checks all server pairs for same port + server_name
**What evaluator checks:** server exits at startup with a clear error — it does NOT silently use only the first block

**Test:** Add duplicate server block in config:
```nginx
server { listen 8080; server_name localhost; root ./www/site1; location / { methods GET; } }
server { listen 8080; server_name localhost; root ./www/site1; location / { methods GET; } }
```

```bash
./webserv config/eval_dupport.conf
# expect: fatalError() — server refuses to start
# "[ERROR] duplicate server: port 8080 with server_name 'localhost'"
```

**What to say:**
> "`validateConfigs()` loops all server pairs — same port AND same server_name → `fatalError()`. The server refuses to start rather than silently using the first one."

---

### [36] Multiple servers with common ports
> *"Launch multiple servers at the same time with different configurations but with common ports."*

**Test name:** `ports-two-processes-same-port`
**Tests module:** `src/server/Server.cpp` — `bind()` call, `SO_REUSEADDR` socket option
**What evaluator checks:** second server process fails immediately on bind() — OS rejects it

```bash
# terminal 1
./webserv config/eval_default.conf

# terminal 2 — same port
./webserv config/eval_default.conf
# expect: bind() fails — "Address already in use"
```

**What to say:**
> "The OS rejects `bind()` on a port already in use by another process. `SO_REUSEADDR` helps after a clean shutdown (TIME_WAIT sockets) but not for two simultaneous processes. The second server exits with a bind error."

---

## Siege & Stress Test

---

### [37] Availability >= 99.5% under siege
> *"Availability should be above 99.5% for a simple GET on an empty page with siege -b."*

**Test name:** `siege-availability`
**Tests module:** `src/server/Server.cpp` — the entire epoll loop under concurrent load
**What evaluator checks:** server handles 50 concurrent clients for 30 seconds with < 0.5% failure rate

```bash
./webserv config/eval_default.conf
siege -b -c 50 -t 30S http://localhost:8080/
```

**What to look for in output:**
```
Availability:        99.XX %   ← must be >= 99.50%
Failed transactions: 0         ← ideally 0
```

**If below 99.5%:** Check for hanging connections, blocked epoll loop, or CGI zombies.

---

### [38] No memory leak
> *"Verify there is no memory leak — memory should not go up indefinitely."*

**Test name:** `memory-no-leak`
**Tests module:** `src/server/Server.cpp` — `closeClient()` cleans all state; `src/executor/Executor.cpp` — unlinks CGI temp files
**What evaluator checks:** RSS (resident memory) stays flat during a long siege run; valgrind shows no definitely-lost blocks

```bash
# run valgrind
make valgrind

# or monitor process memory during siege
./webserv config/eval_default.conf &
siege -b -c 50 -t 60S http://localhost:8080/ &
watch -n1 "ps aux | grep webserv | grep -v grep"
# RSS column must not grow indefinitely
```

**What to say:**
> "Every heap allocation is freed before the corresponding scope exits. CGI temp files are unlinked after use. Client state is fully cleaned up in `closeClient()`. We verified with valgrind — no definitely lost blocks."

---

### [39] No hanging connections — siege runs indefinitely
> *"Check if there is no hanging connection. You should be able to use siege indefinitely without having to restart the server."*

**Test name:** `siege-no-hanging-connections`
**Tests module:** `src/server/Server.cpp` — `EPOLLERR`/`EPOLLHUP` handling, `closeClient()`, CGI timeout cleanup
**What evaluator checks:** `ss -tnp | grep 8080 | wc -l` stays constant — connections open and close cleanly

```bash
# run a long siege
siege -b -c 50 -t 300S http://localhost:8080/

# while running, check for hanging connections
watch -n2 "ss -tnp | grep 8080 | wc -l"
# connection count must not grow indefinitely
```

**What to say:**
> "Every connection either completes and resets to `READING_HEADERS` (keep-alive) or is closed via `closeClient()`. `EPOLLERR` and `EPOLLHUP` events are handled first in the loop — broken connections are removed immediately."

---

## Bonus

---

### [B1] Cookies and session
> *"There is a working session and cookies system on the webserver."*

**Test name:** `bonus-cookies-session`
**Tests module:** `src/executor/Executor.cpp` or CGI script — sets `Set-Cookie:` header; parser stores it; sent back with `Cookie:` on next request
**What evaluator checks:** server sends `Set-Cookie:`, browser/curl sends `Cookie:` on next request, state is maintained

```bash
curl -v -c cookies.txt -b cookies.txt http://localhost:8080/cgi-bin/session.php
# -c saves cookies to file, -b sends them on next request
```

---

### [B2] More than one CGI system
> *"There is more than one CGI system."*

**Test name:** `bonus-multiple-cgi`
**Tests module:** `src/config/ConfigParser.cpp` — two location blocks with different `cgi_ext` + `cgi_binary`; `src/executor/Executor.cpp` — uses `loc.cgi_binary`
**What evaluator checks:** both PHP and Python CGI scripts execute correctly

Your config already has two:
```nginx
location /cgi-bin/    { cgi_ext .php; cgi_binary /usr/bin/php-cgi;  }
location /cgi-bin/py/ { cgi_ext .py;  cgi_binary /usr/bin/python3;  }
```

```bash
curl http://localhost:8080/cgi-bin/hello.php       # PHP CGI
curl http://localhost:8080/cgi-bin/py/hello.py     # Python CGI
```

---

### Docker — run container in bash terminal

```bash
# drop into bash instead of starting server
docker run -it --rm -p 8080:8080 webserv-man /bin/bash

# inside container — start server manually
./webserv config/eval_default.conf
```

**Server running + shell at the same time:**
```bash
# terminal 1 — start container (server runs)
docker run -it --rm -p 8080:8080 webserv-man

# terminal 2 — shell into the same container
docker exec -it $(docker ps -q) /bin/bash
```

---
