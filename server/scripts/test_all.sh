#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# scripts/test_all.sh  —  Webserv Unified Test Suite
#
# Covers: unit tests, HTTP integration, chunked encoding, request smuggling,
#         cookies, multipart/session, custom error pages, siege, valgrind.
#
# Usage:
#   ./scripts/test_all.sh                  # full suite
#   ./scripts/test_all.sh --skip-stress    # skip siege
#   ./scripts/test_all.sh --skip-valgrind  # skip valgrind
#   ./scripts/test_all.sh --skip-stress --skip-valgrind
#
# Server must NOT be running before this script starts.
# ─────────────────────────────────────────────────────────────────────────────
cd "$(dirname "$0")/.."

# ── Colors ────────────────────────────────────────────────────────────────────
G='\033[1;32m'; R='\033[1;31m'; Y='\033[1;33m'; B='\033[1;34m'; N='\033[0m'; D='\033[2m'

# ── Counters ──────────────────────────────────────────────────────────────────
PASS=0; FAIL=0; SKIP=0
SERVER_PID=""; BASE="http://127.0.0.1:8080"

# ── Args ──────────────────────────────────────────────────────────────────────
SKIP_STRESS=0; SKIP_VALGRIND=0
for arg in "$@"; do
  [ "$arg" = "--skip-stress"   ] && SKIP_STRESS=1
  [ "$arg" = "--skip-valgrind" ] && SKIP_VALGRIND=1
done

# ── Output helpers ────────────────────────────────────────────────────────────
pass() { echo -e "  ${G}[PASS]${N} $1"; PASS=$((PASS+1)); }
fail() { echo -e "  ${R}[FAIL]${N} $1"; FAIL=$((FAIL+1)); }
skip() { echo -e "  ${Y}[SKIP]${N} $1"; SKIP=$((SKIP+1)); }
info() { echo -e "  ${D}      $1${N}"; }

section() {
  echo ""
  printf "${B}━━━ %-54s━━━${N}\n" "$1 "
}

# check <desc> <expected_code> <actual_code>
check() {
  if [ "$2" = "$3" ]; then pass "$1 ($3)"
  else fail "$1 (want $2 got $3)"
  fi
}

# ── Server management ─────────────────────────────────────────────────────────
start_server() {
  local conf="${1:-config/eval_default.conf}"
  pkill -9 webserv 2>/dev/null; sleep 0.5
  ./webserv "$conf" >/dev/null 2>&1 &
  SERVER_PID=$!
  sleep 1
  if ! kill -0 "$SERVER_PID" 2>/dev/null; then
    fail "Server failed to start with $conf"; SERVER_PID=""; return 1
  fi
}

stop_server() {
  [ -n "$SERVER_PID" ] && { kill "$SERVER_PID" 2>/dev/null; wait "$SERVER_PID" 2>/dev/null; }
  pkill -9 webserv 2>/dev/null; sleep 0.3; SERVER_PID=""
}

# ── Helper: verify custom error page (not a bare hardcoded one-liner) ─────────
check_custom_page() {
  local desc="$1" resp="$2" want="$3"
  local code; code=$(printf '%s' "$resp" | head -1 | grep -o "[0-9][0-9][0-9]" | head -1)
  [ "$code" != "$want" ] && { fail "$desc (want $want got $code)"; return; }
  printf '%s' "$resp" | grep -q "^<html><body><h1>" \
    && { fail "$desc — hardcoded fallback page (not custom)"; return; }
  printf '%s' "$resp" | grep -qiE "DOCTYPE|<style|<meta" \
    && pass "$desc — custom page served" \
    || fail "$desc — response looks neither custom nor hardcoded"
}

