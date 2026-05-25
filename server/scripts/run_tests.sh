#!/usr/bin/env bash
cd "$(dirname "$0")/.."
# Run all webserv tests from project root
# Usage: ./run_tests.sh
# GOOOD LUCK THEN webserv 2.0 
set -e
cd "$(dirname "$0")"

echo "========================================"
echo "Building project..."
echo "========================================"
make re -s

echo ""
echo "========================================"
echo "TEST 1: router_test (Tester.cpp)"
echo "========================================"
c++ -Wall -Wextra -Werror -std=c++98 \
  tests/Tester.cpp \
  src/router/Router.cpp \
  src/executor/Executor.cpp \
  src/response/ResponseBuilder.cpp \
  src/cgi/CGI.cpp \
  -I./include -o /tmp/router_test && /tmp/router_test
echo "router_test exit: $?"

echo ""
echo "========================================"
echo "TEST 2: cgi_test"
echo "========================================"
c++ -Wall -Wextra -Werror -std=c++98 \
  tests/cgi_test.cpp \
  src/cgi/CGI.cpp \
  src/executor/Executor.cpp \
  src/response/ResponseBuilder.cpp \
  src/router/Router.cpp \
  -I./include -o /tmp/cgi_test && /tmp/cgi_test
echo "cgi_test exit: $?"

echo ""
echo "========================================"
echo "TEST 3: test_basic.py (needs server running)"
echo "========================================"
./webserv config/eval_default.conf &
SERVER_PID=$!
sleep 1
python3 tests/test_basic.py
PY_EXIT=$?
kill $SERVER_PID 2>/dev/null || true
wait $SERVER_PID 2>/dev/null || true
echo "test_basic.py exit: $PY_EXIT"

echo ""
echo "========================================"
echo "TEST 4: curl integration tests"
echo "========================================"

BASE="http://127.0.0.1:8080"
PASS=0
FAIL=0

check() {
  local name="$1"
  local expected="$2"
  local actual="$3"
  if [ "$actual" = "$expected" ]; then
    echo "  [PASS] $name  ($actual)"
    PASS=$((PASS + 1))
  else
    echo "  [FAIL] $name  (expected $expected, got $actual)"
    FAIL=$((FAIL + 1))
  fi
}

# ── Verbose check helper ─────────────────────────────────────────────────────
# Prints [REQ] METHOD /path -> code so each step is visible in the terminal.
# Usage: vcheck "description" "expected_code" "actual_code" "METHOD" "/path"
vcheck() {
    local desc="$1"
    local expected="$2"
    local actual="$3"
    local method="$4"
    local path="$5"

    if [ "$actual" = "$expected" ]; then
        echo "  [REQ] $method $path -> $actual  [PASS] $desc"
        PASS=$((PASS + 1))
    else
        echo "  [REQ] $method $path -> $actual  [FAIL] $desc (expected $expected)"
        FAIL=$((FAIL + 1))
    fi
}

# start server
./webserv config/eval_default.conf &
CURL_PID=$!
sleep 1

# Static
check "GET /" "200" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/)"
check "GET /empty.html" "200" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/empty.html)"
check "GET /doesnotexist" "404" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/doesnotexist)"

# Error page previews
check "GET /errors/403.html" "200" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/errors/403.html)"
check "GET /errors/404.html" "200" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/errors/404.html)"
check "GET /errors/405.html" "200" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/errors/405.html)"

# Trigger real 403
touch ./www/site1/secret_noperm.txt && chmod 000 ./www/site1/secret_noperm.txt
check "GET /secret_noperm.txt 403" "403" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/secret_noperm.txt)"
chmod 644 ./www/site1/secret_noperm.txt && rm -f ./www/site1/secret_noperm.txt

# Method guards
check "DELETE / → 405" "405" "$(curl -s -o /dev/null -w "%{http_code}" -X DELETE $BASE/)"
check "PUT / → 501" "501" "$(curl -s -o /dev/null -w "%{http_code}" -X PUT $BASE/)"
check "PATCH / → 501" "501" "$(curl -s -o /dev/null -w "%{http_code}" -X PATCH $BASE/)"

