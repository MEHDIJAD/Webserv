#!/usr/bin/env bash
cd "$(dirname "$0")/.."
# ─────────────────────────────────────────────────────────────────────────────
# Test multipart + session demos for eval
# Copy session.php and multipart.php to cgi-bin/ first
# ─────────────────────────────────────────────────────────────────────────────

BASE="http://127.0.0.1:8080"
PASS=0; FAIL=0

check() {
    local desc="$1" expected="$2" actual="$3"
    if [ "$actual" = "$expected" ]; then
        echo "  [PASS] $desc"; PASS=$((PASS + 1))
    else
        echo "  [FAIL] $desc -> $actual (expected $expected)"; FAIL=$((FAIL + 1))
    fi
}

echo "===== MULTIPART FORM DATA ====="
echo "Proves PHP CGI parses multipart — server only relays raw body"

# Create test file
echo "hello from multipart test" > /tmp/eval_upload.txt

# Upload via multipart — PHP parses $_FILES internally
C=$(curl -s -o /dev/null -w "%{http_code}" \
    -X POST \
    -F "file=@/tmp/eval_upload.txt" \
    $BASE/cgi-bin/multipart.php)
check "Multipart POST to CGI → 200" "200" "$C"

# Verify file was saved by PHP
if [ -f "./www/upload/eval_upload.txt" ]; then
    echo "  [PASS] File saved by PHP CGI: ./www/upload/eval_upload.txt"
    PASS=$((PASS + 1))
    rm -f ./www/upload/eval_upload.txt
else
    echo "  [FAIL] File not saved by PHP CGI"
    FAIL=$((FAIL + 1))
fi
rm -f /tmp/eval_upload.txt

echo ""
echo "===== SESSION + COOKIES ====="
echo "Proves: cookie set/read, query string, chdir, file persistence"

JAR=$(mktemp)

# First request — no cookie → should set one
R1=$(curl -s -c "$JAR" "$BASE/cgi-bin/session.php?name=youssef")
echo "  [REQ] GET /cgi-bin/session.php?name=youssef (no cookie)"

if echo "$R1" | grep -q "NEW session created"; then
    echo "  [PASS] New session created"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] Session not created"
    echo "         Response: $(echo "$R1" | head -c 200)"
    FAIL=$((FAIL + 1))
fi

if echo "$R1" | grep -q "youssef"; then
    echo "  [PASS] Query string name read correctly"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] Query string not read"
    FAIL=$((FAIL + 1))
fi

# Second request — with cookie → should find existing session
R2=$(curl -s -b "$JAR" "$BASE/cgi-bin/session.php?name=mehdi")
echo "  [REQ] GET /cgi-bin/session.php?name=mehdi (with cookie)"

if echo "$R2" | grep -q "EXISTING session found"; then
    echo "  [PASS] Existing session found"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] Session not persisted"
    FAIL=$((FAIL + 1))
fi

if echo "$R2" | grep -q "mehdi"; then
    echo "  [PASS] Second query string read correctly"
    PASS=$((PASS + 1))
else
    echo "  [FAIL] Second query string not read"
    FAIL=$((FAIL + 1))
fi

# Check chdir proof — log file written relative to script
if [ -f "./cgi-bin/session_log.txt" ]; then
    echo "  [PASS] chdir works — log written to cgi-bin/session_log.txt"
    echo "         Contents: $(cat ./cgi-bin/session_log.txt)"
    PASS=$((PASS + 1))
    rm -f ./cgi-bin/session_log.txt
else
    echo "  [FAIL] chdir not working — log file not found"
    FAIL=$((FAIL + 1))
fi

rm -f "$JAR"

echo ""
echo "===== SUMMARY: PASS=$PASS  FAIL=$FAIL ====="
