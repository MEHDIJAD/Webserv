# curl Command Reference — Webserv Eval

## Table of Contents

- [Flag Cheat Sheet](#flag-cheat-sheet)
- [Code Review Checks](#code-review-checks)
- [Configuration Tests](#configuration-tests)
- [Basic Checks](#basic-checks)
- [CGI Tests](#cgi-tests)
- [Port Tests](#port-tests)
- [Siege & Stress Test](#siege--stress-test)
- [HTTP Parser Edge Cases](#http-parser-edge-cases)
- [Error Codes — Trigger Every One](#error-codes--trigger-every-one)
- [Upload — All Variants](#upload--all-variants)
- [Chunked Transfer Encoding](#chunked-transfer-encoding)
- [CGI Advanced Tests](#cgi-advanced-tests)
- [Virtual Hosting](#virtual-hosting)
- [Keep-Alive](#keep-alive)
- [Quick Status Check — One-Liners](#quick-status-check--one-liners)
- [Bonus](#bonus)
- [Docker](#docker)

---

## Flag Cheat Sheet

| Flag | What it does |
|---|---|
| `-v` | Verbose — shows full request and response headers |
| `-s` | Silent — hides progress bar |
| `-o /dev/null` | Discard response body |
| `-w "%{http_code}"` | Print only the HTTP status code |
| `-X METHOD` | Set HTTP method (GET is default) |
| `-H "Header: value"` | Add a custom request header |
| `--data "body"` | Send a request body (implies POST) |
| `--data-binary @file` | Send a file as raw binary body |
| `-F "file=@path"` | Send as multipart/form-data |
| `--resolve host:port:ip` | Fake DNS — map hostname to IP |
| `--http1.1` | Force HTTP/1.1 |
| `-L` | Follow redirects automatically |
| `--max-time N` | Kill connection after N seconds |
| `-c file` | Save cookies to file |
| `-b file` | Send cookies from file |
| `--limit-rate Nk` | Throttle transfer rate (simulate slow client) |
| `--upload-file path` | PUT file (raw body stream) |
| `-I` | HEAD request — response headers only, no body |

---

## Code Review Checks

### [2] Basic server check — see full exchange
```bash
curl -v http://localhost:8080/
```
Shows full request + response headers. Use this to see exactly what your server sends back.
- You see the request line: `GET / HTTP/1.1`
- You see your response: `HTTP/1.1 200 OK`, `Content-Type: text/html`, `Content-Length: ...`

```bash
curl -v http://localhost:8080/missing
```
Tests 404 — path doesn't exist. Confirms custom error page is served.

### [2b] Check what server banner is sent
```bash
curl -s -I http://localhost:8080/ | grep -i server
# expect: Server: webserv/1.0
```
The `Server:` header is set by `SERVER_BANNER` in `const.hpp`.

---

## Configuration Tests

### [13] Multiple ports
```bash
curl http://localhost:8080/
curl http://localhost:8081/
```
Tests that both server blocks respond on their respective ports.

```bash
# clean one-liner — print only status code
curl -s -o /dev/null -w "%{http_code}\n" http://localhost:8080/
curl -s -o /dev/null -w "%{http_code}\n" http://localhost:8081/
# both should print 200
```

```bash
# port that doesn't exist
curl -s -o /dev/null -w "%{http_code}\n" http://localhost:9999/
# curl exit code 7 — "Failed to connect" — correct, server not bound there
```

---

### [14] Virtual hosting with --resolve
```bash
# site1.local on port 8081
curl -v --resolve site1.local:8081:127.0.0.1 http://site1.local:8081/
# server sees Host: site1.local → matches server_name site1.local → root ./www/site1

# site2.local on port 8081 — different content
curl -v --resolve site2.local:8081:127.0.0.1 http://site2.local:8081/
# server sees Host: site2.local → matches server_name site2.local → root ./www/site2
```
`--resolve` fakes DNS — no real DNS needed. curl sends the `Host:` header you specify.
The server's `Router::matchServerConfig()` uses that header to pick the right server block.

```bash
# wrong hostname — falls back to first matching port
curl -v --resolve unknown.local:8081:127.0.0.1 http://unknown.local:8081/
# server has no match → uses first server block on that port
```

---

### [15] Default error page
```bash
curl -v http://localhost:8080/this-does-not-exist
# body should be your custom ./www/errors/404.html, not generic text
```

```bash
# check the body is actually your custom HTML
curl -s http://localhost:8080/this-does-not-exist | head -5
# should see first lines of your 404.html
```

---

### [16] POST with body — test client_max_body_size
```bash
# default config has 10m limit — send something bigger
# first lower limit temporarily in config to 10 bytes, then:
curl -X POST -H "Content-Type: plain/text" \
     --data "this is longer than 10 bytes" \
     http://localhost:8080/upload/
# expect: 413 Content Too Large
```

```bash
# exact subject command from eval sheet
curl -X POST -H "Content-Type: plain/text" \
     --data "BODY IS HERE write something long enough" \
     http://localhost:8080/upload/
```

```bash
# with default 10m limit — send 11MB to trigger 413
dd if=/dev/urandom bs=1M count=11 2>/dev/null | \
curl -X POST -H "Content-Type: application/octet-stream" \
     --data-binary @- http://localhost:8080/upload/
# expect: 413
```

---

### [17] Routes to different directories
```bash
curl -v http://localhost:8080/         # root: ./www/site1 → index.html
curl -v http://localhost:8080/browse/  # root: ./www/site1, autoindex on
curl -v http://localhost:8080/upload/  # POST/DELETE only — GET would be 405
curl -v http://localhost:8080/cgi-bin/ # root: ./cgi-bin
curl -v http://localhost:8080/old/     # redirect → 301
```

---

### [18] Default file for directory requests
```bash
curl -v http://localhost:8080/
# expect: 200 + index.html content (index directive)

curl -v http://localhost:8080/browse/
# autoindex on + no index.html → directory listing HTML
```

```bash
# HEAD request — check Content-Type is text/html for index
curl -s -I http://localhost:8080/
# expect: Content-Type: text/html
```

---

### [19] Methods — test with and without permission
```bash
# DELETE with permission (upload location allows DELETE)
curl -v -X DELETE http://localhost:8080/upload/somefile.txt
# expect: 204 No Content (if file exists) or 404

# DELETE without permission (/ location only allows GET)
curl -v -X DELETE http://localhost:8080/
# expect: 405 Method Not Allowed

# POST without permission
curl -v -X POST --data "test" http://localhost:8080/
# expect: 405 Method Not Allowed

# GET on upload location (upload only allows POST DELETE)
curl -v http://localhost:8080/upload/
# expect: 405 Method Not Allowed
```

---

## Basic Checks

### [20] GET, POST, DELETE
```bash
# GET — static file
curl -v http://localhost:8080/

# POST — upload text body
curl -v -X POST -H "Content-Type: text/plain" \
     --data "hello world" http://localhost:8080/upload/
# expect: 201 Created

# POST — upload a real file
curl -v -X POST -H "Content-Type: image/png" \
     --data-binary @/path/to/image.png \
     http://localhost:8080/upload/
# expect: 201 Created

# DELETE — remove uploaded file
ls www/upload/   # find filename first
curl -v -X DELETE http://localhost:8080/upload/<filename>
# expect: 204 No Content

# DELETE — file that doesn't exist
curl -v -X DELETE http://localhost:8080/upload/doesnotexist.txt
# expect: 404 Not Found
```

---

### [21] Unknown methods
```bash
curl -v -X PATCH http://localhost:8080/     # 501 Not Implemented
curl -v -X PUT http://localhost:8080/       # 501 Not Implemented
curl -v -X HEAD http://localhost:8080/      # 501 Not Implemented (not in our impl)
curl -v -X OPTIONS http://localhost:8080/   # 501 Not Implemented
curl -v -X BLABLA http://localhost:8080/    # 501 Not Implemented
curl -v -X "" http://localhost:8080/        # 400 Bad Request

# server must still be alive after all of these:
curl -v http://localhost:8080/
# expect: 200
```

---

### [22] Appropriate status codes — quick sweep
```bash
curl -s -o /dev/null -w "200: %{http_code}\n" http://localhost:8080/
curl -s -o /dev/null -w "404: %{http_code}\n" http://localhost:8080/missing
curl -s -o /dev/null -w "405: %{http_code}\n" -X DELETE http://localhost:8080/
curl -s -o /dev/null -w "501: %{http_code}\n" -X PATCH http://localhost:8080/
curl -s -o /dev/null -w "301: %{http_code}\n" http://localhost:8080/old/
```

---

### [23] Upload and retrieve a file
```bash
# step 1 — upload
curl -v -X POST -H "Content-Type: text/plain" \
     --data "hello from eval" \
     http://localhost:8080/upload/
# note the filename from 201 response or from ls

# step 2 — check file exists
ls ./www/upload/

# step 3 — retrieve (GET is not allowed on /upload/ by default config)
# to retrieve: either enable GET on /upload/ in config, or check file directly
cat ./www/upload/<filename>
# content should be "hello from eval"
```

---

### [28] Server resilience — garbage and abrupt disconnect
```bash
# send garbage request line
printf "GARBAGE\r\n\r\n" | nc localhost 8080
# expect: 400 or 501, connection closes cleanly

# HTTP/0.9 style (no version)
printf "GET /\r\n\r\n" | nc localhost 8080
# expect: 400 Bad Request (no HTTP version)

# missing Host header (HTTP/1.1 requires it)
printf "GET / HTTP/1.1\r\n\r\n" | nc localhost 8080
# expect: 400 Bad Request

# abrupt disconnect mid-headers
python3 -c "import socket; s=socket.socket(); s.connect(('127.0.0.1',8080)); s.send(b'GET / HTTP/1.1\r\n'); s.close()"
# expect: server keeps running

# verify server still alive
curl -v http://localhost:8080/
```

---

## CGI Tests

### [24] Basic CGI — PHP and Python
```bash
# PHP CGI
curl -v http://localhost:8080/cgi-bin/hello.php
# expect: 200 + PHP script output

# Python CGI
curl -v http://localhost:8080/cgi-bin/py/hello.py
# expect: 200 + Python script output
```

---

### [25] CGI runs in correct directory
```bash
# script that reads a relative file — only works if chdir() was called
curl -v http://localhost:8080/cgi-bin/hello.php
# if output is correct, chdir to cgi-bin/ worked
```

---

### [26] CGI with GET and POST
```bash
# GET — query string via QUERY_STRING env var
curl -v "http://localhost:8080/cgi-bin/hello.php?name=mehdi&age=21"
# CGI sees: QUERY_STRING=name=mehdi&age=21

# GET — multiple params
curl -v "http://localhost:8080/cgi-bin/hello.php?a=1&b=2&c=hello+world"

# POST — form data via stdin
curl -v -X POST \
     -H "Content-Type: application/x-www-form-urlencoded" \
     --data "name=mehdi&age=21" \
     http://localhost:8080/cgi-bin/hello.php
# CGI reads from stdin, sees CONTENT_LENGTH, CONTENT_TYPE

# POST — JSON body
curl -v -X POST \
     -H "Content-Type: application/json" \
     --data '{"name":"mehdi"}' \
     http://localhost:8080/cgi-bin/hello.php

# POST — check what CGI echoes back
curl -v -X POST \
     -H "Content-Type: text/plain" \
     --data "raw body content" \
     http://localhost:8080/cgi-bin/echo_len.php
```

---

### [27] CGI timeout and error
```bash
# infinite loop — must return 504 after 5 seconds
curl --max-time 10 http://localhost:8080/cgi-bin/infinite.php
# expect: connection closes around 5-6 seconds with 504

# crash script — exits non-zero
curl -v http://localhost:8080/cgi-bin/crash.php
# expect: 502 Bad Gateway

# non-existent script
curl -v http://localhost:8080/cgi-bin/doesnotexist.php
# expect: 404 Not Found (file doesn't exist to execute)
```

---

## Port Tests

### [33] Redirect
```bash
# see redirect headers — do NOT follow
curl -v http://localhost:8080/old/
# expect: HTTP/1.1 301 Moved Permanently
# expect: Location: /

# follow redirect automatically
curl -v -L http://localhost:8080/old/
# expect: 301 then 200

# check Location header value specifically
curl -s -I http://localhost:8080/old/ | grep -i location
```

---

### [35] Duplicate port rejected
```bash
# edit config to have two identical server blocks on same port, then:
./webserv config/eval_dupport.conf
# expect: error at startup, server does not start
```

---

### [36] Two server processes on same port
```bash
# terminal 1
./webserv config/eval_default.conf

# terminal 2 — same ports
./webserv config/eval_default.conf
# expect: bind() fails — "Address already in use" — second process exits
```

---

## Siege & Stress Test

### [37] Siege stress test
```bash
siege -b -c 50 -t 30S http://localhost:8080/
# need: Availability >= 99.50%
```

```bash
# less aggressive — 10 concurrent for 10 seconds
siege -b -c 10 -t 10S http://localhost:8080/
```

---

### [38] Memory leak check
```bash
# valgrind full check
make valgrind

# monitor RSS during siege (must stay flat)
./webserv config/eval_default.conf &
SERVER_PID=$!
siege -b -c 50 -t 60S http://localhost:8080/ &
watch -n1 "ps -o pid,rss,vsz -p $SERVER_PID"
```

---

### [39] Hanging connections check
```bash
# long siege — 5 minutes
siege -b -c 50 -t 300S http://localhost:8080/

# while running — watch connection count (must not grow)
watch -n2 "ss -tnp | grep 8080 | wc -l"

# check file descriptors open by server (must not grow)
watch -n2 "ls /proc/\$(pgrep webserv)/fd | wc -l"
```

---

## HTTP Parser Edge Cases

These test the HttpParser directly. Use after basic eval tests pass.

### Missing Host header → 400
```bash
printf "GET / HTTP/1.1\r\n\r\n" | nc localhost 8080
# RFC 7230 §5.4 — Host is mandatory in HTTP/1.1
# expect: 400 Bad Request
```

### Wrong HTTP version → 505
```bash
printf "GET / HTTP/2.0\r\nHost: localhost\r\n\r\n" | nc localhost 8080
# expect: 505 HTTP Version Not Supported

printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc localhost 8080
# expect: 505 HTTP Version Not Supported (we only support 1.1)
```

### POST without Content-Length or Transfer-Encoding → 411
```bash
printf "POST /upload/ HTTP/1.1\r\nHost: localhost\r\n\r\nbody" | nc localhost 8080
# no Content-Length, no Transfer-Encoding
# expect: 411 Length Required
```

### Malformed request line → 400
```bash
printf "GET\r\nHost: localhost\r\n\r\n" | nc localhost 8080
# missing URI and version
# expect: 400 Bad Request

printf "GET / \r\nHost: localhost\r\n\r\n" | nc localhost 8080
# missing HTTP version
# expect: 400 Bad Request
```

### URI too long → 414
```bash
# send a 9000-char URI
python3 -c "
import socket
uri = '/a' * 4500
req = f'GET {uri} HTTP/1.1\r\nHost: localhost\r\n\r\n'
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.send(req.encode())
print(s.recv(4096).decode())
s.close()
"
# expect: 414 URI Too Long
```

### Slow client — partial headers
```bash
python3 -c "
import socket, time
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.send(b'GET / HTTP/1.1\r\n')
time.sleep(1)
s.send(b'Host: localhost\r\n')
time.sleep(1)
s.send(b'\r\n')
print(s.recv(4096).decode())
s.close()
"
# expect: 200 — parser accumulates partial headers across recv() calls
```

---

## Error Codes — Trigger Every One

```bash
# 200 OK
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/

# 201 Created
curl -s -o /dev/null -w "%{http_code}" -X POST \
     -H "Content-Type: text/plain" --data "x" http://localhost:8080/upload/

# 204 No Content (after uploading a file)
curl -s -o /dev/null -w "%{http_code}" -X DELETE http://localhost:8080/upload/<file>

# 301 Redirect
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/old/

# 400 Bad Request (no Host header)
printf "GET / HTTP/1.1\r\n\r\n" | nc localhost 8080 | head -1

# 403 Forbidden (file with no read permission)
# create a file without read permission, then:
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/noperm.html

# 404 Not Found
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/missing

# 405 Method Not Allowed
curl -s -o /dev/null -w "%{http_code}" -X DELETE http://localhost:8080/

# 411 Length Required (POST without Content-Length)
printf "POST /upload/ HTTP/1.1\r\nHost: localhost\r\n\r\nbody" | nc localhost 8080 | head -1

# 413 Content Too Large (lower limit in config first)
curl -s -o /dev/null -w "%{http_code}" -X POST \
     -H "Content-Type: text/plain" --data "toolongbody" http://localhost:8080/upload/

# 501 Not Implemented
curl -s -o /dev/null -w "%{http_code}" -X PATCH http://localhost:8080/

# 504 Gateway Timeout
curl -s -o /dev/null --max-time 10 -w "%{http_code}" http://localhost:8080/cgi-bin/infinite.php

# 505 HTTP Version Not Supported
printf "GET / HTTP/2.0\r\nHost: localhost\r\n\r\n" | nc localhost 8080 | head -1
```

---

## Upload — All Variants

### Text body upload
```bash
curl -v -X POST \
     -H "Content-Type: text/plain" \
     --data "hello world" \
     http://localhost:8080/upload/
# expect: 201 Created
```

### Binary file upload
```bash
curl -v -X POST \
     -H "Content-Type: application/octet-stream" \
     --data-binary @/path/to/file.bin \
     http://localhost:8080/upload/
# expect: 201 Created
```

### Image upload
```bash
curl -v -X POST \
     -H "Content-Type: image/jpeg" \
     --data-binary @photo.jpg \
     http://localhost:8080/upload/
# expect: 201 Created
```

### Form upload (multipart)
```bash
curl -v -X POST \
     -F "file=@photo.jpg" \
     http://localhost:8080/upload/
# curl sends multipart/form-data with boundary
# your server must handle it — check if multipart.php CGI handles it
```

### Chunked upload (Transfer-Encoding: chunked)
```bash
curl -v -X POST \
     -H "Transfer-Encoding: chunked" \
     --data-binary @bigfile.txt \
     http://localhost:8080/upload/
# curl auto-sets Transfer-Encoding: chunked when data is piped
```

```bash
# pipe data to force chunked encoding
cat /etc/hosts | curl -v -X POST \
     -H "Content-Type: text/plain" \
     --data-binary @- \
     http://localhost:8080/upload/
```

### Check file was saved
```bash
ls -la ./www/upload/
# files uploaded via POST appear here

# download it back (only if GET is allowed on /upload/)
curl http://localhost:8080/upload/<filename>
```

---

## Chunked Transfer Encoding

### Send chunked request manually (python)
```bash
python3 -c "
import socket
chunked = b'5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n'
req = b'POST /upload/ HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n' + chunked
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.send(req)
print(s.recv(4096).decode())
s.close()
"
# chunked body = 'hello world'
# expect: 201 Created
```

### Chunked with partial sends (slow network simulation)
```bash
python3 -c "
import socket, time
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.send(b'POST /upload/ HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n')
time.sleep(0.2)
s.send(b'5\r\nhello\r\n')
time.sleep(0.2)
s.send(b'6\r\n world\r\n')
time.sleep(0.2)
s.send(b'0\r\n\r\n')
print(s.recv(4096).decode())
s.close()
"
# expect: 201 — parser must accumulate chunks across recv calls
```

---

## CGI Advanced Tests

### CGI with query string (GET)
```bash
# basic query string
curl "http://localhost:8080/cgi-bin/hello.php?name=mehdi"

# multiple params
curl "http://localhost:8080/cgi-bin/hello.php?a=1&b=hello%20world&c=42"

# calculator CGI
curl "http://localhost:8080/cgi-bin/calculator.php?a=10&b=5&op=add"
```

### CGI POST — form data
```bash
curl -X POST \
     -H "Content-Type: application/x-www-form-urlencoded" \
     --data "name=mehdi&score=100" \
     http://localhost:8080/cgi-bin/hello.php
```

### CGI environment variables (verify via echo script)
```bash
# a PHP script that prints all env vars — good for debugging
curl "http://localhost:8080/cgi-bin/hello.php?debug=1"
# should show: SERVER_NAME, REQUEST_METHOD, QUERY_STRING, PATH_INFO, SCRIPT_FILENAME, etc.
```

### CGI timeout
```bash
# infinite loop — must return 504 after CGI_TIMEOUT_SEC (5s)
time curl --max-time 10 http://localhost:8080/cgi-bin/infinite.php
# real time should be ~5-6 seconds, response code 504
```

### Python CGI
```bash
curl http://localhost:8080/cgi-bin/py/hello.py
curl "http://localhost:8080/cgi-bin/py/hello.py?name=mehdi"
curl -X POST --data "hello" http://localhost:8080/cgi-bin/py/hello.py
```

---

## Virtual Hosting

```bash
# localhost on 8080 — main site
curl -v http://localhost:8080/

# site1.local on 8081
curl -v --resolve site1.local:8081:127.0.0.1 http://site1.local:8081/

# site2.local on 8081 — different content
curl -v --resolve site2.local:8081:127.0.0.1 http://site2.local:8081/

# send wrong Host header — gets first block on that port
curl -v -H "Host: nobody.local" http://localhost:8081/

# no Host header — 400 Bad Request (RFC 7230 §5.4)
printf "GET / HTTP/1.1\r\n\r\n" | nc localhost 8080 | head -1
```

---

## Keep-Alive

```bash
# curl uses keep-alive by default in HTTP/1.1 — one TCP connection, multiple requests
curl -v --http1.1 \
     http://localhost:8080/ \
     http://localhost:8080/browse/ \
     http://localhost:8080/old/
# all 3 requests go over one TCP connection
# expect: 200, 200, 301

# explicit Connection: close — server closes after one request
curl -v -H "Connection: close" http://localhost:8080/
# expect: Connection: close in response
```

---

## Quick Status Check — One-Liners

Run these all at once to verify your server is working:

```bash
echo "=== Status sweep ==="
curl -s -o /dev/null -w "GET /          → %{http_code}\n" http://localhost:8080/
curl -s -o /dev/null -w "GET /missing   → %{http_code}\n" http://localhost:8080/missing
curl -s -o /dev/null -w "GET /browse/   → %{http_code}\n" http://localhost:8080/browse/
curl -s -o /dev/null -w "GET /old/      → %{http_code}\n" http://localhost:8080/old/
curl -s -o /dev/null -w "DEL /         → %{http_code}\n" -X DELETE http://localhost:8080/
curl -s -o /dev/null -w "PATCH /       → %{http_code}\n" -X PATCH http://localhost:8080/
curl -s -o /dev/null -w "POST /upload/ → %{http_code}\n" -X POST -H "Content-Type: text/plain" --data "x" http://localhost:8080/upload/
curl -s -o /dev/null -w "CGI PHP      → %{http_code}\n" http://localhost:8080/cgi-bin/hello.php
curl -s -o /dev/null -w "CGI PY       → %{http_code}\n" http://localhost:8080/cgi-bin/py/hello.py
```

Expected output:
```
GET /          → 200
GET /missing   → 404
GET /browse/   → 200
GET /old/      → 301
DEL /         → 405
PATCH /       → 501
POST /upload/ → 201
CGI PHP      → 200
CGI PY       → 200
```

---

## Bonus

### [B1] Cookies
```bash
# send request, save cookie
curl -v -c cookies.txt http://localhost:8080/cgi-bin/session.php

# next request — send cookie back
curl -v -b cookies.txt http://localhost:8080/cgi-bin/session.php
# server should recognize the session

# -c saves cookies, -b sends them on next request
```

---

## Docker

```bash
# drop into bash instead of starting server
docker run -it --rm -p 8080:8080 webserv-man /bin/bash

# inside container — start server manually
./webserv config/eval_default.conf

# server running + shell at the same time
# terminal 1 — start container (server runs)
docker run -it --rm -p 8080:8080 webserv-man

# terminal 2 — shell into the same container
docker exec -it $(docker ps -q) /bin/bash

# test from outside container (macOS host)
curl http://localhost:8080/
```