# Autoindex
check "GET /browse/" "200" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/browse/)"
check "GET /upload/" "200" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/upload/)"
check "GET /cgi-bin/" "200" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/cgi-bin/)"

# Upload / Delete
check "POST /upload/ → 201" "201" "$(curl -s -o /dev/null -w "%{http_code}" -X POST $BASE/upload/ \
  -H 'Content-Disposition: attachment; filename="curl_test.txt"' -d "hello")"
check "DELETE /upload/curl_test.txt → 204" "204" "$(curl -s -o /dev/null -w "%{http_code}" -X DELETE $BASE/upload/curl_test.txt)"
check "DELETE missing → 404" "404" "$(curl -s -o /dev/null -w "%{http_code}" -X DELETE $BASE/upload/ghost.txt)"

# Body too large → 413
BIG=$(python3 -c "import sys; sys.stdout.write('x' * 11000001)")
check "POST body > 10MB → 413" "413" "$(echo "$BIG" | curl -s -o /dev/null -w "%{http_code}" \
  -X POST $BASE/upload/ -H 'Content-Disposition: attachment; filename="big.txt"' --data-binary @-)"

# 411
check "POST no Content-Length → 411" "411" "$(python3 -c "
import socket
s = socket.socket()
s.settimeout(3)
s.connect(('127.0.0.1', 8080))
s.sendall(b'POST /upload/ HTTP/1.1\r\nHost: localhost\r\n\r\n')
r = s.recv(4096)
s.close()
print(r.decode().split()[1])
" 2>/dev/null)"

# CGI
check "GET /cgi-bin/hello.php" "200" "$(curl -s -o /dev/null -w "%{http_code}" "$BASE/cgi-bin/hello.php?name=42")"
check "POST /cgi-bin/hello.php" "200" "$(curl -s -o /dev/null -w "%{http_code}" -X POST $BASE/cgi-bin/hello.php \
  -H "Content-Type: application/x-www-form-urlencoded" -d "user=mehdi")"
check "GET /cgi-bin/hello.py" "200" "$(curl -s -o /dev/null -w "%{http_code}" "$BASE/cgi-bin/hello.py?lang=python")"
check "CGI crash → 502" "502" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/cgi-bin/crash.php)"
check "CGI timeout → 504" "504" "$(curl -s -o /dev/null -w "%{http_code}" --max-time 10 $BASE/cgi-bin/infinite.php)"

# Redirect
check "GET /old/ → 301" "301" "$(curl -s -o /dev/null -w "%{http_code}" $BASE/old/)"

# Response headers
HDR=$(curl -s -I $BASE/)
echo "$HDR" | grep -q "Server: webserv/1.0" && {
  echo "  [PASS] Header: Server: webserv/1.0"
  PASS=$((PASS + 1))
} || {
  echo "  [FAIL] Header: Server: webserv/1.0 missing"
  FAIL=$((FAIL + 1))
}
echo "$HDR" | grep -q "Date:" && {
  echo "  [PASS] Header: Date present"
  PASS=$((PASS + 1))
} || {
  echo "  [FAIL] Header: Date missing"
  FAIL=$((FAIL + 1))
}
echo "$HDR" | grep -q "Content-Length:" && {
  echo "  [PASS] Header: Content-Length present"
  PASS=$((PASS + 1))
} || {
  echo "  [FAIL] Header: Content-Length missing"
  FAIL=$((FAIL + 1))
}

# HTTP/1.1 version
VER=$(curl -s -I --http1.1 $BASE/ | head -1 | awk '{print $1}')
[ "$VER" = "HTTP/1.1" ] && {
  echo "  [PASS] Response is HTTP/1.1"
  PASS=$((PASS + 1))
} || {
  echo "  [FAIL] Response version wrong: $VER"
  FAIL=$((FAIL + 1))
}

# Multi-port
check "GET :8081/ -> 200" "200" "$(curl -s -o /dev/null -w "%{http_code}" http://127.0.0.1:8081/)"

# Virtual host via --resolve (eval_sheet line 88)
check "Virtual host example.com -> 200" "200" "$(curl -s -o /dev/null -w "%{http_code}" \
  --resolve "example.com:8080:127.0.0.1" http://example.com:8080/ 2>/dev/null || echo 000)"

