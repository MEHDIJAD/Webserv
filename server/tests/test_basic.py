#!/usr/bin/env python3
"""Webserv QA — Owner: Ayman | raw sockets only, no requests library"""
import socket
import sys
import time

HOST, PORT = "127.0.0.1", 8080
PASS = FAIL = 0


def raw(req, timeout=3):
    s = socket.socket()
    s.settimeout(timeout)
    try:
        s.connect((HOST, PORT))
        s.sendall(req.encode())
        buf = b""
        while True:
            try:
                c = s.recv(4096)
            except socket.timeout:
                break
            if not c:
                break
            buf += c
        return buf.decode("utf-8", errors="replace")
    except:
        return ""
    finally:
        s.close()


def check(name, req, expected):
    global PASS, FAIL
    r = raw(req)
    got = r.split("\r\n")[0].split(" ")[1] if r else "???"
    if got == str(expected):
        print(f"  \033[32m[PASS]\033[0m {name}")
        PASS += 1
    else:
        print(f"  \033[31m[FAIL]\033[0m {name} — want {expected} got {got}")
        FAIL += 1


print("\n\033[1;34m[WEBSERV QA]\033[0m")
check("GET /", "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n", 200)
check("GET missing", "GET /notexist HTTP/1.1\r\nHost: localhost\r\n\r\n", 404)
check("Wrong method", "DELETE / HTTP/1.1\r\nHost: localhost\r\n\r\n", 405)
check("No body length", "POST /upload/ HTTP/1.1\r\nHost: localhost\r\n\r\n", 411)
# Slow client — server must NOT freeze
s2 = socket.socket()
s2.connect((HOST, PORT))
s2.send(b"G")
time.sleep(0.5)
check("Slow client no freeze", "GET / HTTP/1.1\r\nHost: localhost\r\n\r\n", 200)
s2.close()
print(f"\n  PASS={PASS} FAIL={FAIL}\n")
sys.exit(0 if FAIL == 0 else 1)
