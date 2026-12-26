# HTTP Error Code Reference — webserv

## Table of Contents

- [Eval Reading Order — 3 Hours](#eval-reading-order--3-hours)
- [2xx — Success](#2xx--success)
- [3xx — Redirection](#3xx--redirection)
- [4xx — Client Errors](#4xx--client-errors)
- [5xx — Server Errors](#5xx--server-errors)
- [How errors flow through the system](#how-errors-flow-through-the-system)
- [Custom error pages](#custom-error-pages-config)
- [Not used / gaps](#not-used--gaps)

---

## Eval Reading Order — 3 Hours

| # | File | Time | What to focus on |
|---|---|---|---|
| 1 | `EVAL_CHECKLIST.md` | 60 min | Every numbered block — read question, close file, say answer out loud |
| 2 | `curl.md` | 20 min | Run the Quick Status Sweep against the live server right now |
| 3 | `nginx_v2.md` | 25 min | tokenize, parseServer, parseLocation, validateConfigs, sort — eval questions at bottom |
| 4 | `http_rfc.md` | 25 min | parseRequestLine (8 checks), parseBody (chunked vs CL), HTTP smuggling defense — eval questions at bottom |
| 5 | `read.md` | 20 min | Skim TOC, read the entries you feel least confident about |
| 6 | `explain_autoindex.md` | 15 min | One Level Only section + eval questions at bottom |
| 7 | `TABLE_ERROR.md` | 5 min | Scan all codes once — know which module sets each one |
| 8 | `routing_visualizer.html` | 10 min | Open in browser, click through all 3 examples |

**Skip entirely today:**

| File | Why |
|---|---|
| `stl_cheatsheet.md` | reference doc, not for memorizing |
| `explain_makefile.md` / `makefile.md` | low eval weight |
| `nginx.md` | old version, superseded by `nginx_v2.md` |
| `ANNOT_ConfigParser.md` / `ANNOT_HttpParser.md` | covered better in `nginx_v2.md` / `http_rfc.md` |
| `HANDOFF.md` / `NOTES.md` | internal team notes |
| `RFC_LINKS.md` | just links |

**One sentence per module if asked cold:**

- **ConfigParser:** "Parse nginx-style config into `vector<ServerConfig>` — tokenize, parse server blocks and location blocks, validate for duplicates, sort locations longest-prefix first."
- **HttpParser:** "Feed raw bytes — split at `\r\n\r\n`, parse request line, parse headers lowercase, parse body by Content-Length or chunked — reject everything else with the right error code."
- **Autoindex:** "Open dir with `opendir`, loop with `readdir`, get metadata with `stat`, format into HTML table — one level only, links trigger new requests for subdirectories."

---

## 2xx — Success

| Code | Text | Who sets it | How |
|------|------|-------------|-----|
| **200** | OK | Executor | `r.status_code = 200` — GET file found, CGI output parsed OK |
| **201** | Created | Executor | `r.status_code = 201` — POST upload succeeded |
| **204** | No Content | Executor | `r.status_code = 204` — DELETE succeeded, no body returned |

---

## 3xx — Redirection

| Code | Text | Who sets it | How |
|------|------|-------------|-----|
| **301** | Moved Permanently | Router → ResponseBuilder | `directive.error_code = loc->redirect_code` (301) from config `return 301 /url` — `buildRedirect()` adds `Location:` header |
| **302** | Found | Router → ResponseBuilder | Same as 301 but with code 302 — temporary redirect |

---

## 4xx — Client Errors

| Code | Text | Who sets it | How | Trigger |
|------|------|-------------|-----|---------|
| **400** | Bad Request | HttpParser | `setError(req, 400, msg)` → `req.error_code = 400` | Empty request line, tabs in request, invalid spacing, malformed request line, too many tokens, missing colon in header, empty header key, space before colon in header, illegal header char, missing `Host` header, `Content-Length` not digits, malformed hex chunk size |
| **400** | Bad Request | Router | `err.error_code = 400` | Bad URI (empty or no leading `/`), no matching server config |
| **401** | Unauthorized | *(defined, never triggered)* | `ResponseBuilder` has `case 401` in switch | **NOT USED** — defined in `const.hpp` and `ResponseBuilder` switch but no code path ever sets `error_code = 401` |
| **403** | Forbidden | Executor | `r.status_code = 403` | File exists but `access()` check fails (no read permission) |
| **403** | Forbidden | Router | `err.error_code = 403` | `stat()` on resolved path fails — can't access directory/file |
| **404** | Not Found | Executor | `r.status_code = 404` | GET — file not found on disk |
| **404** | Not Found | Router | `err.error_code = 404` | No location match, or `access(resolved, F_OK)` fails |
| **405** | Method Not Allowed | Router | `err.error_code = 405` | Method not listed in location's `methods` directive |
| **408** | Request Timeout | *(defined, never triggered)* | `ResponseBuilder` has `case 408` in switch, `PAGE_408` defined in `const.hpp` | **NOT USED** — no slow-client timeout implemented; only CGI timeout (→ 504) |
| **411** | Length Required | HttpParser | `setError(req, 411, msg)` | POST with no `Content-Length` and no `Transfer-Encoding` |
| **413** | Content Too Large | HttpParser | `setError(req, 413, msg)` | Body exceeds `client_max_body_size` — checked in both Content-Length path and chunked path in `unchunkBody()` |
| **414** | URI Too Long | HttpParser | `setError(req, 414, msg)` | URI longer than `MAX_URI_LENGTH` (defined in `const.hpp`) |

---

## 5xx — Server Errors

| Code | Text | Who sets it | How | Trigger |
|------|------|-------------|-----|---------|
| **500** | Internal Server Error | Executor | `r.status_code = 500` | `stat()` failed on file, or file open failed during GET |
| **500** | Internal Server Error | Executor (CGI) | `buildCgiError(500)` | `fork()` failed, CGI binary not executable (`access(X_OK)` fails), temp file open failed |
| **500** | Internal Server Error | Router | `err.error_code = 500` | `stat()` on resolved path failed unexpectedly |
| **501** | Not Implemented | HttpParser | `setError(req, 501, msg)` | Method is not GET, POST, or DELETE |
| **501** | Not Implemented | Router | `err.error_code = 501` | Method passed parser but not handled by any executor branch |
| **502** | Bad Gateway | Executor (CGI) | `buildCgiError(502)` | CGI process exited with non-zero status, killed by signal, output temp file empty, or temp file unreadable |
| **504** | Gateway Timeout | Executor (CGI) | `buildCgiError(504)` | CGI process exceeded `CGI_TIMEOUT_SEC` (5 seconds) — `checkCgiTimeouts()` calls `kill(pid, SIGKILL)` |
| **505** | HTTP Version Not Supported | HttpParser | `setError(req, 505, msg)` | Version is not `HTTP/1.1` or `HTTP/1.0` |

---

## How errors flow through the system

```
HttpParser::setError()
    → req.error_code = code
    → req.is_complete = true        ← unblocks epoll loop

Server::epollLoop()
    → sees is_complete = true
    → if error_code != 0:
          response = builder.buildError(error_code, cfg)  ← checks custom error_page first
      else:
          directive = router.route(req)
          if directive.error_code != 0:
              response = builder.buildError(directive.error_code, cfg)
```

## Custom error pages (config)

```nginx
error_page 404 /errors/404.html;
error_page 413 /errors/413.html;
```

`ResponseBuilder::buildError()` checks `cfg.error_pages.count(code)` first — if found, serves that file. Otherwise generates a default HTML body.
Config accepts any code 400–599.

---

## Not used / gaps

| Code | Reason not used |
|------|-----------------|
| **401** | No auth system implemented — defined in const.hpp and ResponseBuilder but never triggered |
| **408** | No slow-client timeout — only CGI has a timeout (→ 504). `PAGE_408` and `STATUS_408` defined but dead |
| **406** | Not Acceptable — not checked (no `Accept` header validation) |
| **409** | Conflict — not used (upload overwrites silently) |
| **416** | Range Not Satisfiable — no `Range:` header support |
| **422** | Unprocessable Entity — not used |
| **429** | Too Many Requests — no rate limiting |
| **503** | Service Unavailable — server never reports overload, it just queues |