# ── Cleanup ───────────────────────────────────────────────────────────────────
COOKIE_JAR=$(mktemp)
cleanup() {
  stop_server
  rm -f "$COOKIE_JAR" /tmp/router_test /tmp/cgi_test /tmp/webserv_qa_*.txt 2>/dev/null
  chmod 644 www/site1/index.html 2>/dev/null || true
  chmod 755 www/upload           2>/dev/null || true
  rm -f www/site1/secret.txt www/upload/curl_test.txt www/upload/del_check.txt \
        www/upload/empty.txt www/upload/chunked_test.txt www/upload/happy.txt \
        www/upload/eval_upload.txt /tmp/eval_upload.txt 2>/dev/null || true
}
trap cleanup EXIT INT TERM

# ═════════════════════════════════════════════════════════════════════════════
echo ""
echo -e "${B}╔══════════════════════════════════════════════════════════════╗${N}"
echo -e "${B}║        WEBSERV  —  UNIFIED TEST SUITE                       ║${N}"
echo -e "${B}╚══════════════════════════════════════════════════════════════╝${N}"

# ─────────────────────────────────────────────────────────────────────────────
section "1 · Build"
# ─────────────────────────────────────────────────────────────────────────────
if make re -s 2>&1; then
  pass "make re (C++98 -Wall -Wextra -Werror)"
else
  echo -e "  ${R}[ERROR]${N} Build failed — aborting."
  exit 1
fi

# ─────────────────────────────────────────────────────────────────────────────
section "2 · Unit Tests (no server needed)"
# ─────────────────────────────────────────────────────────────────────────────
if c++ -Wall -Wextra -Werror -std=c++98 \
    tests/Tester.cpp src/router/Router.cpp src/executor/Executor.cpp \
    src/response/ResponseBuilder.cpp src/cgi/CGI.cpp \
    -I./include -o /tmp/router_test 2>/dev/null \
  && /tmp/router_test >/dev/null 2>&1; then
  pass "Tester.cpp — router logic"
else
  fail "Tester.cpp — router logic"
fi

if c++ -Wall -Wextra -Werror -std=c++98 \
    tests/cgi_test.cpp src/cgi/CGI.cpp src/executor/Executor.cpp \
    src/response/ResponseBuilder.cpp src/router/Router.cpp \
    -I./include -o /tmp/cgi_test 2>/dev/null \
  && /tmp/cgi_test >/dev/null 2>&1; then
  pass "cgi_test.cpp — CGI env building"
else
  fail "cgi_test.cpp — CGI env building"
fi

# ─────────────────────────────────────────────────────────────────────────────
section "3 · HTTP Integration  (eval_default.conf · port 8080)"
# ─────────────────────────────────────────────────────────────────────────────
start_server config/eval_default.conf || { skip "Skipping HTTP section (server not starting)"; }

if [ -n "$SERVER_PID" ]; then

# 3a — raw socket suite (test_basic.py)
if python3 tests/test_basic.py >/tmp/webserv_qa_basic.txt 2>&1; then
  pass "test_basic.py — raw socket suite"
else
  fail "test_basic.py — $(grep '\[FAIL\]' /tmp/webserv_qa_basic.txt | head -3 | tr '\n' '|')"
fi

# 3b — Static files
check "GET /"             "200" "$(curl -s -o/dev/null -w"%{http_code}" $BASE/)"
check "GET /empty.html"   "200" "$(curl -s -o/dev/null -w"%{http_code}" $BASE/empty.html)"
check "GET /doesnotexist" "404" "$(curl -s -o/dev/null -w"%{http_code}" $BASE/doesnotexist)"

# 3c — Method guards
check "DELETE / → 405"  "405" "$(curl -s -o/dev/null -w"%{http_code}" -X DELETE  $BASE/)"
check "PUT    / → 501"  "501" "$(curl -s -o/dev/null -w"%{http_code}" -X PUT     $BASE/)"
check "PATCH  / → 501"  "501" "$(curl -s -o/dev/null -w"%{http_code}" -X PATCH   $BASE/)"
check "FOOBAR / → 501"  "501" "$(curl -s -o/dev/null -w"%{http_code}" -X FOOBAR  $BASE/)"

