#!/usr/bin/env python3
# HTTP Request Smuggling Tests
# run: python3 tests/test_smuggling.py
# server must be running: ./webserv config/eval_default.conf

import socket
import time

HOST = '127.0.0.1'
PORT = 8080
TIMEOUT = 5

GREEN  = "\033[1;32m"
RED    = "\033[1;31m"
YELLOW = "\033[1;33m"
RESET  = "\033[0m"

def ok(msg):   print(f"  {GREEN}[PASS]{RESET} {msg}")
def fail(msg): print(f"  {RED}[FAIL]{RESET} {msg}")
def info(msg): print(f"  {YELLOW}[INFO]{RESET} {msg}")

def send_raw(data, label=""):
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.settimeout(TIMEOUT)
    s.connect((HOST, PORT))
    s.sendall(data)
    buf = b""
    try:
        while True:
            chunk = s.recv(4096)
            if not chunk:
                break
            buf += chunk
    except socket.timeout:
        pass
    s.close()
    return buf

def get_status_codes(raw):
    codes = []
    for part in raw.split(b"HTTP/1.1 ")[1:]:
        codes.append(int(part[:3]))
    return codes

# ─────────────────────────────────────────────────────────
# TEST 1 — TE wins over CL
#
# Both headers present.
# CL=999 (lie — body is not 999 bytes)
# TE=chunked — body is "hello" (5 bytes) then end
#
# If TE wins (correct):
#   server reads chunked body "hello", finishes request,
#   reads second request GET / → two responses back
#
# If CL wins (wrong):
#   server waits for 999 bytes, hangs,
#   we get a timeout → only 0 or 1 response
# ─────────────────────────────────────────────────────────
def test_te_wins_over_cl():
    print("\n[TEST 1] TE wins over CL when both headers are present")

    chunked_body = (
        b"5\r\n"       # chunk size: 5
        b"hello\r\n"   # chunk data: "hello"
        b"0\r\n"       # chunk size: 0 → end of body
        b"\r\n"        # final CRLF
    )

    req1 = (
        b"POST /upload/ HTTP/1.1\r\n"
        b"Host: localhost\r\n"
        b"Content-Type: text/plain\r\n"
        b"Content-Length: 999\r\n"         # LIE — CL says 999 bytes
        b"Transfer-Encoding: chunked\r\n"  # TE says use chunked
        b"\r\n"
    ) + chunked_body

    req2 = (
        b"GET / HTTP/1.1\r\n"
        b"Host: localhost\r\n"
        b"Connection: close\r\n"
        b"\r\n"
    )

    info("sending POST with CL=999 + TE=chunked (5-byte body), then GET /")
    info(f"raw bytes sent:\n"
         f"    POST: CL=999 | TE=chunked | body='hello' (5 bytes)")
    info(f"    GET /  (second request on same connection)")

    raw = send_raw(req1 + req2)
    codes = get_status_codes(raw)

    info(f"responses received: {codes}")

    if len(codes) == 2:
        ok("got 2 responses — server used TE (chunked), not CL=999")
        ok(f"response 1: {codes[0]}  (POST processed with 5-byte body)")
        ok(f"response 2: {codes[1]}  (GET / processed cleanly after)")
    elif len(codes) == 1:
        fail("got only 1 response — server may have waited for CL=999 bytes")
        fail("TE did NOT win over CL — vulnerability present")
    else:
        fail(f"unexpected: {len(codes)} responses — {codes}")