# Allow header present on 405 (RFC 7231 §6.5.5 — eval checks with curl -v)
ALLOW_HDR=$(curl -s -i -X DELETE http://127.0.0.1:8080/ | grep -i "^Allow:")
if [ -n "$ALLOW_HDR" ]; then
  echo "  [PASS] Allow header present on 405: $ALLOW_HDR"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] Allow header MISSING on 405 DELETE /"
  FAIL=$((FAIL + 1))
fi

# Content-Length accuracy: header value must equal actual body bytes
CL_CHECK=$(curl -s http://127.0.0.1:8080/ | wc -c)
CL_HDR=$(curl -s -i http://127.0.0.1:8080/ | grep -i "^Content-Length:" | awk '{print $2}' | tr -d '\r')
if [ "$CL_CHECK" = "$CL_HDR" ]; then
  echo "  [PASS] Content-Length matches actual body ($CL_HDR bytes)"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] Content-Length mismatch: header=$CL_HDR actual=$CL_CHECK"
  FAIL=$((FAIL + 1))
fi

# 204 DELETE — no body and no Content-Length (RFC 7230 §3.3)
touch ./www/upload/del_check.txt && chmod 644 ./www/upload/del_check.txt
DEL204=$(curl -s -i -X DELETE http://127.0.0.1:8080/upload/del_check.txt 2>/dev/null)
echo "$DEL204" | grep -q "HTTP/1.1 204" && {
  echo "  [PASS] DELETE returns 204"
  PASS=$((PASS + 1))
} || {
  echo "  [FAIL] DELETE did not return 204"
  FAIL=$((FAIL + 1))
}
echo "$DEL204" | grep -qi "Content-Length" && {
  echo "  [FAIL] 204 response has Content-Length (should not)"
  FAIL=$((FAIL + 1))
} || {
  echo "  [PASS] 204 has no Content-Length"
  PASS=$((PASS + 1))
}

# Path traversal blocked (eval security check)
check "Path traversal blocked -> 404" "404" "$(curl -s -o /dev/null -w "%{http_code}" "http://127.0.0.1:8080/../../etc/passwd")"

# Unknown method -> 501 (eval_sheet line 101)
check ".. UNKNOWN method -> 501" "501" "$(curl -s -o /dev/null -w "%{http_code}" -X FOOBAR http://127.0.0.1:8080/)"

kill $CURL_PID 2>/dev/null || true
wait $CURL_PID 2>/dev/null || true

echo ""
echo "  PASS=$PASS  FAIL=$FAIL  TOTAL=$((PASS + FAIL))"
echo "========================================"

echo ""
echo "========================================"
echo "TEST 5: Siege stress test (eval_sheet — availability >= 99.5%)"
echo "========================================"
pkill -9 webserv || true; pkill -9 valgrind || true
./webserv config/eval_default.conf >/dev/null 2>&1 &
SIEGE_PID=$!
sleep 2

# Check if server actually started
if ! kill -0 $SIEGE_PID 2>/dev/null; then
  echo "  [FAIL] Server failed to start for Siege test"
  FAIL=$((FAIL + 1))
else
  echo "  [INFO] Wave 1: Moderate Load (concurrency 10, 15S)"
  # We remove -q so you can see the progress, but capture for the report
  SIEGE_OUT1=$(siege -b -t 15S -c 10 http://127.0.0.1:8080/empty.html 2>&1)
  echo "$SIEGE_OUT1" | grep -E "Availability|Successful transactions|Failed transactions" || echo "  [WARN] Siege Wave 1 failed"

  echo "  [INFO] Wave 2: High Load (concurrency 50, 15S)"
  SIEGE_OUT2=$(siege -b -t 15S -c 50 http://127.0.0.1:8080/empty.html 2>&1)
  echo "$SIEGE_OUT2" | grep -E "Availability|Successful transactions|Failed transactions" || echo "  [WARN] Siege Wave 2 failed"

  kill $SIEGE_PID 2>/dev/null || true
  wait $SIEGE_PID 2>/dev/null || true
fi

# Parse availability from the high-load test
AVAIL=$(echo "$SIEGE_OUT2" | grep -i "Availability" | grep -o '[0-9]*\.[0-9]*' | head -1)
if [ -z "$AVAIL" ]; then
  echo "  [WARN] Could not parse Availability from siege output"
else
  PASS_SIEGE=$(awk "BEGIN { print ($AVAIL >= 99.5) ? 1 : 0 }")
  if [ "$PASS_SIEGE" = "1" ]; then
    echo "  [PASS] Siege availability: ${AVAIL}% >= 99.5%"
  else
    echo "  [FAIL] Siege availability: ${AVAIL}% < 99.5% (Non-blocking I/O issues?)"
  fi
fi

echo ""
echo "========================================"
echo "TEST 6: 42 Automated Tester Critical Logic"
echo "========================================"
./webserv config/tester.conf >/dev/null 2>&1 &
TESTER_PID=$!
sleep 1

check "Tester: POST /post_body (size 0)" "201" "$(curl -s -o /dev/null -w "%{http_code}" -X POST $BASE/post_body -d "")"
check "Tester: POST non-existent CGI (.bla)" "200" "$(curl -s -o /dev/null -w "%{http_code}" -X POST $BASE/directory/youpla.bla -d "hello")"

# This 100MB test will likely HANG on the main branch due to the O(N^2) chunked parser bug and pipe limit!
# We set a max-time of 10 seconds. If it times out, curl returns 000.
BIG_100MB=$(python3 -c "import sys; sys.stdout.write('x' * 100000000)")
echo "  [INFO] Running 100MB POST to CGI... (this might hang for 5+ minutes without the fixes!)"
check "Tester: POST 100MB Chunked to CGI" "200" "$(echo "$BIG_100MB" | curl -s -o /dev/null -w "%{http_code}" --max-time 15 -X POST -H 'Transfer-Encoding: chunked' $BASE/directory/youpi.bla --data-binary @- || echo "TIMEOUT")"

kill $TESTER_PID 2>/dev/null || true
wait $TESTER_PID 2>/dev/null || true

echo ""
echo "========================================"
TEST_VALGRIND="TEST 7: Memory Leak Check (Valgrind)"
echo "$TEST_VALGRIND"
echo "========================================"
if ! command -v valgrind &>/dev/null; then
  echo "  [SKIP] Valgrind not installed"
else
  valgrind --leak-check=full --log-file=valgrind_tmp.log ./webserv config/eval_default.conf >/dev/null 2>&1 &
  VAL_PID=$!
  sleep 2
  curl -s http://127.0.0.1:8080/ >/dev/null
  kill -INT $VAL_PID
  sleep 3
  if grep -q "in use at exit: 0 bytes in 0 blocks" valgrind_tmp.log || grep -q "definitely lost: 0 bytes" valgrind_tmp.log; then
    echo -e "  \e[32m[PASS]\e[0m No memory leaks detected"
  else
    echo -e "  \e[31m[FAIL]\e[0m Memory leaks found! Check valgrind_tmp.log"
    exit 1
  fi
  rm -f valgrind_tmp.log
fi

echo ""
echo "========================================"
echo "TEST 8: Final Robustness & Fixes Verification"
echo "========================================"
./webserv config/tester.conf >/dev/null 2>&1 &
FIX_PID=$!
sleep 1

# FIX 2: Abrupt close (sent == 0 check)
python3 -c "
import socket, time
s = socket.socket()
s.connect(('127.0.0.1', 8080))
s.send(b'GET / HTTP/1.1\r\nHost: localhost\r\n\r\n')
s.close()
"
check "Fix 2: Server survival after abrupt close" "200" "$(curl -s -o /dev/null -w "%{http_code}" http://127.0.0.1:8080/)"

# FIX 3: Keep-alive dispatch logic
check "Fix 3: Keep-alive double-request dispatch" "200" "$(curl -s -o /dev/null -w "%{http_code}" --http1.1 -H 'Connection: keep-alive' $BASE/ $BASE/ | tail -1)"

# FIX 4: Virtual host resolution (fd_to_server_idx map)
# Port 8080 first config is site1, but we request site2.local
check "Fix 4: Virtual Host site2 on port 8080" "200" "$(curl -s -o /dev/null -w "%{http_code}" -H 'Host: site2.local' http://127.0.0.1:8080/)"

# FIX 6: Allow header on 405
if curl -s -i -X DELETE http://127.0.0.1:8080/ | grep -qi "Allow:"; then
  echo "  [PASS] Fix 6: Allow header present on 405"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] Fix 6: Allow header missing on 405"
  FAIL=$((FAIL + 1))
fi

kill $FIX_PID 2>/dev/null || true
wait $FIX_PID 2>/dev/null || true

echo "========================================"
echo "TEST 9: Request-Line Parsing (RFC 7230 §3.1.1)"
echo "========================================"
./webserv config/eval_default.conf >/dev/null 2>&1 &
RL_PID=$!
sleep 1

# 1. Valid request -> 200
check "Valid GET /" "200" "$(curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/)"

# 2. URI too long (> 8192 chars) -> 414
check "URI too long (>8192)" "414" "$(curl -s -o /dev/null -w "%{http_code}" "http://localhost:8080/$(python3 -c 'print("a"*8193)')")"

# 3. Tab in request line -> 400
check "Tab in request line" "400" "$(python3 -c "
import socket
s = socket.socket()
s.settimeout(2)
s.connect(('127.0.0.1', 8080))
s.sendall(b'GET\t/index.html HTTP/1.1\r\nHost: localhost\r\n\r\n')
print(s.recv(1024).decode().split()[1])
s.close()
" 2>/dev/null)"

# 4. Double space in request line -> 400
check "Double space in request line" "400" "$(python3 -c "
import socket
s = socket.socket()
s.settimeout(2)
s.connect(('127.0.0.1', 8080))
s.sendall(b'GET  /index.html HTTP/1.1\r\nHost: localhost\r\n\r\n')
print(s.recv(1024).decode().split()[1])
s.close()
" 2>/dev/null)"

# 5. Unknown method PUT -> 501
check "Unknown method PUT -> 501" "501" "$(curl -s -o /dev/null -w "%{http_code}" -X PUT http://localhost:8080/)"

kill $RL_PID 2>/dev/null || true
wait $RL_PID 2>/dev/null || true

echo "========================================"
echo "TEST 10: CGI Timeout & Concurrency"
echo "========================================"
pkill -9 webserv || true; pkill -9 valgrind || true
./webserv config/eval_default.conf >/dev/null 2>&1 &
CON_PID=$!
sleep 1

# 1. 504 Timeout Check
check "CGI Timeout -> 504" "504" "$(curl -s -o /dev/null -w "%{http_code}" --max-time 10 http://localhost:8080/cgi-bin/infinite.php)"

# 2. Non-blocking Check (Double-curl)
(curl -s http://localhost:8080/cgi-bin/infinite.php >/dev/null &)
sleep 0.5
START_TIME=$(date +%s)
check "Non-blocking while CGI loops" "200" "$(curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/)"
END_TIME=$(date +%s)
ELAPSED=$((END_TIME - START_TIME))

if [ $ELAPSED -lt 2 ]; then
  echo "  [PASS] Server was non-blocking ($ELAPSED seconds)"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] Server BLOCKED for $ELAPSED seconds (CGI is still synchronous!)"
  FAIL=$((FAIL + 1))
fi

kill $CON_PID 2>/dev/null || true
wait $CON_PID 2>/dev/null || true

echo "========================================"
echo "TEST 11: Team Bug-Fix Verification"
echo "========================================"
pkill -9 webserv || true; pkill -9 valgrind || true
./webserv config/eval_default.conf >/dev/null 2>&1 &
FIXES_PID=$!
sleep 1

# 1. BUG-1: CGI environment correctly built
if curl -s "http://localhost:8080/cgi-bin/hello.php" | grep -q "REQUEST_METHOD"; then
  echo "  [PASS] BUG-1: CGI environment correctly built"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] BUG-1: CGI environment missing or script failed"
  FAIL=$((FAIL + 1))
fi

# 2. BUG-4: Large POST to CGI (>64KB)
LARGE_POST=$(python3 -c "print('x'*128000)")
check "BUG-4: Large POST (>64KB) to CGI" "200" "$(echo "$LARGE_POST" | curl -s -o /dev/null -w "%{http_code}" -X POST http://localhost:8080/cgi-bin/hello.php -d @-)"

# 3. BUG-5: Duplicate Content-Length in CGI
DUMP_HDRS=$(curl -s -i http://localhost:8080/cgi-bin/hello.php | grep -i "Content-Length" | wc -l)
if [ "$DUMP_HDRS" = "1" ]; then
  echo "  [PASS] BUG-5: No duplicate Content-Length headers"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] BUG-5: Duplicate Content-Length headers found"
  FAIL=$((FAIL + 1))
fi

kill $FIXES_PID 2>/dev/null || true
wait $FIXES_PID 2>/dev/null || true

echo "========================================"
echo "TEST 12: Extreme 100MB POST Stress Test"
echo "========================================"
pkill -9 webserv || true; pkill -9 valgrind || true
./webserv config/tester.conf >/dev/null 2>&1 &
BIG_PID=$!
sleep 1

# Generate 100MB file if it doesn't exist
if [ ! -f "100mb.bin" ]; then
  echo "  [INFO] Generating 100MB test file..."
  head -c 100M </dev/urandom >100mb.bin
fi

START_100=$(date +%s)
# max-time 30s to allow for slower environments, but should take < 10s
check "POST 100MB to CGI" "200" "$(curl -s -o /dev/null -w "%{http_code}" --max-time 30 -X POST -H 'Transfer-Encoding: chunked' http://localhost:8080/directory/youpi.bla --data-binary @100mb.bin)"
END_100=$(date +%s)
DIFF_100=$((END_100 - START_100))

if [ $DIFF_100 -lt 15 ]; then
  echo "  [PASS] 100MB upload was efficient ($DIFF_100 seconds)"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] 100MB upload was too slow ($DIFF_100 seconds) - O(N^2) parser bug?"
  FAIL=$((FAIL + 1))
fi

kill $BIG_PID 2>/dev/null || true
wait $BIG_PID 2>/dev/null || true

echo ""
echo "# ─────────────────────────────────────────────────────────────────────────────
# TEST 27 — Custom error page body verification
# Subject: error_page directive must serve the custom HTML body.
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "========================================"
echo "TEST 27: Custom error page body verification"
echo "========================================"

./webserv config/eval_default.conf >/dev/null 2>&1 &
T27_PID=$!
sleep 1

# Create a custom 404 page with a unique marker
mkdir -p www/errors
echo "<html><body><h1>CUSTOM_404_MARKER_X9Q</h1></body></html>" > www/errors/404.html

T27_RESP=$(curl -s http://127.0.0.1:8080/this_does_not_exist)
T27_CODE=$(curl -s -o /dev/null -w "%{http_code}" http://127.0.0.1:8080/this_does_not_exist)

echo "  [REQ] GET /this_does_not_exist -> $T27_CODE"

if [ "$T27_CODE" = "404" ] && echo "$T27_RESP" | grep -q "CUSTOM_404_MARKER_X9Q"; then
    echo "  [PASS] TEST 27: 404 served custom error page body"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] TEST 27: 404 did not serve custom body (got code $T27_CODE)"
    FAIL=$((FAIL + 1))
fi

kill $T27_PID 2>/dev/null; wait $T27_PID 2>/dev/null

# ─────────────────────────────────────────────────────────────────────────────
# TEST 28 — Method case sensitivity (RFC 7230 §3.1.1: methods are case-sensitive)
# Lowercase "get" must NOT be treated as GET.
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "========================================"
echo "TEST 28: Method case sensitivity (lowercase 'get' must fail)"
echo "========================================"

./webserv config/eval_default.conf >/dev/null 2>&1 &
T28_PID=$!
sleep 1

T28_CODE=$(printf "get / HTTP/1.1\r\nHost: localhost\r\n\r\n" \
    | nc -w 2 127.0.0.1 8080 | head -1 | awk '{print $2}')

echo "  [REQ] get / (lowercase) -> $T28_CODE"

if [ "$T28_CODE" = "501" ] || [ "$T28_CODE" = "400" ]; then
    echo "  [PASS] TEST 28: lowercase 'get' rejected ($T28_CODE)"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] TEST 28: lowercase 'get' returned $T28_CODE (expected 501 or 400)"
    FAIL=$((FAIL + 1))
fi

kill $T28_PID 2>/dev/null; wait $T28_PID 2>/dev/null

# ─────────────────────────────────────────────────────────────────────────────
# TEST 29 — Invalid HTTP version (RFC 7230: server MUST return 505 if not 1.1)
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "========================================"
echo "TEST 29: Invalid HTTP version (HTTP/2.0 -> 505)"
echo "========================================"

./webserv config/eval_default.conf >/dev/null 2>&1 &
T29_PID=$!
sleep 1

T29_CODE=$(printf "GET / HTTP/2.0\r\nHost: localhost\r\n\r\n" \
    | nc -w 2 127.0.0.1 8080 | head -1 | awk '{print $2}')

echo "  [REQ] GET / HTTP/2.0 -> $T29_CODE"

if [ "$T29_CODE" = "505" ]; then
    echo "  [PASS] TEST 29: HTTP/2.0 rejected with 505"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] TEST 29: HTTP/2.0 returned $T29_CODE (expected 505)"
    FAIL=$((FAIL + 1))