# 3d — Autoindex
check "GET /browse/"  "200" "$(curl -s -o/dev/null -w"%{http_code}" $BASE/browse/)"
check "GET /upload/"  "200" "$(curl -s -o/dev/null -w"%{http_code}" $BASE/upload/)"
check "GET /cgi-bin/" "200" "$(curl -s -o/dev/null -w"%{http_code}" $BASE/cgi-bin/)"

# 3e — 403 via chmod
touch ./www/site1/secret.txt && chmod 000 ./www/site1/secret.txt
check "GET unreadable file → 403" "403" "$(curl -s -o/dev/null -w"%{http_code}" $BASE/secret.txt)"
chmod 644 ./www/site1/secret.txt && rm -f ./www/site1/secret.txt

# 3f — Upload / Delete cycle
check "POST /upload/ → 201" "201" \
  "$(curl -s -o/dev/null -w"%{http_code}" -X POST $BASE/upload/ \
     -H 'Content-Disposition: attachment; filename="curl_test.txt"' -d "hello")"
check "DELETE /upload/curl_test.txt → 204" "204" \
  "$(curl -s -o/dev/null -w"%{http_code}" -X DELETE $BASE/upload/curl_test.txt)"
check "DELETE missing file → 404" "404" \
  "$(curl -s -o/dev/null -w"%{http_code}" -X DELETE $BASE/upload/ghost.txt)"

# 3g — Body limits
BIG=$(python3 -c "import sys; sys.stdout.write('x'*11000001)")
check "POST body > 10 MB → 413" "413" \
  "$(printf '%s' "$BIG" | curl -s -o/dev/null -w"%{http_code}" -X POST $BASE/upload/ \
     -H 'Content-Disposition: attachment; filename="big.txt"' --data-binary @-)"

check "POST no Content-Length → 411" "411" \
  "$(python3 - <<'PY' 2>/dev/null
import socket
s=socket.socket(); s.settimeout(3); s.connect(('127.0.0.1',8080))
s.sendall(b'POST /upload/ HTTP/1.1\r\nHost: localhost\r\n\r\n')
r=s.recv(4096); s.close(); print(r.decode().split()[1])
PY
)"

# 3h — CGI
check "GET  /cgi-bin/hello.php  → 200" "200" \
  "$(curl -s -o/dev/null -w"%{http_code}" "$BASE/cgi-bin/hello.php?name=42")"
check "POST /cgi-bin/hello.php  → 200" "200" \
  "$(curl -s -o/dev/null -w"%{http_code}" -X POST $BASE/cgi-bin/hello.php \
     -H "Content-Type: application/x-www-form-urlencoded" -d "user=mehdi")"
check "GET  /cgi-bin/py/hello.py → 200" "200" \
  "$(curl -s -o/dev/null -w"%{http_code}" "$BASE/cgi-bin/py/hello.py?lang=python")"
check "CGI crash (crash.php) → 502" "502" \
  "$(curl -s -o/dev/null -w"%{http_code}" $BASE/cgi-bin/crash.php)"
check "CGI timeout (infinite.php) → 504" "504" \
  "$(curl -s -o/dev/null -w"%{http_code}" --max-time 10 $BASE/cgi-bin/infinite.php)"

# 3i — Redirect
check "GET /old/ → 301" "301" "$(curl -s -o/dev/null -w"%{http_code}" $BASE/old/)"

# 3j — Response headers
HDR=$(curl -s -I $BASE/)
echo "$HDR" | grep -q "Server: webserv/1.0" \
  && pass "Header: Server: webserv/1.0" || fail "Header: Server: webserv/1.0 missing"
echo "$HDR" | grep -q "Date:" \
  && pass "Header: Date present"        || fail "Header: Date missing"
echo "$HDR" | grep -q "Content-Length:" \
  && pass "Header: Content-Length present" || fail "Header: Content-Length missing"

VER=$(curl -s -I --http1.1 $BASE/ | head -1 | awk '{print $1}')
[ "$VER" = "HTTP/1.1" ] && pass "Response protocol is HTTP/1.1" || fail "Response protocol wrong: $VER"