# ─────────────────────────────────────────────────────────
# TEST 2 — CL.TE smuggling attempt
#
# Classic attack: attacker sends one request where:
#   CL = covers the chunked terminator + a smuggled request prefix
#   TE = chunked → body ends at 0\r\n\r\n
#
# Wire bytes (one connection):
#
#   POST /upload/ HTTP/1.1\r\n
#   Host: localhost\r\n
#   Content-Length: <large>\r\n     ← attacker's lie
#   Transfer-Encoding: chunked\r\n
#   \r\n
#   0\r\n                           ← chunked end (TE sees body = "")
#   \r\n
#   GET /secret HTTP/1.1\r\n        ← smuggled prefix (CL includes this as body)
#   Host: localhost\r\n
#   X-Ignore:                       ← absorbs next request's first line
#
#   GET / HTTP/1.1\r\n              ← innocent second request
#   Host: localhost\r\n
#   Connection: close\r\n
#   \r\n
#
# If TE wins (correct):
#   POST body = "" (ended at 0\r\n\r\n)
#   Leftover "GET /secret..." + "GET /" arrive as next "request"
#   → second response is 404 (for /secret) or 400 (malformed)
#   → GET / is ABSORBED into smuggled prefix header value → server
#     actually sees 2 requests: POST + the merged thing
#   → we get 2 responses total, second is 404 or 400
#
# If CL wins (wrong):
#   POST body = chunked terminator + smuggled GET /secret prefix
#   "GET /secret" silently consumed as body → never routed
#   GET / lands cleanly → 200
#   But the attack worked — the smuggled request was swallowed
# ─────────────────────────────────────────────────────────
def test_smuggling_cl_te():
    print("\n[TEST 2] CL.TE smuggling attempt")

    smuggled_prefix = (
        b"GET /secret HTTP/1.1\r\n"
        b"Host: localhost\r\n"
        b"X-Ignore: "              # absorbs the next request's first line as a header value
    )

    chunked_end = b"0\r\n\r\n"

    # CL body = everything TE leaves behind
    cl_body = chunked_end + smuggled_prefix

    req1 = (
        b"POST /upload/ HTTP/1.1\r\n"
        b"Host: localhost\r\n"
        b"Content-Length: " + str(len(cl_body)).encode() + b"\r\n"
        b"Transfer-Encoding: chunked\r\n"
        b"\r\n"
    ) + cl_body

    req2 = (
        b"GET / HTTP/1.1\r\n"
        b"Host: localhost\r\n"
        b"Connection: close\r\n"
        b"\r\n"
    )

    info(f"CL body length = {len(cl_body)} bytes")
    info("smuggled prefix = 'GET /secret HTTP/1.1\\r\\nHost: localhost\\r\\nX-Ignore: '")
    info("innocent request 2 = GET /")

    raw = send_raw(req1 + req2)
    codes = get_status_codes(raw)

    info(f"responses received: {codes}")

    if 404 in codes or 400 in codes:
        ok("server returned 404 or 400 for smuggled /secret prefix")
        ok("TE won — smuggling did NOT silently succeed")
        ok("innocent GET / was NOT cleanly served (absorbed into smuggled req) — expected behavior")
    elif codes == [201, 200] or codes == [200, 200]:
        fail("server returned clean 200 for GET / — CL may have won")
        fail("smuggled 'GET /secret' was silently consumed as body — not routed")
        fail("this means TE did NOT win — check your parseBody()")
    else:
        info(f"got codes {codes} — inspect raw output below")

    print("\n  --- raw response ---")
    for line in raw.decode(errors='replace').split('\r\n')[:20]:
        print(f"  {line}")


# ─────────────────────────────────────────────────────────
# TEST 3 — TE.CL variant (reversed)
#
# Transfer-Encoding: chunked present but OBFUSCATED
# so the server does not recognize it and falls back to CL
# e.g. "Transfer-Encoding: chunked, identity" or "xchunked"
#
# If your parser rejects unknown TE values with 400 → immune
# If your parser ignores unknown TE and falls back to CL → vulnerable
# ─────────────────────────────────────────────────────────
def test_obfuscated_te():
    print("\n[TEST 3] Obfuscated Transfer-Encoding value")

    req = (
        b"POST /upload/ HTTP/1.1\r\n"
        b"Host: localhost\r\n"
        b"Content-Length: 5\r\n"
        b"Transfer-Encoding: xchunked\r\n"   # unknown — not "chunked"
        b"\r\n"
        b"hello"
    )

    info("sending TE: xchunked (not a valid value)")

    raw = send_raw(req)
    codes = get_status_codes(raw)

    info(f"responses received: {codes}")

    if 400 in codes:
        ok("server rejected unknown TE value with 400 — correct")
    elif 201 in codes or 200 in codes:
        ok("server fell back to CL and processed body — also acceptable")
        info("(as long as TE: chunked is always prioritized over CL when both present)")
    else:
        info(f"unexpected: {codes}")


# ─────────────────────────────────────────────────────────
# TEST 4 — duplicate Content-Length headers → 400
#
# RFC 7230 §3.3.2: if multiple CL headers with different values → 400
# Attackers use this to create CL ambiguity between proxy and server
# ─────────────────────────────────────────────────────────
def test_duplicate_content_length():
    print("\n[TEST 4] Duplicate Content-Length headers")

    req = (
        b"POST /upload/ HTTP/1.1\r\n"
        b"Host: localhost\r\n"
        b"Content-Length: 5\r\n"
        b"Content-Length: 999\r\n"   # second CL — ambiguous
        b"Content-Type: text/plain\r\n"
        b"\r\n"
        b"hello"
    )

    info("sending two Content-Length headers (5 and 999)")

    raw = send_raw(req)
    codes = get_status_codes(raw)

    info(f"responses received: {codes}")

    if 400 in codes:
        ok("server rejected duplicate CL with 400 — correct (RFC 7230 §3.3.2)")
    else:
        fail(f"server did not reject duplicate CL — got {codes}")
        fail("ambiguous CL is a smuggling vector — should be 400")


# ─────────────────────────────────────────────────────────
# MAIN
# ─────────────────────────────────────────────────────────
if __name__ == "__main__":
    print("=" * 60)
    print("HTTP Request Smuggling Tests — webserv")
    print(f"target: {HOST}:{PORT}")
    print("=" * 60)

    # verify server is up
    try:
        s = socket.socket()
        s.settimeout(2)
        s.connect((HOST, PORT))
        s.close()
    except Exception:
        print(f"\n{RED}[ERROR]{RESET} server not reachable at {HOST}:{PORT}")
        print("start it with: ./webserv config/eval_default.conf")
        exit(1)

    test_te_wins_over_cl()
    test_smuggling_cl_te()
    test_obfuscated_te()
    test_duplicate_content_length()

    print("\n" + "=" * 60)
    print("done")
    print("=" * 60)