fi

# Also test HTTP/1.0
T29B_CODE=$(printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" \
    | nc -w 2 127.0.0.1 8080 | head -1 | awk '{print $2}')

echo "  [REQ] GET / HTTP/1.0 -> $T29B_CODE"

if [ "$T29B_CODE" = "505" ]; then
    echo "  [PASS] TEST 29b: HTTP/1.0 rejected with 505"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] TEST 29b: HTTP/1.0 returned $T29B_CODE (expected 505)"
    FAIL=$((FAIL + 1))
fi

kill $T29_PID 2>/dev/null; wait $T29_PID 2>/dev/null

# ─────────────────────────────────────────────────────────────────────────────
# TEST 30 — Connection: close behavior
# Server MUST close the connection after sending response when client
# requested Connection: close (RFC 7230 §6.6).
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "========================================"
echo "TEST 30: Connection: close behavior"
echo "========================================"

./webserv config/eval_default.conf >/dev/null 2>&1 &
T30_PID=$!
sleep 1

# Send request with Connection: close, server should close FD after response.
# If server keeps connection open, nc waits for full timeout (3s).
# If server closes, nc returns immediately.
T30_START=$(date +%s)
T30_RESP=$(printf "GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n" \
    | nc -w 5 127.0.0.1 8080)
T30_END=$(date +%s)
T30_ELAPSED=$((T30_END - T30_START))
T30_CODE=$(echo "$T30_RESP" | head -1 | awk '{print $2}')

