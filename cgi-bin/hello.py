#!/usr/bin/env python3
import os
import sys

print("Content-Type: text/html\r\n\r")

method  = os.environ.get("REQUEST_METHOD", "")
qs      = os.environ.get("QUERY_STRING", "")
host    = os.environ.get("HTTP_HOST", "")
cookie  = os.environ.get("HTTP_COOKIE", "")
ctype   = os.environ.get("CONTENT_TYPE", "")
clen    = os.environ.get("CONTENT_LENGTH", "0")

body = ""
if method == "POST" and clen and int(clen) > 0:
    body = sys.stdin.read(int(clen))

print("""<!DOCTYPE html>
<html>
<head><meta charset="UTF-8"><title>Python CGI</title>
<style>body{font-family:monospace;background:#0d1117;color:#c9d1d9;padding:24px;}
h1{color:#58a6ff;}table{border-collapse:collapse;width:100%;margin-top:16px;}
td,th{border:1px solid #30363d;padding:8px;text-align:left;font-size:13px;}
th{background:#161b22;color:#8b949e;}.ok{color:#3fb950;}</style>
</head>
<body>
<h1>🐍 Python CGI — OK</h1>
<table>
  <tr><th>Variable</th><th>Value</th></tr>
  <tr><td>REQUEST_METHOD</td><td class="ok">""" + method + """</td></tr>
  <tr><td>QUERY_STRING</td><td>""" + qs + """</td></tr>
  <tr><td>HTTP_HOST</td><td>""" + host + """</td></tr>
  <tr><td>HTTP_COOKIE</td><td>""" + cookie + """</td></tr>
  <tr><td>CONTENT_TYPE</td><td>""" + ctype + """</td></tr>
  <tr><td>CONTENT_LENGTH</td><td>""" + clen + """</td></tr>
</table>""")

if body:
    print("<h2 style='color:#58a6ff;margin-top:16px;'>POST Body:</h2>")
    print("<pre style='background:#161b22;padding:12px;border-radius:4px;color:#3fb950;'>" + body + "</pre>")

print("</body></html>")