# 3k — Multi-port
check "GET :8081/ → 200" "200" \
  "$(curl -s -o/dev/null -w"%{http_code}" http://127.0.0.1:8081/)"

# 3l — Virtual host fallback (unknown Host → first config)
check "Unknown Host → fallback 200" "200" \
  "$(curl -s -o/dev/null -w"%{http_code}" -H "Host: nosuchserver.invalid" $BASE/)"

# 3m — Allow header on 405
if curl -s -i -X DELETE $BASE/ | grep -qi "^Allow:"; then
  pass "Allow header present on 405 response"
else
  fail "Allow header missing on 405 (RFC 7231 §6.5.5)"
fi

# 3n — Content-Length accuracy
CL_BODY=$(curl -s $BASE/ | wc -c | tr -d ' ')
CL_HDR=$(curl -s -i $BASE/ | grep -i "^Content-Length:" | awk '{print $2}' | tr -d '\r')
[ "$CL_BODY" = "$CL_HDR" ] \
  && pass "Content-Length header matches actual body ($CL_HDR bytes)" \
  || fail "Content-Length mismatch: header=$CL_HDR body=$CL_BODY"

# 3o — 204 DELETE (no body, no Content-Length per RFC 7230 §3.3)
touch ./www/upload/del_check.txt
DEL_RESP=$(curl -s -i -X DELETE $BASE/upload/del_check.txt)
echo "$DEL_RESP" | grep -q "HTTP/1.1 204" \
  && pass "DELETE returns 204 No Content" || fail "DELETE did not return 204"
echo "$DEL_RESP" | grep -qi "Content-Length" \
  && fail "204 response has Content-Length (RFC says none)" \
  || pass "204 response has no Content-Length"

# 3p — Path traversal
CODE_PT=$(curl -s -o/dev/null -w"%{http_code}" "http://127.0.0.1:8080/../../etc/passwd")
[ "$CODE_PT" != "200" ] \
  && pass "Path traversal blocked ($CODE_PT)" \
  || fail "Path traversal NOT blocked (returned 200)"

# ── RFC edge cases (tests 27-33) ──────────────────────────────────────────────

# T27: custom error page body served (not hardcoded)
T27_BODY=$(curl -s $BASE/this_does_not_exist)
T27_CODE=$(curl -s -o/dev/null -w"%{http_code}" $BASE/this_does_not_exist)
if [ "$T27_CODE" = "404" ] && printf '%s' "$T27_BODY" | grep -qiE "DOCTYPE|<style|<meta"; then
  pass "T27: 404 serves custom page body"
else
  fail "T27: 404 did not serve custom page (code=$T27_CODE)"
fi