echo "  [REQ] GET / (Connection: close) -> $T30_CODE in ${T30_ELAPSED}s"

if [ "$T30_CODE" = "200" ] && [ "$T30_ELAPSED" -lt 3 ]; then
    echo "  [PASS] TEST 30: server closed connection after response (${T30_ELAPSED}s)"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] TEST 30: code=$T30_CODE elapsed=${T30_ELAPSED}s (server may not be closing)"
    FAIL=$((FAIL + 1))
fi

kill $T30_PID 2>/dev/null; wait $T30_PID 2>/dev/null

# ─────────────────────────────────────────────────────────────────────────────
# TEST 31 — Default server fallback for unknown Host
# When Host: header doesn't match any server_name, first config for the
# port should be used (eval sheet line 88-91).
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "========================================"
echo "TEST 31: Default server fallback for unknown Host"
echo "========================================"

./webserv config/eval_default.conf >/dev/null 2>&1 &
T31_PID=$!
sleep 1

T31_CODE=$(curl -s -o /dev/null -w "%{http_code}" \
    -H "Host: nosuchserver.invalid" http://127.0.0.1:8080/)

echo "  [REQ] GET / (Host: nosuchserver.invalid) -> $T31_CODE"

if [ "$T31_CODE" = "200" ]; then
    echo "  [PASS] TEST 31: fell back to default server for unknown Host"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] TEST 31: returned $T31_CODE (expected 200 from default server)"
    FAIL=$((FAIL + 1))
