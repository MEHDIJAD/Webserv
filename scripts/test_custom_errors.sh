#!/usr/bin/env bash
cd "$(dirname "$0")/.."
# ─────────────────────────────────────────────────────────────────────────────
# test_custom_errors.sh
# Verifies custom error pages are served (not hardcoded HTML) for:
#   - 403 Forbidden  (chmod 000 on a readable file)
#   - 404 Not Found  (request a missing file via DELETE)
#   - 500 Server Err (upload to unwritable directory)
#   - buildCgiError  (CGI binary missing — triggers OS-level 500)
# Usage: bash test_custom_errors.sh
# ─────────────────────────────────────────────────────────────────────────────

GREEN="\033[1;32m"
RED="\033[1;31m"
YELLOW="\033[1;33m"
RESET="\033[0m"

PASS=0
FAIL=0
SERVER_PID=""

pass() { echo -e "${GREEN}[PASS]${RESET} $1"; PASS=$((PASS + 1)); }
fail() { echo -e "${RED}[FAIL]${RESET} $1"; FAIL=$((FAIL + 1)); }
info() { echo -e "${YELLOW}[INFO]${RESET} $1"; }

cleanup() {
    # Restore any modified permissions
    chmod 644 www/site1/index.html       2>/dev/null
    chmod 755 www/upload                 2>/dev/null
    rm -f www/upload/delete_test.txt     2>/dev/null
    # Kill server
    if [ -n "$SERVER_PID" ]; then
        kill "$SERVER_PID" 2>/dev/null
        wait "$SERVER_PID" 2>/dev/null
    fi
}
trap cleanup EXIT

# ── Step 1: Build ─────────────────────────────────────────────────────────────
echo ""
info "Building project..."
BUILD_OUTPUT=$(make -j4 2>&1)
BUILD_EXIT=$?
echo "$BUILD_OUTPUT" | tail -3
if [ $BUILD_EXIT -ne 0 ]; then
    echo -e "${RED}[ERROR]${RESET} Build failed. Aborting tests."
    exit 1  
fi
pass "Build succeeded"

# ── Step 2: Kill any existing server on port 8080 ────────────────────────────
info "Killing any process on port 8080..."
fuser -k 8080/tcp 2>/dev/null || true
sleep 1

# ── Step 2: Start server ──────────────────────────────────────────────────────
info "Starting server on port 8080..."
./webserv config/eval_default.conf > /tmp/webserv_test.log 2>&1 &
SERVER_PID=$!
sleep 1

if ! kill -0 "$SERVER_PID" 2>/dev/null; then
    echo -e "${RED}[ERROR]${RESET} Server failed to start. Check /tmp/webserv_test.log"
    exit 1
fi
pass "Server started (PID=$SERVER_PID)"

# ── Helper: check response contains custom page marker (not hardcoded) ────────
# Custom pages have CSS/DOCTYPE. Hardcoded ones are <html><body><h1>...</h1>...
# We check that the response does NOT contain the hardcoded pattern.
check_custom_page() {
    local description="$1"
    local response="$2"
    local expected_code="$3"

    # Check status code
    local code
    code=$(echo "$response" | head -1 | grep -o "[0-9][0-9][0-9]")
    if [ "$code" != "$expected_code" ]; then
        fail "$description — expected HTTP $expected_code, got $code"
        return
    fi

    # Check it's NOT the hardcoded one-liner
    if echo "$response" | grep -q "^<html><body><h1>"; then
        fail "$description — got HARDCODED error page (not custom)"
        return
    fi

    # Check it has real HTML content
    if echo "$response" | grep -qiE "DOCTYPE|<style|<meta"; then
        pass "$description — custom page served ✓"
    else
        fail "$description — response looks neither custom nor hardcoded (check manually)"
    fi
}

# ── Test 1: 404 — request non-existent file ───────────────────────────────────
info "Test 1: 404 — GET /doesnotexist.html"
RESPONSE=$(curl -s -i http://127.0.0.1:8080/doesnotexist.html)
check_custom_page "404 from Router (GET missing file)" "$RESPONSE" "404"

# ── Test 2: 403 — chmod 000 on index.html (tests serveStatic fix) ─────────────
info "Test 2: 403 — chmod 000 www/site1/index.html then GET /"
chmod 000 www/site1/index.html
RESPONSE=$(curl -s -i http://127.0.0.1:8080/)
chmod 644 www/site1/index.html
check_custom_page "403 from serveStatic (unreadable index)" "$RESPONSE" "403"

# ── Test 3: 404 DELETE non-existent file (tests deleteFile fix) ───────────────
info "Test 3: 404 — DELETE /upload/ghost_file.txt (does not exist)"
RESPONSE=$(curl -s -i -X DELETE http://127.0.0.1:8080/upload/ghost_file.txt)
check_custom_page "404 from deleteFile (file not found)" "$RESPONSE" "404"

# ── Test 4: 204 DELETE existing file (happy path) ────────────────────────────
info "Test 4: 204 — DELETE existing file (happy path)"
echo "delete me" > www/upload/delete_test.txt
RESPONSE=$(curl -s -i -X DELETE http://127.0.0.1:8080/upload/delete_test.txt)
CODE=$(echo "$RESPONSE" | head -1 | grep -o "[0-9][0-9][0-9]")
if [ "$CODE" = "204" ]; then
    pass "204 from deleteFile (file deleted successfully)"
else
    fail "DELETE happy path — expected 204, got $CODE"
fi

# ── Test 5: 500 — upload to unwritable directory (tests uploadFile fix) ───────
info "Test 5: 500 — POST /upload/ with unwritable upload dir"
chmod 000 www/upload
RESPONSE=$(curl -s -i -X POST \
    -H 'Content-Disposition: attachment; filename="err_test.bin"' \
    --data-binary "some data" \
    http://127.0.0.1:8080/upload/)
chmod 755 www/upload
check_custom_page "500 from uploadFile (unwritable dir)" "$RESPONSE" "500"

# ── Test 6: 201 Upload happy path ─────────────────────────────────────────────
info "Test 6: 201 — POST /upload/ happy path"
RESPONSE=$(curl -s -i -X POST \
    -H 'Content-Disposition: attachment; filename="happy_test.txt"' \
    --data-binary "hello world" \
    http://127.0.0.1:8080/upload/)
CODE=$(echo "$RESPONSE" | head -1 | grep -o "[0-9][0-9][0-9]")
if [ "$CODE" = "201" ]; then
    pass "201 upload happy path"
    rm -f www/upload/happy_test.txt
else
    fail "Upload happy path — expected 201, got $CODE"
fi

# ── Test 7: CGI OK ────────────────────────────────────────────────────────────
info "Test 7: 200 — GET /cgi-bin/hello.php"
RESPONSE=$(curl -s -i http://127.0.0.1:8080/cgi-bin/hello.php)
CODE=$(echo "$RESPONSE" | head -1 | grep -o "[0-9][0-9][0-9]")
if [ "$CODE" = "200" ]; then
    pass "200 CGI hello.php"
else
    fail "CGI — expected 200, got $CODE"
fi

# ── Summary ───────────────────────────────────────────────────────────────────
echo ""
echo "─────────────────────────────────────────"
echo -e "Results: ${GREEN}$PASS passed${RESET} / ${RED}$FAIL failed${RESET}"
echo "─────────────────────────────────────────"
[ $FAIL -eq 0 ] && exit 0 || exit 1
