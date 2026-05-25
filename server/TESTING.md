# Webserv — Full Evaluation Testing Guide

> Covers every eval-sheet check, subject requirement, and RFC rule.
> Structured around the pipeline: **Ayman → Mehdi → Youssef**.
> For each test: **Why** · **What** · **How** · **Expected** · **F12** · **Real-life analogy**

---

## The Pipeline — Mental Model

```
Browser / curl
      │
      │  TCP SYN/ACK  (Ayman — epoll + accept)
      ▼
┌─────────────────────────────────────────────────────────────────┐
│  AYMAN — Server (epoll)                                         │
│  epoll_wait() → acceptClient() → EPOLLIN → readClient()        │
│  recv() fills recv_buffer                                        │
└──────────────────────────┬──────────────────────────────────────┘
                           │  raw bytes in recv_buffer
                           ▼
┌─────────────────────────────────────────────────────────────────┐
│  MEHDI — HttpParser                                             │
│  parse(recv_buffer) → parseRequestLine() → parseHeaders()      │
│  → parseBody() / unchunkBody()                                  │
│  → fills HttpRequest{method, uri, headers, body, error_code}   │
└──────────────────────────┬──────────────────────────────────────┘
                           │  HttpRequest (or error_code ≠ 0)
                           ▼
┌─────────────────────────────────────────────────────────────────┐
│  YOUSSEF — Router                                               │
│  route(req, cfg) → matchLocation() → checkMethod()             │
│  → resolvePath() → stat() → returns RouterDirective            │
│  Type: SERVE_STATIC | SERVE_AUTOINDEX | UPLOAD_FILE |           │
│        DELETE_FILE | RUN_CGI | REDIRECT | DIRECTIVE_ERROR       │
└──────────────────────────┬──────────────────────────────────────┘
                           │  RouterDirective
                           ▼
┌─────────────────────────────────────────────────────────────────┐
│  YOUSSEF — Executor                                             │
│  serveStatic() | uploadFile() | deleteFile()                   │
│  runCgi() → fork → execve → CGI::buildEnvp() → parseCgiOutput()│
└──────────────────────────┬──────────────────────────────────────┘
                           │  HttpResponse{status, headers, body}
                           ▼
┌─────────────────────────────────────────────────────────────────┐
│  YOUSSEF — ResponseBuilder                                      │
│  assemble() → "HTTP/1.1 200 OK\r\nServer: webserv/1.0\r\n..."  │
└──────────────────────────┬──────────────────────────────────────┘
                           │  raw string in send_buffer
                           ▼
┌─────────────────────────────────────────────────────────────────┐
│  AYMAN — Server (epoll EPOLLOUT)                                │
│  epoll_wait() → EPOLLOUT → writeClient() → send()              │
│  tracks bytes_sent for partial writes                           │
└─────────────────────────────────────────────────────────────────┘
```

**Real-life analogy**: Think of a restaurant.

- **Ayman** is the front door and tables — he accepts customers (connections) and takes their order to the kitchen.
- **Mehdi** is the order-slip interpreter — he reads the handwritten slip and turns it into a structured kitchen ticket.
- **Youssef** is the kitchen + chef — he figures out what to cook (router), cooks it (executor), and plates it nicely (response builder).
- **Ayman again** is the waiter who carries the finished plate back to the table.

---

## Setup

```bash
# Build
make re

# Start server (default config)
./webserv config/eval_default.conf
# or: advanced multi-server config
./webserv config/eval_advanced.conf

# In browser: http://localhost:8080
# F12 → Network tab — keep it open for ALL tests below
```

Config files:

| File                        | Ports       | Purpose                    |
| --------------------------- | ----------- | -------------------------- |
| `config/eval_default.conf`  | 8080 + 8081 | Main eval config           |
| `config/eval_advanced.conf` | 8082 + 8083 | Virtual hosts, strict mode |

---

## Phase 1 — Ayman's Layer: Network / epoll / Connection

### WHY (Eval sheet)

> "Ask what function the group used for I/O Multiplexing."
> "The select() equivalent should check read AND write AT THE SAME TIME."
> "There should be only one select() equivalent."
> "Search for all read/recv/write/send — if errno is checked, grade is 0."

---

### T1.1 — Server starts, listens on multiple ports

**Why**: Subject §IV.3: "Define all interface:port pairs on which your server will listen."
Eval sheet: "Setup multiple servers with different ports."

**Real-life analogy**: A building with two separate entrances — one for guests (8080) and one for staff (8081). Both doors are open at the same time.

**How to test**:

```bash
# Check both ports are open
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/
curl -s -o /dev/null -w "%{http_code}" http://localhost:8081/
```

**Expected**:

```
200
200
```

**F12 check**: Open <http://localhost:8080> and <http://localhost:8081> in two tabs. Both should load a page (different content).

**Defense answer**: _"We use `epoll_create1()`. One `epoll_wait()` call monitors all listening sockets and all client sockets simultaneously. There is exactly one call — grep returns 1."_

---

### T1.2 — One `epoll_wait` — Grade 0 check

**Why**: Subject §IV.1: "only 1 poll() (or equivalent) for all I/O operations." One `epoll_wait` = a Grade 0 if violated.

**How the evaluator checks**:

```bash
grep -rn "epoll_wait" src/
# Must return exactly 1 line
```

**Expected**: Exactly one result pointing to `src/server/Server.cpp`.

---

### T1.3 — No `errno` after recv/send — Grade 0 check

**Why**: Subject §IV.1: "Checking the value of errno to adjust the server behaviour is strictly forbidden after performing a read or write operation."

**How**:

```bash
grep -n "errno" src/server/Server.cpp src/executor/Executor.cpp
# Should show zero results (or only in comments)
```

**Expected**: No `errno` usage after recv/send/read/write on sockets.

---

### T1.4 — recv/send return value checked for BOTH 0 and -1

**Why**: CLAUDE.md hard constraint + eval sheet: "check if returned value is correctly checked (checking only -1 or 0 values is not enough, both should be checked)."

**Code location**: `src/server/Server.cpp` — `readClient()` and `writeClient()`.

```cpp
// Good pattern (what we have):
ssize_t n = recv(fd, buf, BUFFER_SIZE, 0);
if (n == 0 || n == -1)   // BOTH checked
    closeClient(fd);
```

**Defense answer**: _"Both `0` (peer closed connection) and `-1` (error) trigger `closeClient()`. We never check `errno` after recv/send."_

---

### T1.5 — Keep-alive connection reuse

**Why**: HTTP/1.1 default is keep-alive. Subject: "compatible with standard web browsers." Browsers reuse connections — the server must reset state and stay in `READING_HEADERS` for the next request.

**Real-life analogy**: A phone call where you can ask multiple questions without hanging up and calling back each time.

**How to test**:

```bash
# HTTP/1.1 with multiple requests on same connection
curl -v --http1.1 -s http://localhost:8080/ http://localhost:8080/empty.html 2>&1 | grep -E "(Re-using|Connected|< HTTP)"
```

**Expected output contains**:

```
* Re-using existing connection
< HTTP/1.1 200 OK
< HTTP/1.1 200 OK
```

**F12 check**:

1. Open <http://localhost:8080>
2. F12 → Network → click on any request → Headers tab
3. Response Headers must show `Connection: keep-alive`

---

### T1.6 — Connection: close behavior

**Why**: When browser or client sends `Connection: close`, server should close after response (not keep-alive).

**How**:

```bash
curl -v -H "Connection: close" http://localhost:8080/
```

**Expected response headers include**:

```
Connection: close
```

**F12 check**: Request Header shows `Connection: close` → Response Header shows `Connection: close`.

---

### T1.7 — Graceful shutdown on Ctrl-C (SIGINT)

**Why**: Subject: "program must not crash under any circumstances." SIGPIPE must be ignored.

**How**:

```bash
./webserv config/eval_default.conf &
SERVER_PID=$!
sleep 1
kill -INT $SERVER_PID
wait $SERVER_PID
echo "Exit code: $?"
```

**Expected**: Server prints shutdown message, exits cleanly (no crash, no zombie processes).

---

### T1.8 — SIGPIPE ignored

**Why**: CLAUDE.md: "SIGPIPE is ignored at startup." If a client disconnects mid-send, `send()` returns -1 — without `SIG_IGN`, the process would terminate.

**Code location**: `src/server/Server.cpp` — `epollLoop()` first line: `signal(SIGPIPE, SIG_IGN)`.

**How the evaluator checks**:

```bash
grep -n "SIGPIPE" src/server/Server.cpp
# Should show: signal(SIGPIPE, SIG_IGN);
```

---

## Phase 2 — Mehdi's Layer: HTTP Parser

### WHY (Eval sheet)

> "For every test you should receive the appropriate status code."
> "UNKNOWN requests should not result in a crash."
> "Search for all read/recv/write/send and check return values."

---

### T2.1 — Valid GET request (happy path, 200)

**Why**: Subject: "GET, POST and DELETE requests should work." This is the baseline.

**Real-life analogy**: Walking into a library and asking for a book that exists. The librarian (parser) reads your request slip correctly and hands it to the router.

**How**:

```bash
curl -v http://localhost:8080/
```

**Expected**:

```
> GET / HTTP/1.1
> Host: localhost:8080
>
< HTTP/1.1 200 OK
< Server: webserv/1.0
< Date: <RFC 1123 date>
< Content-Length: <number>
< Content-Type: text/html
```

**F12 check**:

1. Open <http://localhost:8080>
2. F12 → Network → click on the first request → Headers tab
3. **Response Headers MUST have** (evaluator will look):
   - `Server: webserv/1.0`
   - `Date:` (RFC 1123 format: `Tue, 01 Jan 2026 12:00:00 GMT`)
   - `Content-Length:` (must match actual body size)
   - `Content-Type: text/html`

---

### T2.2 — 400 Bad Request: malformed request line

**Why**: RFC 7230 §3.1.1: request-line = method SP request-target SP HTTP-version CRLF. Any violation → 400.
Subject: "UNKNOWN requests should not result in a crash."

**Real-life analogy**: Handing the librarian a slip that says "GET/book HTTP 1.1" (missing space). They hand it back: "I can't read this."

**How**:

```bash
# Missing space between method and URI
printf "GET/index.html HTTP/1.1\r\nHost: localhost\r\n\r\n" | nc localhost 8080 | head -1

# Double space in request line
printf "GET  /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n" | nc localhost 8080 | head -1

# Trailing space
printf "GET /index.html HTTP/1.1 \r\nHost: localhost\r\n\r\n" | nc localhost 8080 | head -1

# Tab in request line (RFC 7230 §3.5: only SP, no tab in request-line)
printf "GET\t/index.html HTTP/1.1\r\nHost: localhost\r\n\r\n" | nc localhost 8080 | head -1
```

**Expected for all**: `HTTP/1.1 400 Bad Request`

---

### T2.3 — 400 Bad Request: missing Host header

**Why**: RFC 7230 §5.4: "A client MUST send a Host header field in all HTTP/1.1 request messages." Missing → 400.

**How**:

```bash
printf "GET / HTTP/1.1\r\n\r\n" | nc localhost 8080 | head -1
```

**Expected**: `HTTP/1.1 400 Bad Request`

---

### T2.4 — 400 Bad Request: space before colon in header

**Why**: RFC 7230 §3.2: no whitespace between header field name and colon.

**How**:

```bash
printf "GET / HTTP/1.1\r\nHost : localhost\r\n\r\n" | nc localhost 8080 | head -1
```

**Expected**: `HTTP/1.1 400 Bad Request`

---

### T2.5 — 411 Length Required: POST without Content-Length