fi

kill $T31_PID 2>/dev/null; wait $T31_PID 2>/dev/null

# ─────────────────────────────────────────────────────────────────────────────
# TEST 32 — Chunked POST to /upload/ directly (not just CGI)
# Subject: chunked Transfer-Encoding decoding required for POST to any
# location, not only CGI.
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "========================================"
echo "TEST 32: Chunked POST to /upload/ (not CGI)"
echo "========================================"

./webserv config/eval_default.conf >/dev/null 2>&1 &
T32_PID=$!
sleep 1

# Build a chunked request body manually:
# chunk1 size + CRLF + chunk1 data + CRLF + 0 + CRLF + CRLF
T32_REQ=$(printf 'POST /upload/ HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\nContent-Disposition: attachment; filename="chunked_test.txt"\r\n\r\n5\r\nHELLO\r\n6\r\n WORLD\r\n0\r\n\r\n')

T32_CODE=$(printf '%s' "$T32_REQ" | nc -w 3 127.0.0.1 8080 | head -1 | awk '{print $2}')

echo "  [REQ] POST /upload/ (chunked, 'HELLO WORLD') -> $T32_CODE"

if [ "$T32_CODE" = "201" ]; then
    # Verify file was actually written
    if [ -f "./www/upload/chunked_test.txt" ]; then
        T32_CONTENT=$(cat ./www/upload/chunked_test.txt)
        if [ "$T32_CONTENT" = "HELLO WORLD" ]; then
            echo "  [PASS] TEST 32: chunked POST decoded correctly to /upload/"
            PASS=$((PASS + 1))
        else
            echo "  [FAIL] TEST 32: file content wrong: '$T32_CONTENT' (expected 'HELLO WORLD')"
            FAIL=$((FAIL + 1))
        fi
        rm -f ./www/upload/chunked_test.txt
    else
        echo "  [FAIL] TEST 32: 201 returned but file not created"
        FAIL=$((FAIL + 1))
    fi
