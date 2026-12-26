# Manual Testing Guide — webserv Tests 20–33

For each test you can run manually with `curl` to verify whether the issue is in the server or in the test script.

Start the server first:
```bash
./webserv config/eval_default.conf
```

Then in another terminal, run each test below.

---

## TEST 20 — Non-blocking GET while CGI runs

**Purpose:** Server must serve other requests while a CGI is mid-execution (Approach B).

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

**Manual test:**
```bash
time curl -s -o /dev/null -w "%{http_code}\n" http://localhost:8080/cgi-bin/infinite.php
```

**Expected:** Returns `504` after ~5 seconds.

**Then:**
```bash
curl http://localhost:8080/
```

**Expected:** `200`. Server must still be alive after the timeout.

---

## TEST 22 — 3 concurrent CGI requests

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

**If hangs:** Test individually first to confirm hello.php works:
```bash
curl http://localhost:8080/cgi-bin/hello.php?id=1
```

---

## TEST 23 — Large CGI output >64KB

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

**Expected:** Output is `204800`. If it shows fewer bytes, the parent is not draining the pipe (64KB pipe buffer issue).

---

## TEST 24 — POST body to CGI stdin (THE FAILING ONE)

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

**Manual test:**
```bash
siege -b -c 10 -t 15S http://localhost:8080/empty.html
```

**Expected:** Last line shows `Availability: 99.50 %` or higher.

**If lower:** Some requests are dropped. Look for cases where `closeClient()` is called for healthy connections, or where partial sends are not retried correctly.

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

**Expected:** Returns 200 in **<2 seconds**. If it takes 30+ seconds, the server is not closing the connection (it's waiting for more data).

---

## TEST 31 — Unknown Host falls back to default

**Manual test:**
```bash
curl -s -o /dev/null -w "%{http_code}\n" -H "Host: nosuchserver.invalid" http://localhost:8080/
```

**Expected:** `200`. Server picks the first server block for the port when Host doesn't match any server_name.

---

## TEST 32 — Chunked POST to /upload/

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

**If it fails:** Mehdi's parser is not handling chunked POST to non-CGI paths. Check `parseBody` — does it call `unchunkBody` before the path is known?

---

## TEST 33 — Empty POST body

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

**Expected:** First returns 200, second returns 201 with a 0-byte file at www/upload/empty.txt.

---

## Quick diagnostic flow when a test fails

1. **Run the test manually with curl** — does it really fail, or is the test script wrong?
2. **Run with `-v` for verbose output** — see exactly what's sent and received.
3. **Run with the server in foreground** (no `>/dev/null 2>&1 &`) — see server logs in real time.
4. **Add temporary `cerr` logs** in the server code to trace the request path.
5. **Compare with `nginx`** — if nginx behaves the same way, your server is probably correct.
