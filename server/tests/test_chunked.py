#!/usr/bin/env python3
"""
Chunked Transfer-Encoding tests — Owner: Mehdi
Tests: valid hex decoding, max_body_size enforcement, malformed hex

Usage:
    # Terminal 1 — start server with small body limit for 413 test
    ./webserv config/test_chunked.conf

    # Terminal 2 — run tests
    python3 tests/test_chunked.py

Config needed (config/test_chunked.conf):
    server {
        listen              8080;
        server_name         localhost;
        client_max_body_size 20;        # 20 bytes — needed for 413 test
        root                ./www/site1;
        index               index.html;
        location / {
            methods         GET;
        }
        location /upload/ {
            methods         GET POST DELETE;
            root            ./www/upload;
            autoindex       on;
            upload_store    ./www/upload;
        }
    }
"""

import socket
import sys

HOST = "127.0.0.1"
PORT = 8080
PASS = 0
FAIL = 0


# ─────────────────────────────────────────────────────────────────────────────
# Helpers
# ─────────────────────────────────────────────────────────────────────────────

def raw(req, timeout=3):
    """Send raw request, return full response as string."""
    s = socket.socket()
    s.settimeout(timeout)
    try:
        s.connect((HOST, PORT))
        if isinstance(req, str):
            s.sendall(req.encode())
        else:
            s.sendall(req)
        buf = b""
        while True:
            try:
                chunk = s.recv(4096)
            except socket.timeout:
                break
            if not chunk:
                break
            buf += chunk
        return buf.decode("utf-8", errors="replace")
    except Exception as e:
        return ""
    finally:
        s.close()


def check(name, req, expected_code, check_body=None):
    global PASS, FAIL
    r = raw(req)
    parts = r.split("\r\n")[0].split(" ")
    got = parts[1] if len(parts) > 1 else "???"

    code_ok = (got == str(expected_code))
    body_ok = True
    if check_body is not None:
        body_ok = check_body in r

    if code_ok and body_ok:
        print(f"  \033[32m[PASS]\033[0m {name}")
        PASS += 1
    else:
        if not code_ok:
            print(f"  \033[31m[FAIL]\033[0m {name} — want {expected_code} got {got}")
        else:
            print(f"  \033[31m[FAIL]\033[0m {name} — code ok but body check failed (want '{check_body}')")
        FAIL += 1


# ─────────────────────────────────────────────────────────────────────────────
# Chunked body builder helper
# ─────────────────────────────────────────────────────────────────────────────

def build_chunked_request(chunks, path="/upload/", extra_headers=""):
    """Build a raw chunked POST request.
    chunks = list of strings, each becomes one chunk.
    Pass None as a chunk to inject a raw malformed size line.
    """
    body = ""
    return (
        f"POST {path} HTTP/1.1\r\n"
        f"Host: localhost\r\n"
        f"Transfer-Encoding: chunked\r\n"
        f"{extra_headers}"
        f"\r\n"
        f"{body}"
    )


# ─────────────────────────────────────────────────────────────────────────────
# Tests
# ─────────────────────────────────────────────────────────────────────────────

print("\n\033[1;34m[CHUNKED TRANSFER-ENCODING TESTS]\033[0m")
print("─" * 50)

# ── Group 1: Valid chunked bodies ────────────────────────────────────────────
print("\n\033[1;33m[1] Valid chunked bodies\033[0m")

# T1: single chunk
check(
    "single chunk (5 bytes)",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "5\r\n"
        "Hello\r\n"
        "0\r\n"
        "\r\n"
    ),
    201
)

# T2: two chunks
check(
    "two chunks (Hello + World)",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "5\r\n"
        "Hello\r\n"
        "5\r\n"
        "World\r\n"
        "0\r\n"
        "\r\n"
    ),
    201
)

