# Handoff — webserv eval prep session

## Goal

Prepare Mehdi (ConfigParser + HttpParser owner) for the 42 webserv peer evaluation.
Two tracks running in parallel:
1. Fix any real bugs before eval
2. Build EVAL.md + RFC_LINKS.md as a defense reference document

---

## Current State

**Server is functionally complete and tested.** All 5 priority tasks resolved:

| Task | Status |
|---|---|
| TASK-A1 try/catch in main.cpp | ✅ Fixed |
| TASK-A2 closeClient kills CGI + waitpid | ✅ Already in code |
| TASK-A3 checkCgiTimeouts 5s enforcement | ✅ Already in code |
| TASK-C1 /browse/ autoindex | ✅ Already in config |
| TASK-M1 validateConfigs dup port | ✅ Not a bug — bound_ports map in setupSockets handles it correctly |

**One real bug fixed this session:**
- `HttpParser.cpp` — duplicate `Host` header now returns 400 (RFC 7230 §5.4)
- 21 RFC comments added to `HttpParser.cpp` — every rule anchored to its RFC section

---

## Files In Flight

| File | What changed |
|---|---|
| `src/parser/HttpParser.cpp` | Duplicate Host fix + 21 RFC comments added |
| `MEHDI/EVAL.md` | Large eval prep document — growing all session |
| `MEHDI/RFC_LINKS.md` | All RFC section links + gap analysis + reading list |
| `main.cpp` | try/catch already applied (from previous session) |

---

## What Changed This Session

1. **`HttpParser.cpp`** — added duplicate Host check:
   ```cpp
   if (key == "host" && req.headers.count("host") > 0) {
       setError(req, 400, "400 Bad Request: Duplicate Host header");
       return;
   }
   ```

2. **`HttpParser.cpp`** — 21 RFC comments added inline, one per rule

3. **`MEHDI/EVAL.md`** — new sections added:
   - Youssef's part (Router + Executor + ResponseBuilder) explained simply
   - Mehdi's part (ConfigParser + HttpParser) explained simply
   - Ayman's part (epoll event loop) explained simply
   - `unchunkBody()` step-by-step trace
   - Partial delivery guard explanation
   - `req.body.clear()` why it's needed
   - `buf.length() - body_start` why it's needed
   - `\r\n` / CRLF handling explanation
   - `ios::binary` explanation
   - Duplicate Host RFC rule + fix
   - Why only `root` is checked for empty
   - Header size limit gap (RFC 7230 §3.2.5)
   - RFC 7230 §2.6 versioning phrase by phrase
   - Parse HTTP as bytes not Unicode (RFC 7230 §3)
   - nginx full config hierarchy vs our config
   - `listen` directive — what we handle vs nginx
   - `client_max_body_size` — why no `g` suffix
   - `seen` struct defense
   - Duplicate config directives defense
   - Redirects 301/302 and what 101 is
   - `unchunkBody()` trace with real example

4. **`MEHDI/RFC_LINKS.md`** — created:
   - All RFC section links (RFC 7230, 7231, 3986)
   - Coverage table (what's handled vs gaps)
   - Reading list with exact sections

---

## Failed Attempts / Dead Ends

- Initially thought TASK-M1 (validateConfigs dup port) needed fixing — confirmed it's correct after checking `bound_ports` map in `setupSockets()`
- One RFC quote was imprecise: "A user agent SHOULD NOT send a message body in a GET request" — this paraphrase does NOT appear verbatim in RFC 7230. The real quote is in RFC 7231 §4.3.1: *"A payload within a GET request message has no defined semantics."* Do not cite the paraphrase to the evaluator.

---

## Next Steps

### RFC reading — continue from where we stopped

We were going through RFC 7230 section by section. Completed:
- ✅ §2.6 — Protocol versioning
- ✅ §3 — Message format overview
- ✅ §3.2 — Header fields
- ✅ §3.2.4 — Field parsing (no space before colon)
- ✅ §3.2.5 — Field limits (header size gap identified)
- ✅ §3.3 — Message body overview
- ✅ §3.3.2 — Content-Length
- ✅ §3.3.3 — Message body length algorithm

**Next to read:**
- ⬜ RFC 7230 §3.3.1 — Transfer-Encoding (user was about to read this when session ended)
- ⬜ RFC 7230 §3.4 — Handling incomplete messages
- ⬜ RFC 7230 §3.5 — Message parsing robustness
- ⬜ RFC 7230 §4.1 — Chunked transfer encoding (full section)
- ⬜ RFC 7231 §4 — Request methods (GET, POST, DELETE semantics)

### Still to add to EVAL.md

- RFC 7230 §3.3.1 Transfer-Encoding simplified
- RFC 7230 §4.1 chunked encoding full explanation
- Mehdi's ConfigParser explained same way as HttpParser (function by function)

### Possible remaining bugs to check

- Duplicate `Content-Length` header — map silently overwrites, no 400 returned
  (same issue as duplicate Host was before the fix this session)
- `Expect: 100-continue` — not handled (minor, eval unlikely to test)

---

## What We Are Aiming For

- Mehdi can explain every line of HttpParser.cpp and ConfigParser.cpp to an evaluator
- Every response is anchored to an RFC section
- EVAL.md is a complete self-contained defense reference readable the morning of eval
- RFC_LINKS.md has every link needed for NotebookLM study

---

## Key Defense Lines to Remember

- **chunked before content-length**: RFC 7230 §3.3.3 — Transfer-Encoding overrides Content-Length — eliminates HTTP Request Smuggling
- **duplicate Host → 400**: RFC 7230 §5.4 — MUST respond 400 for more than one Host
- **validateConfigs**: same port + same server_name → fatalError; same port + different server_name → valid virtual hosting via bound_ports map
- **seen struct**: stack-allocated bool flags, one per directive — detects duplicates without value comparison (needed for autoindex where both `on` and `off` are valid values)
- **root only checked for empty**: only directive with no safe fallback — empty root → path resolves to `/` → filesystem exposure
