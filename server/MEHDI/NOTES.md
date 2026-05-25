# Notes — Webserv Eval Prep

## Table of Contents

- [Networking Basics](#networking-basics)
- [HttpParser Fixes](#httpparser-fixes)
- [Why Transfer-Encoding before Content-Length](#why-transfer-encoding-before-content-length)
- [Why listen only handles port and host:port](#why-listen-only-handles-port-and-hostport)
- [Why parseBodySize only handles m and k](#why-parsebodysize-only-handles-m-and-k)

---

## Networking Basics

### IP Address and Port

Think of a computer like a giant **Apartment Building**.

| Concept | Analogy | Real value |
|---|---|---|
| IP Address | Building address | `192.168.1.5` |
| Port | Apartment number | 0–65535 |
| `localhost` | Mirror — "this computer" | always `127.0.0.1` |

Ports 0–1023 are **Privileged** — require root/admin. We use `8080` so the project runs as a regular student user without `sudo`.

---

### Config Fields: `listen`, `port`, `server_name`

| Field | What it does |
|---|---|
| `listen 0.0.0.0` | Open to the entire world (all interfaces) |
| `listen 127.0.0.1` | Only talk to yourself (private) |
| `port` | The apartment number — we chose `8080` (standard dev port) |
| `server_name` | Virtual hosting key — matched against `Host:` header to pick the right site |

`server_name` allows hosting `site1.com` and `site2.com` on the **same port**. The code looks at the `Host` header in the HTTP request to decide which one to use.

---

### What does `curl http://localhost:8080` actually do?

Four things happen in order:

1. **Resolution** — curl sees `localhost` → `127.0.0.1`
2. **Connection** — curl goes to port `8080` on that IP → `connect()`
3. **Reception** — Ayman's `accept()` opens the door
4. **Request** — curl sends: `GET / HTTP/1.1\r\nHost: localhost\r\n\r\n` — *this is exactly where HttpParser starts working*

---

### How it factors into `Server::setupSockets()`

1. Reads the `port` from config
2. Calls `htons(port)` — converts to network byte order (Big-Endian)
3. Calls `bind()` — *"I am now the owner of port 8080. Send all visitors here."*
4. Calls `listen()` — starts waiting for visitors

---

### Eval Q&A

**[mehdi]:** How does your server know which site to show if two servers listen on port 8080?

> "My code uses the `server_name` from the config. It compares the `Host` header from the HTTP request (parsed by Mehdi) against the `server_name` in the config list to find the right match."

---

## HttpParser Fixes

### Fix 1 — CRITICAL: 413 wrong reason phrase in `unchunkBody()`

**What was wrong:**
```cpp
setError(req, 413, "413 Payload Too Large");   // WRONG
```
`const.hpp` defines `STATUS_413` as `"413 Content Too Large"` (RFC 9110 updated wording). `parseBody()` already used `STATUS_413` correctly — `unchunkBody()` was inconsistent.

**Why it matters:** The ubuntu tester checks the exact HTTP reason phrase. "Payload Too Large" is old RFC 7231 wording — RFC 9110 renamed it to "Content Too Large". Mismatch = test fails.

**Fix:**
```cpp
setError(req, 413, STATUS_413);
```

**Rule going forward:** Never hardcode a status string. Always use `STATUS_XXX` from `const.hpp`.

---

### Fix 2 — `is_complete` set before `unchunkBody()` ran

**What was wrong:**
```cpp
req.is_complete = true;           // set BEFORE unchunkBody ran
unchunkBody(chunked_body, req, max_body_size);
```
Logically wrong — claimed success before knowing the outcome.

**Fix:** Remove `req.is_complete = true` from `parseBody()`. Ownership belongs entirely to `unchunkBody()`:
- Success path: `chunk_size == 0` → `req.is_complete = true`
- Error path: `setError()` → `req.is_complete = true`

---

### Fix 3 — MINOR: `isalnum()` is locale-dependent

**What was wrong:**
```cpp
if (isalnum(c))   // valid_key() in HttpParser.cpp
```
On a system with a non-ASCII locale (e.g., `fr_FR.UTF-8`), accented characters like `é` pass the check. A header key like `Contént-Type` would be accepted when it must be rejected.

**Why it matters:** HTTP header field names must be ASCII `tchar` only — RFC 7230 §3.2.6. Locale-dependent behavior makes validation non-deterministic.

**Fix:**
```cpp
if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
```

---

### Fix 4 — BUG: `return` before `setError()` — 413 never sent

**What was wrong:**
```cpp
if (total_size + chunk_size > max_body_size) {
    return;                          // exits here
    setError(req, 413, STATUS_413);  // dead code — never reached
}
```

**Fix:**
```cpp
if (total_size + chunk_size > max_body_size) {
    setError(req, 413, STATUS_413);
    return;
}
```

---

### All STATUS_XXX replacements

| Location | Before | After |
|---|---|---|
| `unchunkBody()` 413 | `"413 Payload Too Large"` | `STATUS_413` |
| `parseBody()` 411 | `"411 Length Required"` | `STATUS_411` |
| `parseRequestLine()` 501 | `"501 Not Implemented: " + method` | `STATUS_501 ": " + method` |
| `parseRequestLine()` 505 | `"505 HTTP Version Not Supported: " + version` | `STATUS_505 ": " + version` |
| `unchunkBody()` 400 hex | `"400 Bad Reqest: ..."` (typo + hardcoded) | `STATUS_400 ": Malformed hex size in chunked body"` |

`parseBody()` 413 was already `STATUS_413` — no change needed.

---

## Why Transfer-Encoding before Content-Length

**The rule — RFC 7230 §3.3.3:**
> *"If a message is received with both a Transfer-Encoding and a Content-Length header field, the Transfer-Encoding overrides the Content-Length."*

Chunked check comes first so that if both headers are present, `content-length` is completely ignored. One interpretation, no ambiguity.

**Why this matters — HTTP Request Smuggling:**

An attack that works when a proxy and a back-end server disagree on where one request ends.

```
[Browser] → [Proxy] → [Webserv]
```

Attacker sends both headers at once:
```http
POST / HTTP/1.1
Content-Length: 13
Transfer-Encoding: chunked

0\r\n\r\nSMUGGLED
```

| Who reads it | Uses | Sees |
|---|---|---|
| Proxy | `Content-Length: 13` | Body = `0\r\n\r\nSMUGGLED` → 1 request |
| Webserv | `Transfer-Encoding: chunked` | `0\r\n\r\n` = end of body; `SMUGGLED` = **start of next request** |

`SMUGGLED` is silently prepended to the next user's real request. Our parser avoids this by checking chunked first — RFC-compliant, no ambiguity.

---

## Why `listen` only handles port and host:port

Our `listen` parser handles exactly two cases:
```nginx
listen 8080;            # digits only → host = "0.0.0.0", port = 8080
listen 127.0.0.1:8080;  # colon found → host = "127.0.0.1", port = 8080
```

**Why not more?** Because the 42 subject says to be *inspired* by nginx's config format, not implement it fully. Port-only and host:port cover every eval scenario.

**[mehdi]:** What if the evaluator uses an unsupported `listen` format?

> "We implement the subset of `listen` that the subject requires. Port-only and host:port cover all eval cases. IPv6, Unix sockets, `ssl`, and `default_server` are nginx production features — none appear in the subject or eval sheet."

**What nginx also supports (we don't):**

| nginx form | Example | Why skipped |
|---|---|---|
| IPv6 | `[::]:80` | Out of scope |
| Unix socket | `unix:/var/run/nginx.sock` | Out of scope |
| Default server flag | `80 default_server` | Out of scope |
| TLS | `443 ssl` | Out of scope |
| Socket backlog | `80 backlog=512` | Out of scope |

---

## Why `parseBodySize` only handles m and k

The subject only says: *"Set the maximum allowed size for client request bodies"* — it does not specify which suffixes to support.

We chose `m`/`M` and `k`/`K` because:
1. Our eval config files use `10m`, `1m`, `100m` — we needed at least `m`
2. `k` is the natural companion (nginx supports both)
3. No eval config ever uses `g` — so we didn't implement it

nginx also supports `g`/`G` for gigabytes — we don't.

**[mehdi]:** Why not support `g` for gigabytes?

> "The subject doesn't specify suffixes. We implemented `m` and `k` to match the format used in our eval config files. Gigabytes would be trivial to add but no eval case requires it."