# T3: uppercase hex chunk size (A = 10)
check(
    "uppercase hex size (A = 10 bytes)",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "A\r\n"
        "HelloWorld\r\n"
        "0\r\n"
        "\r\n"
    ),
    201
)

# T4: mixed case hex (valid)
check(
    "mixed case hex (aB = 11 bytes)",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "b\r\n"
        "HelloWorld!\r\n"
        "0\r\n"
        "\r\n"
    ),
    201
)

# T5: immediate zero chunk (empty body)
check(
    "immediate zero chunk (empty body)",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "0\r\n"
        "\r\n"
    ),
    201
)

# ── Group 2: Malformed chunked bodies (400) ───────────────────────────────────
print("\n\033[1;33m[2] Malformed chunked bodies — expect 400\033[0m")

# T6: non-hex characters in chunk size
check(
    "non-hex chunk size (XZ)",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "XZ\r\n"
        "Hello\r\n"
        "0\r\n"
        "\r\n"
    ),
    400
)

# T7: chunk size with special characters
check(
    "special chars in chunk size (5!)",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "5!\r\n"
        "Hello\r\n"
        "0\r\n"
        "\r\n"
    ),
    400
)

# T8: letter G (not valid hex — G is beyond F)
check(
    "invalid hex digit G",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "G\r\n"
        "Hello\r\n"
        "0\r\n"
        "\r\n"
    ),
    400
)

# T9: negative sign in chunk size
check(
    "negative chunk size (-5)",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "-5\r\n"
        "Hello\r\n"
        "0\r\n"
        "\r\n"
    ),
    400
)

# ── Group 3: Body exceeds max_body_size (413) ─────────────────────────────────
# REQUIRES: client_max_body_size 20 in config
print("\n\033[1;33m[3] Body exceeds max_body_size — expect 413\033[0m")
print("    \033[33m(requires client_max_body_size 20 in config)\033[0m")

# T10: first chunk exactly at limit (should work)
check(
    "chunk at limit (14 bytes, limit 20) — expect 201",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "e\r\n"
        "HelloWorldXXXX\r\n"
        "0\r\n"
        "\r\n"
    ),
    201
)

# T11: total exceeds limit across two chunks (12 + 12 = 24 > 20)
check(
    "two chunks total 24 bytes exceeds limit 20 — expect 413",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "c\r\n"
        "Hello World!\r\n"
        "c\r\n"
        "Hello World!\r\n"
        "0\r\n"
        "\r\n"
    ),
    413
)

# T12: single chunk over limit (25 bytes > 20)
check(
    "single chunk 25 bytes exceeds limit 20 — expect 413",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "19\r\n"
        "AAAAAAAAAAAAAAAAAAAAAAAAA\r\n"
        "0\r\n"
        "\r\n"
    ),
    413
)

# ── Group 4: Edge cases ───────────────────────────────────────────────────────
print("\n\033[1;33m[4] Edge cases\033[0m")

# T13: chunked on GET (no body expected — should work as GET)
check(
    "GET with Transfer-Encoding header (ignored) — expect 200",
    (
        "GET / HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
    ),
    200
)

# T14: both Transfer-Encoding and Content-Length — TE wins (chunked used)
check(
    "both TE and CL — Transfer-Encoding wins — expect 201",
    (
        "POST /upload/ HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Transfer-Encoding: chunked\r\n"
        "Content-Length: 999\r\n"
        "\r\n"
        "5\r\n"
        "Hello\r\n"
        "0\r\n"
        "\r\n"
    ),
    201
)

# ─────────────────────────────────────────────────────────────────────────────
# Summary
# ─────────────────────────────────────────────────────────────────────────────
print()
print("─" * 50)
total = PASS + FAIL
print(f"  PASS={PASS}  FAIL={FAIL}  TOTAL={total}")
if FAIL == 0:
    print("  \033[32mAll tests passed\033[0m")
else:
    print("  \033[31mSome tests failed\033[0m")
print()
sys.exit(0 if FAIL == 0 else 1)