**Why**: RFC 7230 §3.3: POST must have Content-Length (we don't support chunked transfer-encoding on the sending side). Without it, the server doesn't know when the body ends.

**Real-life analogy**: You tell the post office "I'm mailing a package" but don't give them the weight or size. They can't process it without knowing how much is coming.

**How**:

```bash
python3 -c "
import socket
s = socket.socket()
s.settimeout(3)
s.connect(('127.0.0.1', 8080))
s.sendall(b'POST /upload/ HTTP/1.1\r\nHost: localhost\r\n\r\n')
print(s.recv(512).split()[1].decode())
s.close()
"
```

**Expected**: `411`

**Why not use curl**: curl automatically adds `Content-Length`. Raw socket required.

---

### T2.6 — 413 Content Too Large: body exceeds max_body_size

**Why**: Subject §IV.3: "Set the maximum allowed size for client request bodies."
Eval sheet: "Limit the client body (use: curl -X POST --data ...)"

**Real-life analogy**: A hotel elevator with a 500kg weight limit. You try to pack 1000kg of luggage — alarm sounds, doors won't close.

**How**:

```bash
# Config has client_max_body_size 10m — send 11MB
python3 -c "print('x' * (11 * 1024 * 1024), end='')" > /tmp/big.txt
curl -v -X POST \
  -H "Content-Type: text/plain" \
  -H "Content-Disposition: attachment; filename=\"big.txt\"" \
  --data-binary @/tmp/big.txt \
  http://localhost:8080/upload/
```

**Expected**:

```
< HTTP/1.1 413 Content Too Large
```

**Browser test**: Go to <http://localhost:8080/upload-form.html> → click "Send 11 MB body" → result box turns red with 413.

---

### T2.7 — 414 URI Too Long

**Why**: RFC 7231 §6.5.12 — URI over 8192 bytes → 414.

**How**:

```bash
python3 -c "
import socket
s = socket.socket()
s.settimeout(3)
s.connect(('127.0.0.1', 8080))
uri = '/' + 'a' * 9000
req = 'GET {} HTTP/1.1\r\nHost: localhost\r\n\r\n'.format(uri).encode()
s.sendall(req)
print(s.recv(512).split()[1].decode())
s.close()
"
```

**Expected**: `414`

---

### T2.8 — 501 Not Implemented: unknown method

**Why**: Subject: "You need at least GET, POST, DELETE." Other methods → 501 (not 400, not 405 — those are for known methods on wrong routes).

**Real-life analogy**: You walk into a library and ask to "TELEPORT" a book. The clerk says "we don't offer that service" — not "you're in the wrong section."

**How**:

```bash
curl -v -X PUT http://localhost:8080/
curl -v -X PATCH http://localhost:8080/
curl -v -X OPTIONS http://localhost:8080/
```

**Expected for all**: `HTTP/1.1 501 Not Implemented`

**Browser test**: Go to <http://localhost:8080/method-test.html> → click "PUT /" and "PATCH /" → both show green 501 ✓

---

### T2.9 — 505 HTTP Version Not Supported

**Why**: RFC 7231 §6.6.6. We only support HTTP/1.1.

**How**:

```bash
printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc localhost 8080 | head -1
printf "GET / HTTP/2.0\r\nHost: localhost\r\n\r\n" | nc localhost 8080 | head -1
```

**Expected**: `HTTP/1.1 505 HTTP Version Not Supported`

---

### T2.10 — Upload Mechanics: Multipart vs. Binary

This test verifies the two primary ways to upload files to the server.

#### Test A: Direct Binary Upload (Recommended for APIs)

**Purpose:** Verify that the server extracts the filename from the `Content-Disposition` header and saves only the raw file content.

**Manual test:**

```bash
curl -v -X POST http://localhost:8080/upload/ \
  -H "Content-Disposition: attachment; filename=youssef_test_T2.10" \
  --data-binary "Content for T2.10 test"
```

**Expected:**

- Status `201 Created`.
- `Location` header is `/upload/youssef_test_T2.10`.
- File `www/upload/youssef_test_T2.10` contains exactly "Content for T2.10 test".

**Why it works:** Your code in `Executor::uploadFile` parses the `Content-Disposition` header to find the filename. It supports both quoted and unquoted names.

---

#### Test B: Multipart Upload (Browser Style)

**Purpose:** Understand how the server handles browser-style form uploads.

**Manual test:**

```bash
echo "multipart test content" > multipart_test.txt
curl -v -F "file=@multipart_test.txt" http://localhost:8080/upload/
```

**What happens:**

- Browser-style uploads (`-F`) wrap the file in an "envelope" with boundaries.
- Because `webserv` is a lightweight server, it doesn't parse the multipart body. It saves the **entire envelope** to a file.
- Since the filename is hidden _inside_ the body (not in the HTTP header), the server defaults to `upload_unknown`.

**Real-world Note:** For browser forms, you would typically use a **CGI script (PHP)**. PHP automatically parses these boundaries and puts the file in `$_FILES`. If you upload directly to the server's static upload path, the server preserves the raw stream.

---

**Why**: Subject §IV.3 (CGI section): "for chunked requests, your server needs to un-chunk them."

**Real-life analogy**: A book delivered one chapter at a time. The library assembles all chapters before putting it on the shelf.

**How**:

```bash
# curl sends chunked when Transfer-Encoding: chunked is forced
printf "POST /upload/ HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n" \
  | nc localhost 8080 | head -1
```

```bash
printf "POST /upload/ HTTP/1.1\r\nHost: localhost\r\nContent-Disposition: attachment; filename=my_chunked.txt\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n" | nc localhost 8080 | head -1
```

```bash
curl -X POST http://localhost:8080/upload/ \
  -H "Content-Disposition: attachment; filename=f.txt" \
  --data-binary "file content"
```

**Expected**: `HTTP/1.1 201 Created` (file uploaded with body "hello world")

---

### T2.11 — Technical Deep Dive: Transfer-Encoding usage

**1. Video Streaming (Static Files)**

- **Does it use Chunked?**: **No**.
- **Why?**: When serving a static video (like `.mp4`), the server uses `stat()` to get the exact file size from the disk. Since we know the size in advance, we send a standard `Content-Length` header. This is the most efficient way for static content.
- **Header to check (F12)**: `Content-Length: <file_size>`.

**2. 100MB POST (Large Payloads)**

- **Does it use Chunked?**: **Yes** (in the Request).
- **Why?**: When sending a massive 100MB file via `curl`, the client often uses `Transfer-Encoding: chunked` so it doesn't have to load the entire 100MB into memory to calculate the `Content-Length` before it starts sending.
- **Server Logic**: Our `HttpParser::parseBody` detects the `Transfer-Encoding: chunked` header and uses an **unchunking logic** to strip the chunk sizes and write only the raw data into the temp file. This allows the server to process the upload "on the fly."

**How to verify**:

1. **Create a 100MB file**: `head -c 100M </dev/urandom > 100mb.bin`
2. **Send with Chunked Encoding**:
   `curl -v -X POST -H "Transfer-Encoding: chunked" --data-binary @100mb.bin http://localhost:8080/upload/`
3. **Check curl output**: Ensure you see `> Transfer-Encoding: chunked`.
4. **Compare MD5 hashes**:
   `md5sum 100mb.bin`
   `md5sum ./www/site1/upload/100mb.bin`
   (If hashes match, the server un-chunked the data perfectly!)

**3. Browser vs. Curl: The Mental Model**

- **Browser (Content-Length)**: The browser is like a **Post Office**. It weighs the entire package (file), writes the weight on the label (`Content-Length`), and then sends it.
- **Curl (Chunked)**: Curl can act like a **Conveyor Belt**. It starts moving data immediately in small chunks without weighing the whole thing first.

**How to verify in Browser (F12)**:

1. Open <http://localhost:8080/upload-form.html>.
2. Open **F12 → Network tab**.
3. Upload any file.
4. Click the request row in the list.
5. In **Headers → Request Headers**, find `Content-Length`.
   - _Note_: Browsers rarely use chunked for uploads. Your server's ability to handle the `curl` chunked test proves it is more robust than a standard browser!

**4. The "Missing" Response Chunking (Important Defense Tip)**

- **Does the server send chunked responses?**: **No**. It uses `Content-Length`.
- **Why?**: The 42 subject only requires un-chunking **incoming** requests (Subject §IV.3). For responses, `Content-Length` is the standard for static files because the server already knows the size from the disk. It is 100% RFC compliant and more efficient for the browser.
- **Defense Answer**: _"Our server supports incoming chunked requests (which we un-chunk), but it sends back standard `Content-Length` responses. This is optimal for static web content as it avoids the overhead of chunking when the file size is already known."_

**How to verify in Browser (F12)**:

1. Refresh <http://localhost:8080>.
2. Click the request for `localhost`.
3. In **Headers → Response Headers**, you will see `Content-Length: <size>`.
4. You will **not** see `Transfer-Encoding: chunked`.

**5. Buffering vs. Blocking (The epoll Secret)**

- **Does buffering 100MB block other clients?**: **No**.
- **Why?**: Because the server uses **Non-Blocking I/O**. It reads a small piece from Client A, saves it to the temp file, then immediately calls `epoll_wait()` again. If Client B wants to load a small HTML page, the server handles B's request _between_ the chunks of Client A's 100MB upload.
- **Defense Answer**: _"Our server is fully asynchronous. It interleaves reads from multiple clients, meaning a large 100MB upload from one person will never stop another person from browsing the site."_

**6. Multi-Client Stress Test (50MB x 3)**
**How to verify concurrency**:

1. Create a 50MB file: `head -c 50M </dev/urandom > 50mb.bin`
2. Run 3 uploads in parallel:

   ```bash
   curl -X POST -H 'Content-Disposition: attachment; filename="d.bin"' --data-binary @50mb.bin http://localhost:8080/upload/ & \
   curl -X POST -H 'Content-Disposition: attachment; filename="e.bin"' --data-binary @50mb.bin http://localhost:8080/upload/ & \
   curl -X POST -H 'Content-Disposition: attachment; filename="f.bin"' --data-binary @50mb.bin http://localhost:8080/upload/ & \
   wait
   ```

3. **Verify**: Check `ls -lh ./www/site1/upload/`. You should see `d.bin`, `e.bin`, and `f.bin` all at 50MB.

4. **The Ultimate Stress Test (Chunked 50MB)**:
   **Why**: Prove your parser can handle a massive file WITHOUT a `Content-Length` header (streaming).

   ```bash
   curl -v -X POST http://localhost:8080/upload/ \
     -H "Transfer-Encoding: chunked" \
     -H 'Content-Disposition: attachment; filename="chunked_50mb.bin"' \
     --data-binary @50mb.bin
   ```

   **Verify**: `ls -lh ./www/site1/upload/chunked_50mb.bin` should be exactly 50MB.

---

## Phase 3 — Youssef's Layer: Router

### WHY (Eval sheet)

> "Setup routes in a server to different directories."
> "Setup a default file to search for if you ask for a directory."
> "Setup a list of methods accepted for a certain route."

---

### T3.1 — GET static file → 200

**Why**: Subject: "serve a fully static website."

**Real-life analogy**: Asking for a specific book by its shelf number. The router looks up the shelf (location match), verifies the book exists (stat()), returns it (serveStatic).

**How**:

```bash
curl -v http://localhost:8080/empty.html
curl -v http://localhost:8080/static/style.css
```

**Expected**:

```
< HTTP/1.1 200 OK
< Content-Type: text/html       ← for .html
< Content-Type: text/css        ← for .css
< Content-Length: <correct size>
```

**F12 check**: Response Headers tab → `Content-Type` must match file extension.

---

### T3.2 — 404 Not Found

**Why**: RFC 7231 §6.5.4. File doesn't exist on disk.

**Real-life analogy**: Asking for a book that's not in the catalog at all.

**How**:

```bash
curl -v http://localhost:8080/doesnotexist.html
```

**Expected**:

```
< HTTP/1.1 404 Not Found
```

**Browser test**: Go to <http://localhost:8080/doesnotexist.html> → custom 404 page should load (from `./www/errors/404.html`).

**F12 check**: Status code = 404. Response body = our custom error page HTML.

---

### T3.3 — 403 Forbidden

**Why**: RFC 7231 §6.5.3. File exists but server can't read it.

**How**:

```bash
# Create a file with no read permissions, test
touch /tmp/secret.txt && chmod 000 /tmp/secret.txt
# (This won't work via webserv — needs a file inside the served directory)
# Better: ask evaluator to temporarily chmod 000 a file in ./www/site1/
```

**Alternative test with curl**:

```bash
# If there's a file we know has bad permissions:
# curl -v http://localhost:8080/<protected_file>
# Expected: HTTP/1.1 403 Forbidden
```

**Defense answer**: _"Router checks `access(F_OK)` for existence (404) then `access(R_OK)` for permission (403). `errno` is never checked — only the return value of `access()`."_

---

### T3.4 — 301 Redirect

**Why**: Subject §IV.3: "HTTP redirection." Eval sheet: "Try a redirected URL."

**Real-life analogy**: You walk to the old library address — a sign on the door says "We moved! New address: 42 Main Street." Your GPS (browser) automatically takes you there.

**Config** (`eval_default.conf`):

```
location /old/ {
    methods GET POST DELETE;
    return 301 /;
}
```

**How**:

```bash
curl -v http://localhost:8080/old/
# Without -L: shows 301 response
# With -L: follows redirect to /
```

**Expected (without -L)**:

```
< HTTP/1.1 301 Moved Permanently
< Location: /
< Content-Length: <number>
```

**F12 check** (with Preserve Log checked):

1. Open Network tab → check "Preserve log"
2. Navigate to <http://localhost:8080/old/>
3. See TWO entries: first `old/` shows 301, then `/` shows 200

---

### T3.5 — 405 Method Not Allowed

**Why**: Subject §IV.3: "List of accepted HTTP methods for the route." Config for `/` only allows GET.

**Real-life analogy**: The reference section of a library — you can READ books there (GET) but you cannot RETURN books (DELETE) or leave your own books (POST). Wrong action → politely rejected.

**How**:

```bash
curl -v -X DELETE http://localhost:8080/
curl -v -X POST http://localhost:8080/ -d "test"
```

**Expected**:

```
< HTTP/1.1 405 Method Not Allowed
```

**Browser test**: Go to <http://localhost:8080/method-test.html> → click "DELETE /" and "POST /" → both show green 405 ✓

---

### T3.6 — Path traversal blocked → 400

**Why**: RFC 7235 / security. `/../` in URI would let attackers escape the web root and read `/etc/passwd`.

**Real-life analogy**: Trying to walk out of the library's section by going "up" through a door that's supposed to be staff-only. Security blocks it immediately.

**How**:

```bash
# Force curl to send the raw path without normalizing
curl --path-as-is -v "http://localhost:8080/../etc/passwd"
# Server receives /../etc/passwd → hasPathTraversal → 400 ✓

curl --path-as-is -v "http://localhost:8080/%2E%2E/etc/passwd"
# Server receives /%2E%2E/etc/passwd → hasPathTraversal → 400 ✓

curl --path-as-is -v "http://localhost:8080/browse/../../../etc/passwd"
# Server receives /browse/../../../etc/passwd → hasPathTraversal → 400 ✓
```

**Expected**: `HTTP/1.1 400 Bad Request` for all.

---

### T3.7 — Directory listing (autoindex)

**Why**: Subject §IV.3: "Enabling or disabling directory listing."

**Real-life analogy**: Asking for "the science section" instead of a specific book — the library gives you a table of contents for that section.

**How**:

```bash
curl -v http://localhost:8080/browse/
```

**Expected**:

```
< HTTP/1.1 200 OK
< Content-Type: text/html
```

Body contains an HTML table with file names.

**Browser test**: Go to <http://localhost:8080/browse/> → should see HTML table listing with file names, sizes, and dates.

**F12 check**: Response body contains `<table>` — the evaluator specifically looks for this.

---

### T3.8 — Index file served for directory request

**Why**: Subject §IV.3: "Default file to serve when the requested resource is a directory."

**How**:

```bash
curl -v http://localhost:8080/
# Should serve ./www/site1/index.html (the dashboard)
```

**Expected**:

```
< HTTP/1.1 200 OK
```

Body is the `index.html` dashboard page (not a directory listing).

---

### T3.9 — Server-name / virtual host routing

**Why**: Eval sheet: "Setup multiple servers with different hostnames (use something like: curl --resolve example.com:80:127.0.0.1 <http://example.com/>)."

**Real-life analogy**: A corporate phone system. You call the main number (IP/Port), but the "extension" (Host header) determines if you reach Sales or Tech Support. Each has different rules and staff.

**How (Standard Header style)**:

```bash
# Route to port 8081 with site2.local server_name
curl -v -H "Host: site2.local" http://localhost:8081/
```

**How (Ultimate Virtual Host Proof)**:
Use `eval_advanced.conf` where Site A and Site B share port **8082**.

1. **Site A (Strict)**: Only allows GET.
2. **Site B (Flexible)**: Allows POST/Upload.

```bash
# Test Site A - Should return 405 for POST
curl -v -H "Host: site-a.local" -X POST http://localhost:8082/

# Test Site B - Should return 201 for POST
curl -v -H "Host: site-b.local" -X POST -d "data" http://localhost:8082/upload/
```

**How (Browser style)**:

1. **Map the names**: Since these names aren't real, you must edit your `/etc/hosts` file:

   ```bash
   # Run this once:
   sudo sh -c 'echo "127.0.0.1 site-a.local site-b.local" >> /etc/hosts'
   ```

2. **Navigate**:
   - Open browser to `http://site-a.local:8082/`
   - Open browser to `http://site-b.local:8082/`
3. **The Proof**: Even though the URL changes, you are still hitting the same IP and Port. The server uses the domain in the URL bar to decide which site to show.

**Expected**:

- Site A returns `405 Method Not Allowed` for any POST.
- Site B returns `201 Created` for POST to `/upload/`.
- **Conclusion**: Even though they share the same port, the server uses the `Host` header to apply completely different security rules.

> [!NOTE]
> **Pro Note: Why `curl` works instantly but the Browser needs `/etc/hosts`?**
>
> **curl** lets you "lie" about the Host. When you run `curl -H "Host: site-a.local" http://localhost:8082/`, curl connects to the machine at `127.0.0.1` but manually writes `Host: site-a.local` in the request. Your server reads this, finds the match, and works.
>
> **Browsers** do not let you lie. If you type `http://localhost:8082/` in the URL bar, the browser _automatically_ sets the header to `Host: localhost:8082`. Since your config expects `site-a.local`, it won't match.
>
> **The Fix**: By adding `site-a.local` to `/etc/hosts`, you can type `http://site-a.local:8082/` in the browser. The browser now thinks this is a real domain, connects to `127.0.0.1`, and sends the correct `Host: site-a.local` automatically.
>
> ### **How the "Real World" does it?**
>
> 1. **Global DNS**: You pay for a domain (e.g., `google.com`). A global server tells the browser exactly which IP to visit.
> 2. **nip.io**: A "magic" domain that always points to your local machine. No setup needed.
>    - _Example_: `site-a.127.0.0.1.nip.io`
> 3. **Ngrok**: Creates a public tunnel (e.g., `https://xyz.ngrok.app`) that points to your local port.
> 4. **Docker/K8s**: They run internal DNS servers so containers can talk to each other using names like `db.service` or `api.v1`.



to test DNS without sudo permissions  ; this is like the host is the site2 for same port 
```bash
curl --resolve "site2.local:8081:127.0.0.1" http://site2.local:8081/
```

---

## Phase 4 — Youssef's Layer: Executor (Upload / Delete)

### WHY (Eval sheet)

> "GET, POST and DELETE requests should work."
> "Upload some file to the server and get it back."

---

### T4.1 — File upload: POST → 201 Created

**Why**: Subject: "Clients must be able to upload files." This is mandatory.

**Real-life analogy**: Dropping off a book donation at the library. The librarian stamps it "received" and puts it in the collection (upload directory). You get a receipt (201 + Location header).

**How**:

```bash
# Upload a text file
curl -v -X POST \
  -H "Content-Disposition: attachment; filename=\"test.txt\"" \
  -H "Content-Type: text/plain" \
  -d "Hello from curl upload test!" \
  http://localhost:8080/upload/
```

**Expected**:

```
< HTTP/1.1 201 Created
< Location: /upload/test.txt
< Content-Type: text/html
```

**Verify the file was saved**:

```bash
curl http://localhost:8080/upload/test.txt
# Expected: Hello from curl upload test!
```

**Browser test**: <http://localhost:8080/upload-form.html> → fill filename + body → click POST → green 201 → go to /upload/ and see the file in listing.

---

### T4.2 — File delete: DELETE → 204 No Content

**Why**: Subject: "DELETE requests should work." 204 = success with no body.

**Real-life analogy**: Returning a book to the library. It disappears from the shelf. No response body needed — the absence of the book IS the confirmation.

**How**:

```bash
# First create the file (from T4.1 above — test.txt must exist)
curl -v -X DELETE http://localhost:8080/upload/test.txt
```

**Expected**:

```
< HTTP/1.1 204 No Content
< Content-Length: 0
```

**Verify deletion**:

```bash
curl -v http://localhost:8080/upload/test.txt
# Expected: HTTP/1.1 404 Not Found
```

**Browser test**: <http://localhost:8080/delete-form.html> → Step 1 Create → Step 2 DELETE → green 204 → Step 3 DELETE missing → red 404.

---

### T4.3 — Delete nonexistent file → 404

**Why**: RFC 7231: DELETE on a non-existent resource → 404.

**How**:

```bash
curl -v -X DELETE http://localhost:8080/upload/ghost_file_that_does_not_exist.txt
```

**Expected**: `HTTP/1.1 404 Not Found`

---

### T4.4 — DELETE on GET-only route → 405

**Why**: Config has `location /` with `methods GET` only. DELETE hits `/` → 405.

**How**:

```bash
curl -v -X DELETE http://localhost:8080/
```

**Expected**: `HTTP/1.1 405 Method Not Allowed`

---

## Phase 5 — Youssef's Layer: CGI

### WHY (Eval sheet)

> "Check CGI: The server is working fine using a CGI."
> "CGI should be run in the correct directory for relative path file access."
> "Test the CGI with GET and POST methods."
> "Test with files containing errors to see if error handling works."

---

### T5.1 — PHP CGI: GET with query string → 200

**Why**: Subject §IV.3: "Execution of CGI, based on file extension." PHP CGI GET must pass `QUERY_STRING` env var.

**Real-life analogy**: Asking the reference desk for a book AND giving them a search query ("author=Knuth"). They run a search program and hand back results.

**Pipeline path**: Request → Parser (reads `?name=42&city=paris`) → Router (matches `.php` extension → `RUN_CGI`) → Executor (fork+execve php-cgi) → CGI::buildEnvp sets `QUERY_STRING=name=42&city=paris` → PHP reads `$_GET` → outputs HTML → parseCgiOutput → ResponseBuilder → send.

**How**:

```bash
curl -v "http://localhost:8080/cgi-bin/hello.php?name=42&city=paris"
```

**Expected**:

```
< HTTP/1.1 200 OK
< Content-Type: text/html
```

Body contains a table showing `REQUEST_METHOD=GET`, `QUERY_STRING=name=42&city=paris`.

**F12 check**: Request URL shows `?name=42&city=paris`. Response body shows the PHP env table.

**Browser test**: <http://localhost:8080/cgi-form.html> → edit query string → click "Send GET" → iframe loads with PHP table showing env vars.

---

### T5.2 — PHP CGI: POST with body → 200

**Why**: RFC 3875 §4.1: CGI must receive POST body via `stdin`. `CONTENT_LENGTH` env var tells the script how many bytes to read.

**Real-life analogy**: Submitting a form with a cover letter to an office. The receptionist (server) passes the letter (body) to the clerk (PHP) via the mail slot (pipe/stdin). The clerk reads `$_POST` and processes it.

**How**:

```bash
curl -v -X POST \
  -H "Content-Type: application/x-www-form-urlencoded" \
  -d "username=mehdi&password=42school" \
  http://localhost:8080/cgi-bin/hello.php
```

**Expected**:

```
< HTTP/1.1 200 OK
```

Body shows `REQUEST_METHOD=POST` and the POST body echoed.

**F12 check**: Request shows Method=POST, Payload = `username=mehdi&password=42school`. Response body shows both fields.

**CGI env vars to verify** (visible in PHP table):

| Var              | Expected Value                      |
| ---------------- | ----------------------------------- |
| `REQUEST_METHOD` | `POST`                              |
| `CONTENT_TYPE`   | `application/x-www-form-urlencoded` |
| `CONTENT_LENGTH` | `32` (length of body)               |
| `HTTP_HOST`      | `localhost:8080`                    |

---

### T5.3 — Python CGI: GET and POST → 200

**Why**: Subject §VI (bonus): "Handle multiple CGI types." Python is the second CGI.

**Pipeline note**: The config for `/cgi-bin/py/` uses `cgi_binary /usr/bin/python3` and `cgi_ext .py`. Same code path as PHP but different binary.

**How**:

```bash
curl -v "http://localhost:8080/cgi-bin/hello.py?lang=python&version=3"

curl -v -X POST \
  -H "Content-Type: application/x-www-form-urlencoded" \
  -d "data=hello_from_python&user=mehdi" \
  http://localhost:8080/cgi-bin/hello.py
```

**Expected**: `HTTP/1.1 200 OK` for both.

**Browser test**: <http://localhost:8080/cgi-form-py.html> → GET and POST tabs.

---

### T5.4 — CGI crash → 502 Bad Gateway

**Why**: Subject §IV.3: "use a script containing an error; if error handling works properly." A script that exits non-zero or outputs garbage → 502.

**Real-life analogy**: The reference desk's search program crashes in the middle of processing your request. The librarian says "Sorry, our system had a problem" (502) — not the server's fault, but the CGI's fault.

**How**:

```bash
curl -v http://localhost:8080/cgi-bin/crash.php
```

**Expected**:

```
< HTTP/1.1 502 Bad Gateway
```

**What happens internally**:

1. `runCgi()` forks and runs `crash.php`
2. PHP script calls `exit(1)` (non-zero)
3. `waitpid()` returns; `WEXITSTATUS(status) != 0` is true
4. → `buildCgiError(502)` returned

**Browser test**: <http://localhost:8080/cgi-form.html> → click "Hit crash.php" → red 502 ✓

---

### T5.5 — CGI timeout → 504 Gateway Timeout (~5 seconds)

**Why**: Subject: "you are free to use a script containing an infinite loop." Server must kill it and respond. Eval sheet: "Check CGI — check that everything is working properly."

**Real-life analogy**: You submit a research request to a slow clerk who starts thinking and never stops. After 5 minutes (our 5 seconds), the librarian interrupts and says "Sorry, request took too long" (504).

**How**:

```bash
time curl -v http://localhost:8080/cgi-bin/infinite.php
```

**Expected**:

```
< HTTP/1.1 504 Gateway Timeout
real    0m5.xxx s    ← approximately 5 seconds
```

**What happens internally**:

1. `runCgi()` forks and runs `infinite.php` (infinite loop)
2. `usleep(1000)` loop + `time(NULL) - start > CGI_TIMEOUT_SEC` check
3. After 5 seconds: `kill(pid, SIGTERM)` → `kill(pid, SIGKILL)` → `waitpid()`
4. → `buildCgiError(504)` returned

**Browser test**: <http://localhost:8080/cgi-form.html> → click "Hit infinite.php" → waits ~5s → red 504 ✓ with elapsed time shown.

---

### T5.6 — CGI runs in correct directory (relative path access)

**Why**: Subject §IV.3: "The CGI should be run in the correct directory for relative path file access."

**How**:

```bash
# hello.py and hello.php both reference php://stdin or os.environ
# but if they referenced a relative file, it must resolve from their own directory.
# Verify: SCRIPT_FILENAME must be an absolute path
curl -s "http://localhost:8080/cgi-bin/hello.php?show=env" | grep -i "SCRIPT_FILENAME"
```

**Expected**: `SCRIPT_FILENAME` shows the absolute path (e.g., `/home/user/.../cgi-bin/hello.php`), not a relative path.

**Code location**: `src/executor/Executor.cpp` line ~251-258:

```cpp
// Child process does chdir(dir) and sets argv[1] = filename only
string dir  = d.resolved_path.substr(0, last_slash);
chdir(dir.c_str());     // ← correct working directory
argv[1] = file.c_str(); // ← relative name for execve
```

**Defense answer**: _"After fork(), the child does `chdir()` to the directory containing the CGI script before calling `execve()`. This means any relative file access inside the script resolves correctly."_

---

### T5.7 — Cookie / Session test (Bonus)

**Why**: Subject §VI: "Support cookies and session management (provide simple examples)." Bonus only if mandatory is fully done.

**Real-life analogy**: A library membership card. First visit: librarian creates your card and hands it to you (`Set-Cookie`). Every subsequent visit: you show your card at the door (`Cookie` header). The system recognizes you.

**How**:

```bash
# Step 1: Set a cookie (server sends Set-Cookie header)
curl -v "http://localhost:8080/cgi-bin/session.php?action=set&user=mehdi" \
  -c /tmp/cookies.txt

# The response will include:
# Set-Cookie: session_id=<token>; Path=/
# Set-Cookie: username=mehdi; Path=/

# Step 2: Read cookies back (browser/curl sends Cookie header)
curl -v "http://localhost:8080/cgi-bin/session.php?action=show" \
  -b /tmp/cookies.txt
```

**Expected Step 1 response headers**:

```
< Set-Cookie: session_id=<md5hash>; Path=/
< Set-Cookie: username=mehdi; Path=/
```

**Expected Step 2 response body**: HTML table showing both cookies.

**F12 check** (browser):

1. Open <http://localhost:8080/cookies.html>
2. F12 → Application tab → Cookies → localhost
3. Click "Set Cookie via CGI" → cookies appear in Application tab
4. F12 → Network → click the request → Response Headers → shows `Set-Cookie:`

---

## Phase 6 — Youssef's Layer: ResponseBuilder / Headers

### WHY (Eval sheet)

> "Look at the request header and response header."
> "HTTP response status codes must be accurate."

---

### T6.1 — Mandatory response headers always present

**Why**: Subject: "Your HTTP response status codes must be accurate."
Eval sheet: evaluator looks at response headers via browser F12 or curl -v.

**How**:

```bash
curl -v http://localhost:8080/ 2>&1 | grep "^<"
```

**Expected — every response must include**:

```
< HTTP/1.1 200 OK                        ← status line
< Server: webserv/1.0                    ← server banner
< Date: Thu, 01 May 2025 12:00:00 GMT    ← RFC 1123 format
< Content-Length: 1234                   ← always present, correct value
< Content-Type: text/html                ← matches file
< Connection: keep-alive                 ← or close
```

**F12 check**: F12 → Network → click any request → Response Headers tab. Evaluator will verify all 5 headers above are present.

---

### T6.2 — Custom error pages

**Why**: Subject §IV.3: "Your server must have default error pages if none are provided." Config provides custom ones.

**How**:

```bash
curl -v http://localhost:8080/doesnotexist
curl -v -X DELETE http://localhost:8080/   # 405
```

**Expected**: Both return custom HTML (from `./www/errors/404.html` and `./www/errors/405.html`), not generic fallback.

**F12 check**: Response body should be our dark-themed custom error page, not `<html><body><h1>404 Not Found</h1></body></html>`.

---

### T6.3 — Content-Type matches file extension

**Why**: RFC 7231 §3.1.1.5. MIME type tells the browser how to render the file.

**How**:

```bash
curl -v http://localhost:8080/static/style.css 2>&1 | grep "Content-Type"
curl -v http://localhost:8080/ 2>&1 | grep "Content-Type"
```

**Expected**:

```
Content-Type: text/css     ← for .css
Content-Type: text/html    ← for .html
```

---

### T6.4 — Status line is HTTP/1.1

**Why**: Eval sheet: "Status line must be HTTP/1.1."

**How**:

```bash
curl -v http://localhost:8080/ 2>&1 | head -5
```

**Expected first line of response**: `HTTP/1.1 200 OK` — never `HTTP/1.0`.

---

## Phase 7 — Multi-Server / Multi-Port

### WHY (Eval sheet)

> "Setup multiple ports and use different websites."
> "Try to setup the same port multiple times. It should not work."
> "Launch multiple servers at the same time with different configurations but with common ports."

---

### T7.1 — Site 1 on port 8080, Site 2 on port 8081

**Config** (`eval_default.conf`):

```
server { listen 8080; root ./www/site1; ... }
server { listen 8081; root ./www/site2; ... }
```

**How**:

```bash
curl -s -o /dev/null -w "8080: %{http_code}\n" http://localhost:8080/
curl -s -o /dev/null -w "8081: %{http_code}\n" http://localhost:8081/
```

**Expected**:

```
8080: 200
8081: 200
```

**Browser test**: <http://localhost:8080> shows the eval dashboard; <http://localhost:8081> shows site2 content. They look different.

---

### T7.2 — Site 2 has smaller body limit (1MB)

**Config** (`eval_default.conf`): `client_max_body_size 1m` on server 8081.

**How**:

```bash
python3 -c "print('x' * (2 * 1024 * 1024), end='')" > /tmp/big2.txt
curl -v -X POST \
  -H "Content-Type: text/plain" \
  --data-binary @/tmp/big2.txt \
  http://localhost:8081/
```

**Expected**: `HTTP/1.1 413 Content Too Large` (2MB > 1MB limit on site2).

---

### T7.3 — Same port twice should fail or be handled

**Why**: Eval sheet: "try to setup the same port multiple times. It should not work."

**Create a test config** (`config/eval_dupport.conf`):

```
server { listen 8080; server_name first.local; root ./www/site1; location / { methods GET; } }
server { listen 8080; server_name second.local; root ./www/site2; location / { methods GET; } }
```

**How**:

```bash
./webserv config/eval_dupport.conf
```

**Expected behavior**: Server prints an error about duplicate port (`bind() failed: Address already in use`) and either exits or serves only the first config. It must **not crash with a segfault**.

**Defense answer**: _"The second `bind()` call on the same port returns -1 (EADDRINUSE) and we throw a runtime_error — the server exits with an error message rather than silently failing or crashing."_

---

### T7.4 — curl --resolve virtual host test

**Why**: Eval sheet: "Setup multiple servers with different hostnames (use something like: curl --resolve example.com:80:127.0.0.1 <http://example.com/>)."

**Config** (`config/eval_advanced.conf`): Two servers on ports 8082 and 8083 with different `server_name`.

**How**:

```bash
# Resolve site-a.local to 127.0.0.1:8082
curl --resolve "site-a.local:8082:127.0.0.1" http://site-a.local:8082/

# Resolve site-b.local to 127.0.0.1:8083
curl --resolve "site-b.local:8083:127.0.0.1" http://site-b.local:8083/
```

**Expected**: Each returns the content for its respective server config.

---

## Phase 8 — Stress & Memory Testing

### WHY (Eval sheet)

> "Availability should be above 99.5% for a simple GET with siege -b."
> "Verify there is no memory leak (Monitor the process memory usage)."
> "Check if there is no hanging connection."
> "You should be able to use siege indefinitely without restarting the server."

---

### T8.1 — Siege availability ≥ 99.5%

**Real-life analogy**: Opening day of a popular library. 10 people arrive simultaneously every second for 30 seconds. The library must serve all of them without turning anyone away more than 0.5% of the time.

**How**:

```bash
# Install siege (Linux)
apt-get install siege   # or: brew install siege (macOS)

# Run 30 second benchmark at concurrency 10
siege -b -c 10 -t 30S http://localhost:8080/

# Or use Makefile target:
make siege-test
```

**Expected output** (key lines):

```
Availability:         99.xx %    ← must be ≥ 99.5
Failed transactions:     0        ← ideally 0
```

**If availability < 99.5%**: check for:

- CGI calls blocking the event loop (see TOBEFIXED BUG-3)
- Server not handling partial sends correctly
- Missing EPOLLERR/EPOLLHUP handling

---

### T8.2 — No memory growth under load

**How**:

```bash
# Terminal 1: watch memory
watch -n 1 "ps aux | grep webserv | grep -v grep"

# Terminal 2: run siege
siege -b -c 10 -t 60S http://localhost:8080/
```

**Expected**: RSS (resident set size) column stays roughly flat. Should NOT grow continuously.

---

### T8.3 — Valgrind memory leak check

**How**:

```bash
make valgrind
# or manually:
valgrind --leak-check=full --track-fds=yes ./webserv config/eval_default.conf &
curl http://localhost:8080/
curl http://localhost:8080/cgi-bin/hello.php
kill %1
```

**Expected**:

```
LEAK SUMMARY: definitely lost: 0 bytes
              indirectly lost: 0 bytes
FILE DESCRIPTORS: 3 open at exit (stdin/stdout/stderr only)
```

---

### T8.4 — No hanging connections

**How**:

```bash
# Start server, run some requests, check open file descriptors
./webserv config/eval_default.conf &
SERVER_PID=$!

for i in $(seq 1 20); do
  curl -s http://localhost:8080/ > /dev/null
done

# Check how many FDs are open
ls -la /proc/$SERVER_PID/fd | wc -l

# Run more requests, check again — should not grow
for i in $(seq 1 100); do
  curl -s http://localhost:8080/ > /dev/null &
done
wait
ls -la /proc/$SERVER_PID/fd | wc -l
```

**Expected**: FD count does NOT grow after each wave of requests.

---

## Phase 9 — F12 DevTools Checklist (Evaluator's View)

Open the browser, navigate to <http://localhost:8080>, and walk the evaluator through these:

### Step-by-step F12 walkthrough

1. **Open DevTools**: Press F12 → click **Network** tab
2. **Make a GET request**: Click any link on the dashboard
3. **Click the request row** to inspect it

**Response Headers panel — must show**:

```
Server: webserv/1.0
Date: <RFC 1123 format — e.g., "Thu, 01 May 2026 12:00:00 GMT">
Content-Length: <number matching body>
Content-Type: text/html; charset=...
Connection: keep-alive
```

**Status Line** (top of Headers panel):

```
HTTP/1.1 200 OK
```

**Request Headers panel — verify browser sends**:

```
Host: localhost:8080
Connection: keep-alive
Accept: text/html,...
```

### Network tab sequence for redirect test

1. Check **"Preserve log"** checkbox
2. Navigate to <http://localhost:8080/old/>
3. See two rows: first `old/` (301), then `/` (200)
4. Click the 301 row → Response Headers shows `Location: /`

### Application tab for cookies test

1. Open <http://localhost:8080/cookies.html>
2. Click "Set Cookie via CGI"
3. Switch to **Application** tab → **Storage** → **Cookies** → localhost
4. Should see `session_id` and `username` entries with correct expiry

---

## Phase 10 — Eval Defense Q&A

These are the exact questions the evaluator will ask. Know them cold.

**Q: What function did you use for I/O multiplexing?**
A: _`epoll` — specifically `epoll_create1()`, `epoll_ctl()`, `epoll_wait()`. There is exactly one call to `epoll_wait()` in the entire codebase. Grep shows it at line 94 of `src/server/Server.cpp`._

**Q: How does your epoll handle both reading and writing at the same time?**
A: _epoll monitors all client FDs for `EPOLLIN` (data to read) or `EPOLLOUT` (ready to write). When a client has a complete request, we `epoll_ctl(EPOLL_CTL_MOD, EPOLLOUT)` to switch to write mode. One `epoll_wait()` call checks all FDs simultaneously._

**Q: Show me where you check errno after recv/send.**
A: _We don't. We only check the return value: `n == 0 || n == -1` → `closeClient()`. Line 156 of `Server.cpp`._

**Q: Can you have one read or write per client per epoll_wait()?**
A: _Yes. Each `epoll_wait()` iteration processes one event per FD. `readClient()` reads one buffer worth of data. `writeClient()` sends one chunk. We call them once per event, not in a loop._

**Q: How do you handle partial sends?**
A: _`send_buffer` holds the full response. `bytes_sent` tracks the offset. Each `EPOLLOUT` event: `send()` from `ptr + bytes_sent`, advance `bytes_sent` by return value. Done when `bytes_sent >= send_buffer.size()`._

---

## Quick Reference — All curl Commands

```bash
# ── BASIC ───────────────────────────────────────────────────────
curl http://localhost:8080/                            # 200 index
curl http://localhost:8080/doesnotexist.html           # 404
curl -X DELETE http://localhost:8080/                  # 405
curl -X PUT http://localhost:8080/                     # 501
curl -H "Host: site2.local" http://localhost:8081/     # 200 site2

# ── PARSER ERRORS ───────────────────────────────────────────────
printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc localhost 8080 | head -1
# → HTTP/1.1 505 HTTP Version Not Supported

printf "GET / HTTP/1.1\r\n\r\n" | nc localhost 8080 | head -1
# → HTTP/1.1 400 Bad Request (no Host header)

printf "POST /upload/ HTTP/1.1\r\nHost: localhost\r\n\r\n" | nc localhost 8080 | head -1
# → HTTP/1.1 411 Length Required

# ── UPLOAD & DELETE ─────────────────────────────────────────────
curl -X POST -H "Content-Disposition: attachment; filename=\"test.txt\"" \
  -H "Content-Type: text/plain" -d "hello" http://localhost:8080/upload/
# → 201 Created

curl -X DELETE http://localhost:8080/upload/test.txt   # 204
curl -X DELETE http://localhost:8080/upload/ghost.txt  # 404

# ── CGI ─────────────────────────────────────────────────────────
curl "http://localhost:8080/cgi-bin/hello.php?name=42"           # 200
curl -X POST -H "Content-Type: application/x-www-form-urlencoded" \
  -d "key=value" http://localhost:8080/cgi-bin/hello.php          # 200
curl "http://localhost:8080/cgi-bin/hello.py?lang=py"             # 200
curl http://localhost:8080/cgi-bin/crash.php                      # 502
time curl http://localhost:8080/cgi-bin/infinite.php              # 504 in ~5s

# ── BODY SIZE ───────────────────────────────────────────────────
python3 -c "print('x' * 11534336, end='')" | \
  curl -X POST -H "Content-Type: text/plain" \
  --data-binary @- http://localhost:8080/upload/
# → 413 Content Too Large

# ── REDIRECT ────────────────────────────────────────────────────
curl -v http://localhost:8080/old/                     # 301 + Location: /
curl -L http://localhost:8080/old/                     # follows → 200

# ── PATH TRAVERSAL ──────────────────────────────────────────────
curl "http://localhost:8080/../etc/passwd"             # 400
curl "http://localhost:8080/%2E%2E/etc/passwd"         # 400

# ── COOKIES ─────────────────────────────────────────────────────
curl -c /tmp/jar.txt "http://localhost:8080/cgi-bin/session.php?action=set&user=mehdi"
curl -b /tmp/jar.txt "http://localhost:8080/cgi-bin/session.php?action=show"
curl -b /tmp/jar.txt "http://localhost:8080/cgi-bin/session.php?action=clear"

# ── STRESS ──────────────────────────────────────────────────────
siege -b -c 10 -t 30S http://localhost:8080/
```

---

---

## Phase 11 — Official 42 CGI Binary Test (.bla)

### WHY (Subject & Tester)

> "The official tester will use a specific `cgi_tester` binary to check your CGI implementation, specifically for POST requests with large bodies and the `.bla` extension."

**Pipeline path**: `curl POST /directory/youpi.bla` → Router matches `.bla` → Executor runs `./tests/cgi_tester` → Binary reads stdin → Outputs response.

**How to test**:

1. Start server with the tester config:

   ```bash
   ./webserv config/tester.conf
   ```

2. Run a POST request against the `.bla` script:

   ```bash
   curl -v -X POST -d "Hello 42 CGI" http://localhost:8080/directory/youpi.bla
   ```

**Expected**:

- Status `200 OK`.
- The response body should contain the data you sent (`Hello 42 CGI`).

---

### ⚠️ Phase 11.1 — Why the Official 42 Tester is "Incorrect" (RFC vs Tester)

During your defense, an evaluator might ask why your router is so complex. You must explain that the **Official 42 Tester violates standard HTTP RFCs** to test specific edge cases.

1. **The 404 vs 200 Conflict (RFC 7231 §6.5.4)**:
   - **The RFC Standard**: If a client requests `/directory/youpi.bla` and that file does not exist on the disk, the server **MUST** return a `404 Not Found`.
   - **The 42 Tester Requirement**: The tester expects a `200 OK`. It ignores whether the file exists. It only cares that the _extension_ matches.
   - **Our Solution**: We moved the CGI extension check to the **top** of the routing logic in `Router.cpp`. We execute the CGI **before** checking the filesystem. This is "incorrect" for a real-world server but mandatory for a 42-compliant one.

2. **The `/post_body` 100-byte Limit**:
   - The tester sends a POST with exactly 100 bytes to verify the `client_max_body_size` limit.
   - Many versions of the tester are "broken" and don't correctly handle the TCP closing sequence. If your server is too fast or too slow to close the connection after a `413 Content Too Large`, the tester might report a failure even if the HTTP response was correct.

**Defense Narrative**:

> _"We optimized our server specifically for the 42 official environment. While standard servers like Nginx prioritize the filesystem (returning 404 if a script is missing), the 42 subject and tester require 'Handler-First' routing, where the .bla extension triggers execution regardless of the file's physical presence."_

---

### ⚙️ Phase 11.2 — Understanding the `cgi_tester` Binary

You cannot "run" the `cgi_tester` manually to test your server. It is a **passive binary** that your server manages.

- **What it is**: A compiled **Go-lang** executable (not a script like PHP or Python).
- **Why this matters**: It proves your server is **Language Agnostic**. It doesn't "know" what language a script is written in; it simply follows the **CGI RFC (3875)** by setting up the environment and executing the binary. This works for Go, C++, PHP, or anything else.
- **How it works**: It reads the **Request Body** from `stdin` and reads **Headers/Metadata** from `Environment Variables`.
- **The "Magic" Link**:
  1. Your server (Youssef/Executor) calls `fork()`.
  2. The child process sets up `envp` (e.g., `REQUEST_METHOD=POST`, `CONTENT_LENGTH=12`).
  3. The child process calls `execve("./tests/cgi_tester", ...)`.
  4. The binary reads your POST data, processes it, and writes the HTTP response to `stdout`.
- **Why it fails**: If your server doesn't set the `CONTENT_LENGTH` environment variable perfectly, the `cgi_tester` will hang forever waiting for data that never comes.

**Manual Run Experiment (Try this yourself)**:
If you want to see the `cgi_tester` work without using your server, run this in your terminal:

```bash
export REQUEST_METHOD=GET; export SERVER_PROTOCOL=HTTP/1.1; export PATH_INFO=/; echo "HELLO" | ./tests/cgi_tester
```

**The Result**: You will see `Status: 200 OK` and `HELLO` in your terminal. This proves that as long as the environment variables are set correctly, the binary works. Your server's job is to automate this process!

---

## Phase 12 — Final Robustness Verification (Fixes 1-7)

### WHY (Evaluator "Stress" Tests)

> "The evaluator will try to break your server by closing connections abruptly, hammering it with siege, and checking virtual host logic."

**1. Fix 1: Error Handling Priority**

- **Test**: Run `siege -b -c 50 -t 30S http://localhost:8080/`.
- **Why**: Proves that `EPOLLERR|EPOLLHUP` is handled first. If not, the server might try to read from a broken FD and crash.
- **Goal**: ≥ 99.5% Availability.

**2. Fix 2: Abrupt Connection Close (`sent == 0`)**

- **Test**: Run the following python command while the server is up:

  ```bash
  python3 -c "import socket; s=socket.socket(); s.connect(('127.0.0.1', 8080)); s.send(b'GET / HTTP/1.1\r\n\r\n'); s.close()"
  ```

- **Why**: Proves the server handles `send()` returning `0` (clean disconnect) without a Grade 0 failure.

**3. Fix 3: Keep-Alive Dispatch Logic**

- **Test**: `curl -s --http1.1 -H "Connection: keep-alive" http://localhost:8080/ http://localhost:8080/`
- **Why**: Ensures that the second request in a persistent connection is dispatched correctly from `readClient()`.

**4. Fix 4: Virtual Host Selection (FD Map)**

- **Test**: `curl -H "Host: site2.local" http://localhost:8080/`
- **Why**: Proves the server uses the `_fd_to_server_idx` map to find the correct config set for the listening port, then refines it with the `Host` header.

**5. Fix 5: Zombie Prevention**

- **Test**: Run `curl http://localhost:8080/cgi-bin/hello.php` then check `ps aux | grep Z`.
- **Why**: Proves `closeClient()` kills and reaps CGI children using `waitpid()`.

**6. Fix 6: RFC 7231 §6.5.5 (Allow Header)**

- **Test**: `curl -v -X DELETE http://localhost:8080/`
- **Expected**: Header `Allow: GET, POST` (or similar) must be present in the 405 response.

---

## Phase 13 — Extreme Stress Test (100MB+ CGI Upload)

### WHY (The "Stability" Narrative)

Most students use `pipe()` to send the request body to CGI. **Standard Linux pipes block at 64KB.** If you send a 100MB file, the server will freeze until the CGI script finishes reading. Our server stays **100% Non-Blocking** by using file-backed buffering.

### 1. The Setup

Generate a 100MB binary file to test throughput:

```bash
head -c 100M </dev/urandom > 100mb.bin
```

### 2. The Execution

Run this against the `tester.conf` configuration:

```bash
time curl -v -X POST -H "Transfer-Encoding: chunked" --data-binary @100mb.bin http://localhost:8080/directory/youpi.bla -o /dev/null
```

### 3. How to verify

1. **Speed**: It should finish in **< 10 seconds** (Native disk speed). If it takes minutes, the parser is inefficient ($O(N^2)$).
2. **Concurrency**: While the 100MB is uploading, browse to `http://localhost:8080/` in another tab. It must load **instantly**.
3. **Storage**:
   - **CGI Input**: Temporarily stored in `/tmp/cgi_in_...` (unlinked immediately after fork).
   - **Standard Uploads**: For non-CGI POSTs, files are saved to the directory defined in the `upload_store` directive (e.g., `./www/upload`).

### RFC Justification

**RFC 3875 §4.2**: The server must provide the request body on the CGI script's standard input. By using a file, we provide a seekable, non-blocking stream that satisfies the RFC while protecting our main event loop from kernel pipe congestion.

---

## Phase 14 — Request-Line Robustness (RFC 7230)

### WHY (The "Start-Line" Rules)

The Request-Line is the most sensitive part of an HTTP request. **RFC 7230 §3.1.1** is very strict about whitespace and URI limits.

### 1. Valid Request → 200

```bash
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/
```

### 2. URI too long (> 8192 chars) → 414

Our server limits the Request-Line to **8KB** (8192 bytes). If a client sends a URI larger than this, it must fail.

```bash
curl -s -o /dev/null -w "%{http_code}" "http://localhost:8080/$(python3 -c 'print("a"*8193)')"
```

### 3. Tab in request line → 400

The request line must be separated by **SP (Space)**. A **HT (Tab)** is illegal.

```bash
printf "GET\t/index.html HTTP/1.1\r\nHost: localhost\r\n\r\n" | nc -w 1 localhost 8080 | head -1
```

### 4. Double space in request line → 400

Only **one** space is allowed between the method and the URI.

```bash
printf "GET  /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n" | nc -w 1 localhost 8080 | head -1
```

### 5. Unknown Method → 501

If a method is valid HTTP but not implemented by our server (like `PUT`), we must return `501 Not Implemented`.

```bash
curl -s -o /dev/null -w "%{http_code}" -X PUT http://localhost:8080/
```

---

## Phase 15 — Team Bug-Fix Verification (Post-Review)

These tests verify the fixes for critical bugs found during the final code review.

### 1. Correct `SERVER_NAME` in CGI (BUG-1)

**Why**: RFC 3875 §4.1.14. CGI scripts (like PHP) rely on `SERVER_NAME` to know which virtual host they are running on.
**Test**:

```bash
curl -s "http://localhost:8080/cgi-bin/hello.py" | grep "SERVER_NAME"
```

**Expected**: Output shows `SERVER_NAME = localhost` (or `127.0.0.1`), NOT an empty string.

### 2. Large POST to CGI (> 64KB) (BUG-4)

**Why**: Linux pipes have a default buffer of 64KB. Writing a larger body directly to the pipe without epoll/non-blocking logic would **hang the entire server**.
**Test**:

```bash
python3 -c "print('x'*128000)" | curl -X POST http://localhost:8080/cgi-bin/hello.php -d @-
```

**Expected**: The request succeeds immediately with `200 OK`. The server remains responsive during the upload.

### 3. Prevent Duplicate `Content-Length` (BUG-5)

**Why**: RFC 7230 §3.3.2. Sending multiple `Content-Length` headers is a protocol violation.
**Test**:

```bash
curl -s -i http://localhost:8080/cgi-bin/hello.php | grep -i "Content-Length"
```

**Expected**: Exactly **one** `Content-Length` header in the response.

### 4. `Allow` Header on 405 (BUG-6)

**Why**: RFC 7231 §6.5.5. A `405 Method Not Allowed` response **MUST** include an `Allow` header listing supported methods.
**Test**:

```bash
curl -s -i -X DELETE http://localhost:8080/
```

**Expected**:

```
HTTP/1.1 405 Method Not Allowed
Allow: GET, POST
...
```

---

## Run All Automated Tests

```bash
./run_tests.sh 2>&1 | tee tests/logs.log
```

Expected output:

```
[PASS] GET / → 200
[PASS] GET /doesnotexist → 404
[PASS] GET /errors/403.html → 200
[PASS] DELETE / → 405
[PASS] POST no Content-Length → 411
[PASS] POST 11MB → 413
[PASS] POST upload → 201
[PASS] DELETE file → 204
[PASS] CGI PHP GET → 200
[PASS] CGI PHP POST → 200
[PASS] CGI crash → 502
[PASS] CGI timeout → 504
...
```

---

## Phase 16 — Advanced CGI & Non-Blocking Verification

These tests (20-26) prove that the server follows **Approach B** (fully asynchronous, non-blocking I/O) and is hardened against ghost processes and large payloads.

### T16.1 — Responsive while CGI blocks (Test 20)

**Why**: Proves Approach B. In a blocking server (Approach A), a long-running CGI script freezes the entire server for everyone.
**What**: Run an infinite CGI script in the background, then try to load a static page.
**How (Terminal)**:

```bash
# Terminal 1
curl http://localhost:8080/cgi-bin/infinite.php &
# Terminal 2 (immediately after)
curl -v http://localhost:8080/
```

**How (Browser)**:

1. Open `http://localhost:8080/cgi-bin/infinite.php` in Tab 1. It will hang (loading icon spinning).
2. Immediately open `http://localhost:8080/` in Tab 2.
3. **Expected**: Tab 2 loads **instantly**. Tab 1 continues to spin until the 5s timeout.

### T16.2 — 504 Gateway Timeout recovery (Test 21)

**Why**: RFC compliance. If a CGI script takes too long, the server must kill it and send 504, then stay healthy.
**How (Browser)**:

1. Open `http://localhost:8080/cgi-bin/infinite.php`.
2. Wait 5-7 seconds.
3. **Expected**: Browser shows "504 Gateway Timeout".
4. Refresh `http://localhost:8080/`. It must still work.

### T16.3 — Concurrent CGI Handling (Test 22)

**Why**: Subject requirement: "handle multiple clients."
**How (Browser)**:

1. Open three separate tabs to `http://localhost:8080/cgi-bin/hello.php?id=1`, `id=2`, and `id=3`.
2. **Expected**: All three tabs load and display their unique IDs correctly.

### T16.4 — Large CGI Output (Test 23)

**Why**: Proves the parent drains the pipe continuously. If the parent doesn't read while the CGI writes, a 200KB output will clog the 64KB kernel buffer and hang the process.
**How (Browser)**:

1. Navigate to `http://localhost:8080/cgi-bin/bigout.php` (created by the test script).
2. **Expected**: The browser loads a massive page of 'X's (200KB) without hanging.

### T16.5 — Large POST body to CGI (Test 24)

**Why**: Proves the stdin-file architecture. Large bodies (100KB+) must reach the script stdin without blocking the event loop.
**How (Terminal)**:

```bash
python3 -c "print('A'*102400)" > big_post.txt
curl -X POST --data-binary @big_post.txt http://localhost:8080/cgi-bin/echo_len.php
```

**Expected**: Response is `102400`.

### T16.6 — Ghost Process & FD Protection (Test 25)

**Why**: Prevents "Resource Exhaustion" (Grade 0).
**How**: Run the test script and check for `[PASS] TEST 25`.
**Manual check**: After running any CGI, run `ps aux | grep php-cgi`. There should be **zero** processes left if the request is finished.

### T16.7 — Siege + CGI Load (Test 26)

**Why**: Eval sheet "Aggressive" check.
**How**: Run `siege` against static files while `curl` loops hit the CGI endpoints.
**Goal**: Availability **>= 99.5%**. This proves the CGI overhead doesn't crash the networking core.

---

# Manual Testing Guide — webserv Tests 20–33

For each test you can run manually with `curl` to verify whether the issue is in the server or in the test script.

Start the server first:

```bash
./webserv config/eval_default.conf
```

Then in another terminal, run each test below.

---

## TEST 20 — Non-blocking GET while CGI runs

**Why**: Proves the server is truly asynchronous. A slow CGI script must not "freeze" the server for other people trying to browse static pages.
**What**: Run a CGI that hangs for 5 seconds and simultaneously try to load the homepage.
**Real-life scenario**: A restaurant where one chef is slow preparing a complex dish (CGI), but the waiter (epoll) still takes other orders and serves drinks to other tables (static files) without waiting for that one chef.

**Manual test:**

```bash
# Terminal A (background CGI that hangs for 5+ seconds)
curl http://localhost:8080/cgi-bin/infinite.php &

# Terminal B (immediately after)
time curl http://localhost:8080/
```

**Expected:** `curl http://localhost:8080/` returns 200 in **<100ms**. If it takes 5+ seconds, the server is blocking and Approach B is not working.

---

## TEST 21 — CGI timeout returns 504

**Why**: Prevents a "zombie" or broken script from hanging a worker or wasting server resources indefinitely.
**What**: Wait for a script to exceed the 5-second internal limit and verify the server kills it and sends 504.
**Real-life scenario**: An appointment at a doctor's office. If the patient doesn't show up within 15 minutes (timeout), the slot is canceled and the doctor moves to the next person.

**Manual test:**

```bash
time curl -s -o /dev/null -w "%{http_code}\n" http://localhost:8080/cgi-bin/infinite.php
```

**Expected:** Returns `504` after ~5 seconds.

**Then:**

```bash
curl http://localhost:8080/
```

**Expected:** `200`. Server must still be alive and healthy after the timeout.

---

## TEST 22 — 3 concurrent CGI requests

**Why**: Verifies multi-process handling and ensures the server doesn't "serialize" (run one by one) CGI execution.
**What**: Fire 3 CGI requests at exactly the same time.
**Real-life scenario**: A DMV with multiple service windows. Three people should be served in parallel, taking 5 minutes total, not 15 minutes total.

**Manual test:**

```bash
time (
  curl -s -o /dev/null -w "1: %{http_code}\n" "http://localhost:8080/cgi-bin/hello.php?id=1" &
  curl -s -o /dev/null -w "2: %{http_code}\n" "http://localhost:8080/cgi-bin/hello.php?id=2" &
  curl -s -o /dev/null -w "3: %{http_code}\n" "http://localhost:8080/cgi-bin/hello.php?id=3" &
  wait
)
```

**Expected:** All three return 200, total elapsed time **<2 seconds**. If it takes 5+ seconds, your hello.php has slow startup or CGI is being serialized incorrectly.

---

## TEST 23 — Large CGI output >64KB

**Why**: Tests kernel pipe management. If the parent doesn't "drain" the pipe continuously while the CGI writes, the CGI will block forever on a full buffer.
**What**: Request a CGI that outputs a massive 200KB string.
**Real-life scenario**: A clogged sink. If you keep pouring water (CGI output) but don't clear the drain (Server read), everything overflows and stops.

**Setup:**

```bash
cat > cgi-bin/bigout.php << 'PHP'
<?php
echo str_repeat("X", 200 * 1024);
PHP
chmod +x cgi-bin/bigout.php
```

**Manual test:**

```bash
curl -s http://localhost:8080/cgi-bin/bigout.php | wc -c
```

**Expected:** Output is `204800`. If it shows fewer bytes, the parent is not draining the pipe correctly.

---

## TEST 24 — POST body to CGI stdin (THE FAILING ONE)

**Why**: Verifies that the server correctly passes large request bodies (POST data) to the CGI via temporary files.
**What**: Send progressively larger bodies (100B to 100KB) and have the script echo back how much it received.
**Real-life scenario**: A fax machine. You send a 10-page document; the receiver must collect all 10 pages before they can read the full message.

**Setup:**

```bash
cat > cgi-bin/echo_len.php << 'PHP'
<?php
$body = file_get_contents("php://stdin");
echo "RECEIVED_LEN=" . strlen($body) . "_END";
PHP
chmod +x cgi-bin/echo_len.php
```

**Diagnostic — try progressively larger sizes:**

```bash
# 100 bytes
echo -n "$(python3 -c "import sys; sys.stdout.write('A' * 100)")" \
  | curl -s -X POST --data-binary @- \
    -H "Content-Type: text/plain" \
    http://localhost:8080/cgi-bin/echo_len.php
# Expected: RECEIVED_LEN=100_END

# 10 KB
python3 -c "import sys; sys.stdout.write('A' * 10240)" > /tmp/body.bin
curl -s -X POST --data-binary @/tmp/body.bin \
    -H "Content-Type: text/plain" \
    http://localhost:8080/cgi-bin/echo_len.php
# Expected: RECEIVED_LEN=10240_END

# 100 KB
python3 -c "import sys; sys.stdout.write('A' * 102400)" > /tmp/body.bin
curl -s -X POST --data-binary @/tmp/body.bin \
    -H "Content-Type: text/plain" \
    http://localhost:8080/cgi-bin/echo_len.php
# Expected: RECEIVED_LEN=102400_END
```

**If all three return `RECEIVED_LEN=0_END`:** The body is not reaching CGI stdin at all. Check:

- Mehdi's `parseBody` — is `req.body` being set correctly for POST with Content-Length?
- Your `runCgi` — is the temp file actually getting the body bytes? Test by adding a debug `cerr << "wrote " << req.body.size() << " bytes to " << in_path << endl;` before fork.

**If 100B works but 100KB fails:** Server is truncating somewhere. Check the server's `client_max_body_size` config directive — it might be limiting to a small value.

**If all work:** Server is correct, the original test was just wrong.

---

## TEST 25 — Valgrind no leaks

**Why**: A core 42 requirement. Proves that the server manages its memory and file descriptors perfectly, even after handling CGI.
**What**: Run the server under Valgrind, perform multiple requests, and shut down.
**Real-life scenario**: A professional workshop. At the end of the shift, every tool is back in its cabinet, and there are zero scraps left on the floor.

**Manual test:**

```bash
valgrind --leak-check=full --track-fds=yes ./webserv config/eval_default.conf
```

In another terminal:

```bash
curl http://localhost:8080/cgi-bin/hello.php
curl http://localhost:8080/
# Then Ctrl-C the valgrind
```

**Expected (in valgrind output):** `definitely lost: 0 bytes in 0 blocks` and FDs at exit only show 0 (stdin), 1 (stdout), 2 (stderr).

**Common leak sources to investigate if it fails:**

- `envp` array not freed in CGI
- Temp file paths leaked
- ClientData not erased on client close

---

## TEST 26 — Siege >=99.5%

**Why**: Stress test. Proves the server can handle high-concurrency "hammering" without crashing or dropping packets.
**What**: Use `siege` to simulate 10 users clicking as fast as possible for 15 seconds.
**Real-life scenario**: Black Friday sales. A website must stay up even when thousands of people are refreshing the page at the same time.

**Manual test:**

```bash
siege -b -c 10 -t 15S http://localhost:8080/empty.html
```

**Expected:** Availability **>= 99.5%**.

---

## TEST 27 — Custom error page body

**Setup:**

```bash
mkdir -p www/errors
echo "<html><body><h1>CUSTOM_404_MARKER_X9Q</h1></body></html>" > www/errors/404.html
```

(Make sure your config has `error_page 404 /errors/404.html;` in the server block.)

**Manual test:**

```bash
curl -i http://localhost:8080/this_does_not_exist
```

**Expected:** Status `404`, body contains `CUSTOM_404_MARKER_X9Q`.

---

## TEST 28 — Lowercase 'get' rejected

**Why**: RFC 7230 compliance. HTTP methods are case-sensitive. "GET" is valid, but "get" is not.
**What**: Send a raw request using a lowercase method and verify it is rejected.
**Real-life scenario**: A password. "Password123" is different from "password123". In HTTP, commands are just as strict.

**Manual test:**

```bash
printf 'get / HTTP/1.1\r\nHost: localhost\r\n\r\n' | python3 -c "
import socket, sys
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.sendall(sys.stdin.buffer.read())
print(s.recv(4096).decode('latin-1', errors='replace').split('\r\n')[0])
s.close()
"
```

**Expected:** First line shows `HTTP/1.1 501 ...` or `HTTP/1.1 400 ...`. Methods are case-sensitive per RFC 7230.

---

## TEST 29 — Invalid HTTP version

**Why**: Compatibility control. The server must only respond to versions it actually supports (HTTP/1.1).
**What**: Send requests using `HTTP/2.0` or `HTTP/1.0` and verify a `505` error.
**Real-life scenario**: A power outlet. You cannot plug a 220V appliance into a 110V socket; the system must reject it to prevent errors.

**Manual test:**

```bash
# Test HTTP/2.0
printf 'GET / HTTP/2.0\r\nHost: localhost\r\n\r\n' | python3 -c "
import socket, sys
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.sendall(sys.stdin.buffer.read())
print(s.recv(4096).decode('latin-1', errors='replace').split('\r\n')[0])
s.close()
"

# Test HTTP/1.0
printf 'GET / HTTP/1.0\r\nHost: localhost\r\n\r\n' | python3 -c "
import socket, sys
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.sendall(sys.stdin.buffer.read())
print(s.recv(4096).decode('latin-1', errors='replace').split('\r\n')[0])
s.close()
"
```

**Expected:** Both return `HTTP/1.1 505 ...`.

---

## TEST 30 — Connection: close

**Why**: Resource efficiency. If the client says they are done, the server should free up the connection immediately.
**What**: Send a `Connection: close` header and verify the socket drops right after the response.
**Real-life scenario**: Hanging up the phone. Once the information is exchanged, both parties should hang up to free the line for others.

**Manual test:**

```bash
time (printf 'GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n' | python3 -c "
import socket, sys
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.sendall(sys.stdin.buffer.read())
data = b''
while True:
    c = s.recv(4096)
    if not c: break
    data += c
s.close()
print(data[:50].decode('latin-1'))
")
```

**Expected:** Returns 200 in **<2 seconds**. If it takes 30+ seconds, the server is not closing the connection.

---

## TEST 31 — Unknown Host falls back to default

**Why**: Robustness. If a domain points to the server but isn't explicitly configured, the server should still show a "default" site.
**What**: Send a `Host` header that doesn't exist in the config.
**Real-life scenario**: A hotel concierge. Even if you aren't on the VIP list, they still give you a standard room instead of turning you away at the door.

**Manual test:**

```bash
curl -s -o /dev/null -w "%{http_code}\n" -H "Host: nosuchserver.invalid" http://localhost:8080/
```

**Expected:** `200`. Server picks the first server block for the port.

---

## TEST 32 — Chunked POST to /upload/

**Why**: Supports streaming uploads where the total size isn't known at the start.
**What**: Send a file in small "chunks" and verify the server reassembles it correctly.
**Real-life scenario**: A grocery conveyor belt. You don't put all items in one giant bag first; you send them one by one until the "end of items" divider arrives.

**Manual test:**

```bash
printf 'POST /upload/ HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\nContent-Disposition: attachment; filename="chunked_test.txt"\r\nContent-Type: text/plain\r\n\r\n5\r\nHELLO\r\n6\r\n WORLD\r\n0\r\n\r\n' | python3 -c "
import socket, sys
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.sendall(sys.stdin.buffer.read())
print(s.recv(4096).decode('latin-1', errors='replace'))
s.close()
"

cat www/upload/chunked_test.txt
```

**Expected:** Status `201 Created`, file contains `HELLO WORLD`.

---

## TEST 33 — Empty POST body

**Why**: Edge case handling. Proves the server is stable even when a request contains no actual data.
**What**: Send a POST with `Content-Length: 0`.
**Real-life scenario**: Sending an empty envelope. It's still a valid delivery that needs to be processed, even if there's nothing inside.

**Manual test:**

```bash
# Empty POST to CGI
curl -X POST -H "Content-Length: 0" http://localhost:8080/cgi-bin/hello.php

curl -X POST -H "Content-Length: 0" -s -o /dev/null -w "%{http_code}\n" http://localhost:8080/cgi-bin/hello.php


# Empty POST to upload
curl -X POST -H "Content-Length: 0" \
     -H 'Content-Disposition: attachment; filename="empty.txt"' \
     http://localhost:8080/upload/

# Verify file was created
ls -la www/upload/empty.txt
```

**Expected:** First returns 200, second returns 201 with a 0-byte file.

---

## THE NON-BLOCKING PROOF SUITE

These 3 tests are the "Final Boss" of the evaluation. They prove that your server is truly asynchronous and that one slow client cannot block another fast client.

### TEST 34 — The "Bypass" Test (CGI vs. Static)

**Purpose**: Prove the event loop isn't stuck waiting for a CGI process to finish.

**Manual test**:

1. **Terminal A**: Request a PHP script that sleeps for 10 seconds.

   ```bash
   curl http://localhost:8080/cgi-bin/infinite.php
   ```

2. **Terminal B (Immediate)**: Request a simple static HTML file.
   `bash
time curl http://localhost:8080/index.html
`
   **Expected**: Terminal B returns **instantly (<50ms)** while Terminal A is still waiting.
   **Defense**: _"This proves we don't use blocking `waitpid()`. We handle CGI via pipes and epoll, so the main loop stays free for others."_

---

### TEST 35 — The "Stuttering Upload" Test (Slow Chunked POST)

**Purpose**: Prove the body parser handles fragmented data without blocking.

**Manual test**:

1. **Terminal A**: Use `nc` to send a chunked request header, then **wait 5 seconds** before sending the body.

   ```bash
   printf "POST /upload/ HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n" | nc -q -1 localhost 8080
   # Wait 5 seconds...
   printf "5\r\nHELLO\r\n0\r\n\r\n" | nc -q -1 localhost 8080
   ```

2. **Terminal B**: Run any other request while Terminal A is "stuttering."
   **Expected**: Terminal B is served immediately. The server doesn't "freeze" while waiting for Terminal A to finish its sentence.
   **Defense**: _"Our parser is integrated into the non-blocking `recv()` loop. We only process what is available and return to epoll immediately."_

---

### TEST 36 — The "Drinking through a Straw" Test (Slow Download)

**Purpose**: Prove `send()` is non-blocking (the `EPOLLOUT` logic).

**Manual test**:

1. **Terminal A**: Download a large file but limit the speed to be extremely slow.

   ```bash
   curl http://localhost:8080/big_test.file --limit-rate 10k > /dev/null
   ```

2. **Terminal B**: Run any other request.
   **Expected**: Terminal B is fast. The server doesn't get "clogged" by the slow client.
   **Defense**: _"We handle `EPOLLOUT` and partial `send()` calls. If a client is slow, we buffer the remaining bytes and move on to serve others, coming back only when the socket is ready again."_

---

1. **Run the test manually with curl** — does it really fail, or is the test script wrong?
2. **Run with `-v` for verbose output** — see exactly what's sent and received.
3. **Run with the server in foreground** (no `>/dev/null 2>&1 &`) — see server logs in real time.
4. **Add temporary `cerr` logs** in the server code to trace the request path.
5. **Compare with `nginx`** — if nginx behaves the same way, your server is probably correct.

---

# In a third terminal

watch -n 1 'ls /proc/$(pgrep webserv)/fd | wc -l'

to monitors filedescriptors 


---

---

# Appendix — CGI Internals & Architecture Notes

> These notes document the actual implementation decisions and edge cases discovered
> during hardening. Useful for evaluator questions about "how does X really work?"

---

## A1 — Custom Error Pages: Full Coverage

### **The Bug That Was Fixed**

`serveStatic()`, `deleteFile()`, and `uploadFile()` originally had hardcoded HTML strings:
```cpp
r.body = "<html><body><h1>403 Forbidden</h1></body></html>";  // ← was here
```

These are now replaced with `builder.buildError(code, cfg)` — meaning **every error
path** in every executor now serves the custom error page from your config.

### **Why `serveStatic` needed it**

The Router catches most 404/403 errors before `serveStatic` runs. But there is one
case the Router misses: a **directory's index file** that exists but has `chmod 000`.

```
GET /         → Router: stat(index.html) → exists ✅ → SERVE_STATIC
serveStatic:  → access(R_OK) on index.html → fails ❌
              → old: hardcoded 403 string
              → fixed: buildError(403, cfg) → your custom 403.html
```

### **Test to verify all three executors:**

```bash
bash test_custom_errors.sh
```

Expected: **9/9 passed**

| Test | Scenario | Expected |
|---|---|---|
| 1 | GET missing file | 404 custom page |
| 2 | `chmod 000 index.html` + GET | 403 custom page |
| 3 | DELETE non-existent file | 404 custom page |
| 4 | DELETE existing file | 204 |
| 5 | POST to `chmod 000` upload dir | 500 custom page |
| 6 | POST upload happy path | 201 |
| 7 | GET CGI hello.php | 200 |

### **Manual 403 test:**
```bash
chmod 000 www/site1/index.html
curl -s http://localhost:8080/ | grep -E "DOCTYPE|403"
chmod 644 www/site1/index.html
```
**Expected**: Your dark-themed custom `403.html` page, not `<html><body><h1>403`.

---

## A2 — Complete CGI Pipeline

### **Router Decision Order (Router.cpp)**

```
1. Path traversal (../)          → 400
2. matchLocation()               → 404 if no location matches
3. checkMethod()                 → 405 if method not in allowed list
4. redirect_code != 0            → REDIRECT
5. POST + upload_store set       → UPLOAD_FILE  ← upload wins before CGI!
6. URI ends with .php/.py        → RUN_CGI      ← any method (GET/POST)
7. access(F_OK)                  → 404 if file missing
8. access(R_OK)                  → 403 if not readable
9. stat() is directory           → SERVE_AUTOINDEX or index file
10. stat() is regular file:
    - DELETE method              → DELETE_FILE
    - GET / POST                 → SERVE_STATIC
```

**Key facts:**
- Upload (step 5) checked **before** CGI (step 6) — `POST /upload/file.php` → upload
- CGI fires for **both GET and POST** — method doesn't matter at step 6
- `DELETE /cgi-bin/hello.php` → blocked at step 3 (methods: GET POST only) → **405**
- There is no RFC mandating this order — it is a deliberate design decision

### **What travels via env vs stdin**

| Method | Body? | Temp file | Data channel to PHP |
|---|---|---|---|
| GET | ❌ No | Created empty | `QUERY_STRING` env var |
| POST | ✅ Yes | Full body written | `stdin` from temp file |
| DELETE | — | Never created | Never reaches CGI |

### **Why a temp file, not a pipe for stdin**

A pipe has a **64KB kernel buffer**. For a 100MB POST body:
```
PIPE approach:   parent writes → buffer fills at 64KB → parent BLOCKS
                 epoll stops → all other clients freeze

TEMP FILE:       parent writes 100MB to disk (disk has no buffer limit)
                 parent returns to epoll immediately
                 child reads from file at its own pace
```

The `{ }` scope block closes the write-end **before** `fork()` so the child never
inherits the write-end. The child re-opens the file by name with `O_RDONLY`.

### **Child fallback for stdin**

```cpp
int in_fd_child = open(in_path, O_RDONLY);   // try temp file
if (in_fd_child >= 0) { dup2 → stdin; }
else {
    int devnull = open("/dev/null", O_RDONLY); // fallback
    if (devnull >= 0) { dup2 → stdin; }
    // if both fail: stdin = inherited terminal → PHP may hang → 504 timeout
}
```

If temp file fails but `/dev/null` succeeds → PHP gets empty stdin → `$_POST` is empty
→ PHP runs successfully → **200 with missing/wrong data** (silent data loss — extremely rare).

### **fcntl subject compliance**

```cpp
fcntl(pipe_out[0], F_SETFL, O_NONBLOCK);  // ✅ compliant
```

Subject allows only: `F_SETFL`, `O_NONBLOCK`, `FD_CLOEXEC`.
`F_GETFL` is **forbidden**. You can call `fcntl` as many times as needed —
the restriction is on which *flags* you use, not the number of calls.

### **CGI error response mapping**

| Scenario | Response |
|---|---|
| `cgi_binary` empty in config | 500 custom page (before fork) |
| Binary not executable | 500 custom page + unlink temp |
| `pipe()` fails (OS FD limit) | 500 custom page + unlink temp |
| `fork()` fails (OS limit) | 500 custom page + full cleanup |
| PHP exits with code != 0 | 502 Bad Gateway custom page |
| PHP output empty | 502 Bad Gateway custom page |
| PHP killed by signal | 502 Bad Gateway custom page |
| PHP takes > 5 seconds | SIGKILL + 504 Gateway Timeout custom page |

---

## A3 — Transfer-Encoding: Chunked → CGI

The 42 subject (§IV.3) explicitly states:

> *"For chunked requests, your server needs to un-chunk them,
> the CGI will expect EOF as the end of the body."*

### **What happens:**

The **Parser (HttpParser)** un-chunks the body transparently before setting
`is_complete = true`. By the time `runCgi()` is called, `req.body` contains
the clean raw bytes — identical to a `Content-Length` POST.

```
curl sends:  5\r\nhello\r\n6\r\n=world\r\n0\r\n\r\n
Parser:      un-chunks → req.body = "hello=world" (11 bytes)
runCgi:      writes "hello=world" → temp file
CGI envp:    CONTENT_LENGTH=11
PHP:         reads stdin → parses $_POST["hello"] = "world"
```

### **Test:**

```bash
curl -X POST http://localhost:8080/cgi-bin/hello.php \
     --data "hello=world" \
     -H "Transfer-Encoding: chunked"
```

**Expected**: `200 OK`, PHP table shows `CONTENT_LENGTH: 11`.

**Note on "POST Body" display**: PHP CGI automatically consumes `stdin` to populate
`$_POST` before the script runs. If the script does `file_get_contents('php://stdin')`,
it gets empty string — stdin is already at EOF. This is PHP behavior, not a server bug.
`CONTENT_LENGTH=11` in the env table is the proof the body arrived correctly.

---

## A4 — File Descriptor Internals

A file descriptor is just an **integer index** into a per-process table maintained
by the kernel:

```
PROCESS FD TABLE:
  0 → kernel object → /dev/tty (stdin)
  1 → kernel object → /dev/tty (stdout)
  2 → kernel object → /dev/tty (stderr)
  3 → kernel object → pipe read-end
  4 → kernel object → pipe write-end
  5 → kernel object → client TCP socket
```

`dup2(old_fd, new_fd)` makes `new_fd` point to the **same kernel object** as `old_fd`.
Closing `old_fd` after doesn't destroy the object — it decrements the reference count.
The object is only destroyed when all FDs pointing to it are closed.

```
dup2(pipe_out[1], STDOUT_FILENO):
  FD 1 → pipe write-end    (ref count: 2)
  FD 5 → pipe write-end    (ref count: 2)
close(pipe_out[1]):
  FD 5 → closed            (ref count: 1)
  FD 1 → pipe write-end    (still works!)
```

This is why the pipe **must** be closed in both parent and child — if the parent keeps
`pipe_out[1]` open, the read-end never gets EOF even after the child exits.



---

## A5 — Slow Connections & epoll: Never Blocking Other Clients

### **The Question**
> *"What if a client has a slow connection — does your server freeze for everyone else?"*

**Answer: No. epoll handles this perfectly.**

### **What happens with a slow client:**

```
Slow client sends headers + partial body (connection is slow):

epoll_wait() fires EPOLLIN → handleRead()
recv() reads 512 bytes → stored in client.recv_buffer
HttpParser::parse() → is_complete = false (body not fully received yet)
dispatch() → returns immediately without doing anything
← back to epoll_wait()

... 2 seconds later, more bytes arrive ...

epoll_wait() fires EPOLLIN again on the SAME client
recv() reads next 512 bytes → appended to recv_buffer
HttpParser::parse() → is_complete = true (full body now)
dispatch() → routes and executes → response sent
```

**All other clients are served normally** between those two `epoll_wait()` calls.
The slow client's partial data just sits in `recv_buffer` — it costs nothing.

### **Key design: `recv_buffer` per client**

Each client has its own `recv_buffer` in `ClientData`:
```cpp
struct ClientData {
    string recv_buffer;  // each client accumulates independently
    HttpRequest request;
};
```

One slow client never touches another client's buffer.

### **Test: slow client vs fast client simultaneously**

```bash
# Terminal A — slow client (sends headers, waits 5s, then sends final CRLF)
(echo -ne "GET / HTTP/1.1\r\nHost: localhost\r\n"; sleep 5; echo -ne "\r\n") \
  | nc localhost 8080 &

# Terminal B — fast client (should respond immediately, NOT wait 5s)
time curl -s -o /dev/null http://localhost:8080/
```

**Expected**: `curl` in Terminal B responds in **< 0.1 seconds** while the `nc`
slow client is still mid-connection. If Terminal B waits 5 seconds, the server
has a blocking read somewhere.

### **The subject requirement:**
> *"Your server must remain non-blocking at all times."*
> *"You must never do a read or a write operation without going through poll() (or equivalent)."*

Every `recv()` and `send()` is only called after `epoll_wait()` confirms the FD is ready.

### **Transfer-Encoding: Chunked + Slow Connection**
`epoll` triggers for each arriving chunk; the parser un-chunks the partial data incrementally and returns to the loop, ensuring the server never blocks while waiting for the final `0\r\n\r\n`.