# T28: method case sensitivity — "get" (lowercase) must be rejected
if command -v nc &>/dev/null; then
  T28=$(printf "get / HTTP/1.1\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8080 2>/dev/null | head -1 | awk '{print $2}')
  { [ "$T28" = "501" ] || [ "$T28" = "400" ]; } \
    && pass "T28: lowercase 'get' rejected with $T28" \
    || fail "T28: lowercase 'get' returned $T28 (want 400 or 501)"
else
  skip "T28: nc not found — skipping method case test"
fi

# T29: unsupported HTTP version
if command -v nc &>/dev/null; then
  T29=$(printf "GET / HTTP/2.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8080 2>/dev/null | head -1 | awk '{print $2}')
  [ "$T29" = "505" ] && pass "T29: HTTP/2.0 → 505" || fail "T29: HTTP/2.0 returned $T29 (want 505)"
  T29B=$(printf "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n" | nc -w 2 127.0.0.1 8080 2>/dev/null | head -1 | awk '{print $2}')
  [ "$T29B" = "505" ] && pass "T29b: HTTP/1.0 → 505" || fail "T29b: HTTP/1.0 returned $T29B (want 505)"
else
  skip "T29: nc not found — skipping HTTP version test"
fi

# T30: Connection: close — server must close after response
if command -v nc &>/dev/null; then
  T30_START=$(date +%s)
  T30_RESP=$(printf "GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n" | nc -w 5 127.0.0.1 8080 2>/dev/null)
  T30_END=$(date +%s); T30_ELAPSED=$((T30_END-T30_START))
  T30_CODE=$(printf '%s' "$T30_RESP" | head -1 | awk '{print $2}')
  { [ "$T30_CODE" = "200" ] && [ "$T30_ELAPSED" -lt 3 ]; } \
    && pass "T30: Connection: close honored (${T30_ELAPSED}s)" \
    || fail "T30: code=$T30_CODE elapsed=${T30_ELAPSED}s (want 200 in <3s)"
else
  skip "T30: nc not found"
fi

# T32: chunked POST to /upload/ (not CGI)
if command -v nc &>/dev/null; then
  T32=$(printf 'POST /upload/ HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\nContent-Disposition: attachment; filename="chunked_test.txt"\r\n\r\n5\r\nHELLO\r\n6\r\n WORLD\r\n0\r\n\r\n' \
        | nc -w 3 127.0.0.1 8080 2>/dev/null | head -1 | awk '{print $2}')
  if [ "$T32" = "201" ] && [ -f "./www/upload/chunked_test.txt" ] \
    && [ "$(cat ./www/upload/chunked_test.txt)" = "HELLO WORLD" ]; then
    pass "T32: chunked POST decoded correctly → 201"; rm -f ./www/upload/chunked_test.txt
  else
    fail "T32: chunked POST → code=$T32 (want 201 + decoded body 'HELLO WORLD')"
  fi
else
  skip "T32: nc not found"
fi

# T33: empty POST body (Content-Length: 0)
check "T33: POST CL:0 to CGI → 200" "200" \
  "$(curl -s -o/dev/null -w"%{http_code}" --max-time 3 \
     -X POST -H "Content-Length: 0" $BASE/cgi-bin/hello.php)"
check "T33b: POST CL:0 to /upload/ → 201" "201" \
  "$(curl -s -o/dev/null -w"%{http_code}" --max-time 3 \
     -X POST -H "Content-Length: 0" \
     -H 'Content-Disposition: attachment; filename="empty.txt"' $BASE/upload/)"
rm -f ./www/upload/empty.txt

fi  # end if [ -n "$SERVER_PID" ]
stop_server

# ─────────────────────────────────────────────────────────────────────────────
section "4 · Chunked Encoding  (test_chunked.conf)"
# ─────────────────────────────────────────────────────────────────────────────
if [ ! -f config/test_chunked.conf ]; then
  skip "config/test_chunked.conf not found — chunked suite skipped"
else
  start_server config/test_chunked.conf
  if python3 tests/test_chunked.py >/tmp/webserv_qa_chunked.txt 2>&1; then
    CPASS=$(grep -c "\[PASS\]" /tmp/webserv_qa_chunked.txt 2>/dev/null || echo "?")
    pass "test_chunked.py — $CPASS chunked tests"
  else
    CPASS=$(grep -c "\[PASS\]" /tmp/webserv_qa_chunked.txt 2>/dev/null || echo 0)
    CFAIL=$(grep -c "\[FAIL\]" /tmp/webserv_qa_chunked.txt 2>/dev/null || echo 0)
    PASS=$((PASS+CPASS)); FAIL=$((FAIL+CFAIL-1))  # -1 because fail() below adds 1
    fail "test_chunked.py — $CPASS pass / $CFAIL fail"
    grep "\[FAIL\]" /tmp/webserv_qa_chunked.txt | while IFS= read -r l; do info "  $l"; done
  fi
  stop_server
fi

# ─────────────────────────────────────────────────────────────────────────────
section "5 · Request Smuggling"
# ─────────────────────────────────────────────────────────────────────────────
start_server config/eval_default.conf
python3 tests/test_smuggling.py >/tmp/webserv_qa_smuggling.txt 2>&1
SM_PASS=$(grep -c "\[PASS\]" /tmp/webserv_qa_smuggling.txt 2>/dev/null || echo 0)
SM_FAIL=$(grep -c "\[FAIL\]" /tmp/webserv_qa_smuggling.txt 2>/dev/null || echo 0)
PASS=$((PASS+SM_PASS)); FAIL=$((FAIL+SM_FAIL))
info "test_smuggling.py — $SM_PASS pass / $SM_FAIL fail"
grep -E "\[PASS\]|\[FAIL\]" /tmp/webserv_qa_smuggling.txt \
  | sed "s/.*\[PASS\]/  ${G}[PASS]${N}/" | sed "s/.*\[FAIL\]/  ${R}[FAIL]${N}/" || true
stop_server

# ─────────────────────────────────────────────────────────────────────────────
section "6 · Cookies"
# ─────────────────────────────────────────────────────────────────────────────
# Create isolated session.php (backed up/restored if one already exists)
SESS_PHP=./cgi-bin/session.php
SESS_BACKUP=""
if [ -f "$SESS_PHP" ]; then
  SESS_BACKUP=$(mktemp)
  cp "$SESS_PHP" "$SESS_BACKUP"
fi
cat > "$SESS_PHP" <<'PHP'
<?php
$hdr = $_SERVER['HTTP_COOKIE'] ?? '';
if (preg_match('/session_id=([a-f0-9]+)/', $hdr, $m)) {
    echo "EXISTING_SESSION=" . $m[1] . "_END";
} else {
    $id = bin2hex(random_bytes(8));
    header("Set-Cookie: session_id=$id; Path=/; HttpOnly");
    echo "NEW_SESSION=" . $id . "_END";
}
PHP
chmod +x "$SESS_PHP"

start_server config/eval_default.conf

# C1: first request → CGI emits Set-Cookie
RESP1=$(curl -s -i -c "$COOKIE_JAR" $BASE/cgi-bin/session.php)
SETCOOKIE=$(printf '%s' "$RESP1" | grep -i "^Set-Cookie:" | head -1)
NEW_ID=$(printf '%s' "$RESP1" | grep -oE "NEW_SESSION=[a-f0-9]+" | sed 's/NEW_SESSION=//')
{ [ -n "$SETCOOKIE" ] && [ -n "$NEW_ID" ]; } \
  && pass "C1: first request → Set-Cookie: session_id=$NEW_ID" \
  || fail "C1: Set-Cookie not emitted"

# C2: second request with cookie jar → CGI reads and echoes the cookie
RESP2=$(curl -s -b "$COOKIE_JAR" $BASE/cgi-bin/session.php)
EXISTING_ID=$(printf '%s' "$RESP2" | grep -oE "EXISTING_SESSION=[a-f0-9]+" | sed 's/EXISTING_SESSION=//')
[ "$EXISTING_ID" = "$NEW_ID" ] \
  && pass "C2: cookie round-trip correct (id=$NEW_ID)" \
  || fail "C2: cookie mismatch (sent=$NEW_ID got=$EXISTING_ID)"

# C3: arbitrary manual Cookie header forwarded to CGI via HTTP_COOKIE
MANUAL="abc123def456"
RESP3=$(curl -s -H "Cookie: session_id=$MANUAL" $BASE/cgi-bin/session.php)
ECHO_ID=$(printf '%s' "$RESP3" | grep -oE "EXISTING_SESSION=[a-f0-9]+" | sed 's/EXISTING_SESSION=//')
[ "$ECHO_ID" = "$MANUAL" ] \
  && pass "C3: manual Cookie header forwarded to CGI (HTTP_COOKIE)" \
  || fail "C3: expected $MANUAL got $ECHO_ID"

stop_server

# Restore original session.php
if [ -n "$SESS_BACKUP" ]; then cp "$SESS_BACKUP" "$SESS_PHP"; rm -f "$SESS_BACKUP"
else rm -f "$SESS_PHP"
fi

# ─────────────────────────────────────────────────────────────────────────────
section "7 · Multipart & Session Demo"
# ─────────────────────────────────────────────────────────────────────────────
start_server config/eval_default.conf
DEMO_JAR=$(mktemp)

# Multipart via PHP CGI
echo "hello from unified test" > /tmp/eval_upload.txt
check "Multipart POST → /cgi-bin/multipart.php → 200" "200" \
  "$(curl -s -o/dev/null -w"%{http_code}" -X POST -F "file=@/tmp/eval_upload.txt" $BASE/cgi-bin/multipart.php)"
if [ -f ./www/upload/eval_upload.txt ]; then
  pass "PHP CGI saved file to www/upload/"; rm -f ./www/upload/eval_upload.txt
else
  fail "PHP CGI did not save file (check multipart.php)"
fi
rm -f /tmp/eval_upload.txt

# Session persistence (uses production session.php if it exists)
if [ -f ./cgi-bin/session.php ]; then
  DR1=$(curl -s -c "$DEMO_JAR" "$BASE/cgi-bin/session.php?name=youssef")
  printf '%s' "$DR1" | grep -qE "NEW session created|NEW_SESSION" \
    && pass "Session demo: new session created" \
    || fail "Session demo: new session not found in response"
  DR2=$(curl -s -b "$DEMO_JAR" "$BASE/cgi-bin/session.php?name=mehdi")
  printf '%s' "$DR2" | grep -qE "EXISTING session found|EXISTING_SESSION" \
    && pass "Session demo: existing session persisted" \
    || fail "Session demo: session not persisted across requests"
else
  skip "Session demo — cgi-bin/session.php not present"
fi
rm -f "$DEMO_JAR"
stop_server

# ─────────────────────────────────────────────────────────────────────────────
section "8 · Custom Error Pages"
# ─────────────────────────────────────────────────────────────────────────────
start_server config/eval_default.conf

check_custom_page "404 GET missing file" \
  "$(curl -s -i $BASE/doesnotexist.html)" "404"

chmod 000 www/site1/index.html
check_custom_page "403 GET unreadable file" \
  "$(curl -s -i $BASE/)" "403"
chmod 644 www/site1/index.html

check_custom_page "404 DELETE ghost file" \
  "$(curl -s -i -X DELETE $BASE/upload/ghost_file.txt)" "404"

echo "delete me" > www/upload/delete_test.txt
C204=$(curl -s -i -X DELETE $BASE/upload/delete_test.txt | head -1 | grep -o "[0-9][0-9][0-9]")
[ "$C204" = "204" ] && pass "204 DELETE existing file (happy path)" \
                    || fail "DELETE happy path → $C204 (want 204)"

chmod 000 www/upload
check_custom_page "500 POST to unwritable upload dir" \
  "$(curl -s -i -X POST -H 'Content-Disposition: attachment; filename="err.bin"' \
     --data-binary "data" $BASE/upload/)" "500"
chmod 755 www/upload

C201=$(curl -s -i -X POST -H 'Content-Disposition: attachment; filename="happy.txt"' \
       --data-binary "hello world" $BASE/upload/ | head -1 | grep -o "[0-9][0-9][0-9]")
[ "$C201" = "201" ] && { pass "201 POST upload happy path"; rm -f www/upload/happy.txt; } \
                    || fail "Upload happy path → $C201 (want 201)"

CCGI=$(curl -s -i $BASE/cgi-bin/hello.php | head -1 | grep -o "[0-9][0-9][0-9]")
[ "$CCGI" = "200" ] && pass "200 GET /cgi-bin/hello.php" \
                    || fail "CGI hello.php → $CCGI (want 200)"

stop_server

# ─────────────────────────────────────────────────────────────────────────────
section "9 · Siege Stress Test"
# ─────────────────────────────────────────────────────────────────────────────
if [ "$SKIP_STRESS" = "1" ]; then
  skip "Siege stress (--skip-stress)"
elif ! command -v siege &>/dev/null; then
  skip "siege not installed (brew install siege  /  apt install siege)"
else
  start_server config/eval_default.conf
  info "Wave 1: concurrency=10 duration=15s"
  SIEGE1=$(siege -b -t 15S -c 10 $BASE/empty.html 2>&1)
  printf '%s\n' "$SIEGE1" | grep -E "Availability|Successful|Failed" | while IFS= read -r l; do info "  $l"; done
  info "Wave 2: concurrency=50 duration=15s"
  SIEGE2=$(siege -b -t 15S -c 50 $BASE/empty.html 2>&1)
  printf '%s\n' "$SIEGE2" | grep -E "Availability|Successful|Failed" | while IFS= read -r l; do info "  $l"; done
  AVAIL=$(printf '%s\n' "$SIEGE2" | grep -i "Availability" | grep -o '[0-9]*\.[0-9]*' | head -1)
  if [ -n "$AVAIL" ]; then
    OK=$(awk "BEGIN { print ($AVAIL >= 99.5) ? 1 : 0 }")
    [ "$OK" = "1" ] && pass "Siege availability ${AVAIL}% >= 99.5%" \
                    || fail "Siege availability ${AVAIL}% < 99.5% (non-blocking I/O issue?)"
  else
    fail "Could not parse Siege availability from output"
  fi
  stop_server
fi

# ─────────────────────────────────────────────────────────────────────────────
section "10 · Memory Leaks (Valgrind)"
# ─────────────────────────────────────────────────────────────────────────────
if [ "$SKIP_VALGRIND" = "1" ]; then
  skip "Valgrind (--skip-valgrind)"
elif ! command -v valgrind &>/dev/null; then
  skip "valgrind not installed"
else
  pkill -9 webserv 2>/dev/null; sleep 0.5
  valgrind --leak-check=full --track-fds=yes --log-file=/tmp/webserv_valgrind.log \
    ./webserv config/eval_default.conf >/dev/null 2>&1 &
  VAL_PID=$!
  sleep 2
  curl -s $BASE/ >/dev/null
  curl -s "$BASE/cgi-bin/hello.php?name=val" >/dev/null
  curl -s -X POST $BASE/upload/ \
       -H 'Content-Disposition: attachment; filename="val.txt"' -d "test" >/dev/null
  kill -INT "$VAL_PID" 2>/dev/null; sleep 3
  if grep -q "in use at exit: 0 bytes" /tmp/webserv_valgrind.log \
  || grep -q "definitely lost: 0 bytes"  /tmp/webserv_valgrind.log; then
    pass "Valgrind: no memory leaks detected"
  else
    fail "Valgrind: leaks detected — see /tmp/webserv_valgrind.log"
    grep "definitely lost\|indirectly lost\|still reachable" /tmp/webserv_valgrind.log \
      | head -4 | while IFS= read -r l; do info "  $l"; done
  fi
fi

# ═════════════════════════════════════════════════════════════════════════════
echo ""
TOTAL=$((PASS+FAIL))
echo -e "${B}╔══════════════════════════════════════════════════════════════╗${N}"
echo -e "${B}║  RESULTS                                                    ║${N}"
echo -e "${B}╠══════════════════════════════════════════════════════════════╣${N}"
echo -e "${B}║${N}  ${G}PASS: $PASS${N}   ${R}FAIL: $FAIL${N}   ${Y}SKIP: $SKIP${N}   TOTAL: $TOTAL"
if [ "$FAIL" -eq 0 ]; then
  echo -e "${B}║${N}  ${G}All tests passed!${N}"
else
  echo -e "${B}║${N}  ${R}$FAIL test(s) failed — scroll up for [FAIL] lines${N}"
fi
echo -e "${B}╚══════════════════════════════════════════════════════════════╝${N}"
echo ""
[ "$FAIL" -eq 0 ] && exit 0 || exit 1