else
    echo "  [FAIL] TEST 32: returned $T32_CODE (expected 201)"
    FAIL=$((FAIL + 1))
fi

kill $T32_PID 2>/dev/null; wait $T32_PID 2>/dev/null

# ─────────────────────────────────────────────────────────────────────────────
# TEST 33 — Empty POST body (Content-Length: 0)
# Server must accept and process — no 411, no 400, no hang.
# ─────────────────────────────────────────────────────────────────────────────
echo ""
echo "========================================"
echo "TEST 33: Empty POST body (Content-Length: 0)"
echo "========================================"

./webserv config/eval_default.conf >/dev/null 2>&1 &
T33_PID=$!
sleep 1

T33_CODE=$(curl -s -o /dev/null -w "%{http_code}" --max-time 3 \
    -X POST -H "Content-Length: 0" http://127.0.0.1:8080/cgi-bin/hello.php)

echo "  [REQ] POST /cgi-bin/hello.php (Content-Length: 0) -> $T33_CODE"

if [ "$T33_CODE" = "200" ]; then
    echo "  [PASS] TEST 33: empty POST body accepted"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] TEST 33: returned $T33_CODE (expected 200)"
    FAIL=$((FAIL + 1))
fi

# Also test POST to /upload/ with empty body
T33B_CODE=$(curl -s -o /dev/null -w "%{http_code}" --max-time 3 \
    -X POST -H "Content-Length: 0" \
    -H 'Content-Disposition: attachment; filename="empty.txt"' \
    http://127.0.0.1:8080/upload/)

echo "  [REQ] POST /upload/ (Content-Length: 0) -> $T33B_CODE"

if [ "$T33B_CODE" = "201" ]; then
    echo "  [PASS] TEST 33b: empty file upload accepted"
    PASS=$((PASS + 1))
    rm -f ./www/upload/empty.txt
else
    echo "  [FAIL] TEST 33b: returned $T33B_CODE (expected 201)"
    FAIL=$((FAIL + 1))
fi

kill $T33_PID 2>/dev/null; wait $T33_PID 2>/dev/null

echo "========================================"
echo "ALL TESTS DONE"
echo "  TOTAL PASS: $PASS"
echo "  TOTAL FAIL: $FAIL"
echo "========================================"
