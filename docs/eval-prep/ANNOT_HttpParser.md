# HttpParser.cpp — Line Annotations

Every decision explained: what the line does, why it exists, where the rule comes from.

## Table of Contents

- [setError()](#seterror)
- [parse() — main entry](#parse--main-entry)
- [parseRequestLine()](#parserequestline)
- [valid_key()](#valid_key)
- [parseHeaders()](#parseheaders)
- [parseBody()](#parsebody)
- [unchunkBody()](#unchunkbody)
- [Summary Table](#summary-table)

---

## setError()

```cpp
req.error_code = code;
req.is_complete = true;
```
> Sets the error code AND marks the request complete in one call. `is_complete = true` is the signal that unblocks Ayman's epoll loop — without it the loop keeps waiting for more data that will never fix the error, hanging the connection.
> **RFC 7230 §3** — a response must be sent when a request is rejected. Setting `is_complete` triggers that path immediately.

---

## parse() — main entry

```cpp
size_t header_end = raw_buffer.find("\r\n\r\n");
if (header_end == string::npos)
    return;
```
> If the four-byte sequence `\r\n\r\n` is not yet in the buffer, headers are not complete — return silently and wait for more data. Ayman's epoll loop calls `parse()` again on the next `recv()` event with more bytes appended.
> **RFC 7230 §3** — *"The header section is terminated by an empty line (CRLF CRLF)."*

```cpp
if (request.method.empty()) {
```
> Guard: parse headers only once. Because `parse()` is called on every epoll event (data keeps arriving), without this check headers would be re-parsed on every call. `method.empty()` is false after the first successful parse.

```cpp
parseBody(raw_buffer, header_end + 4, max_body_size, request);
```
> `header_end + 4` is the body start — skip the 4 bytes of `\r\n\r\n` to land on the first byte of the body.

---

## parseRequestLine()

```cpp
if (line.empty() || line.find_first_not_of(' ') == string::npos) {
    setError(req, 400, ...);
```
> A line that is empty or only spaces has no valid request line. Reject immediately with 400.
> **RFC 7230 §3.1.1** — request-line must contain method, target, and version.

```cpp
if (line[i] == '\t') {
    setError(req, 400, "400 Bad Request: Tabs not allowed");
```
> RFC explicitly forbids tabs in the request line. The separator between tokens is SP (space), not HTAB.
> **RFC 7230 §3.1.1** — *"request-line = method SP request-target SP HTTP-version CRLF"* — SP only, not HTAB.

```cpp
if (space_count != 2 || line[0] == ' ' || line[line.length()-1] == ' ' || line.find("  ") != string::npos) {
    setError(req, 400, "400 Bad Request: Invalid spacing");
```
> Exactly 3 tokens separated by exactly 2 single spaces. Leading space, trailing space, or double space all indicate a malformed line.
> **RFC 7230 §3.1.1** — the grammar allows exactly one SP between each element.

```cpp
string extra;
if (ss >> extra) {
    setError(req, 400, "400 Bad Request: Too many tokens in request line");
```
> After extracting method, URI, version — if a 4th token exists the request line is malformed.
> **RFC 7230 §3.1.1** — request-line has exactly 3 fields.

```cpp
if (method != "GET" && method != "POST" && method != "DELETE") {
    setError(req, 501, ...);
```
> Only GET, POST, DELETE are required by the 42 subject. Any other method (PATCH, PUT, OPTIONS…) returns **501 Not Implemented** — not 405, which means "known method, not allowed here". 501 means the server does not support it at all.
> **RFC 7231 §6.6.2** — *"501 indicates the server does not support the functionality required."*
> **42 Subject** — only GET, POST, DELETE are required.

```cpp
if (full_uri.length() > 8192) {
    setError(req, 414, ...);
```
> URIs longer than 8192 bytes get a **414 URI Too Long** response. 8192 is the industry-standard limit (Apache and nginx both use it).
> **RFC 7230 §3.1.1** — *"A server that receives a request-target that is too long MUST respond with a 414 (URI Too Long) status code."*

```cpp
if (full_uri[0] != '/') {
    setError(req, 400, ...);
```
> In origin-form (the standard request format), URIs must start with `/`. A URI without a leading `/` is either a proxy absolute-form (we don't support) or malformed.
> **RFC 7230 §5.3.1** — *"origin-form = absolute-path ['?' query]"* where absolute-path begins with `/`.

```cpp
if (version != "HTTP/1.1") {
    setError(req, 505, ...);
```
> The 42 subject requires HTTP/1.1. Any other version returns **505 HTTP Version Not Supported**.
> **RFC 7230 §2.6** — *"A server MUST respond with a 505 status code if the HTTP-version is not supported."*
> **42 Subject** — HTTP/1.1 is the required version.

```cpp
size_t q = full_uri.find('?');
if (q != string::npos) {
    req.query_string = full_uri.substr(q + 1);
    req.uri          = full_uri.substr(0, q);
}
```
> Split the URI at `?` — everything before is the path, everything after is the query string. The query string is stored separately so Youssef can pass it to CGI scripts as `QUERY_STRING`.
> **RFC 3986 §3.4** — *"The query component is indicated by the first '?' character."*
> **RFC 3875 §4.1.7** — *"QUERY_STRING MUST be set to the query portion of the script URI."*

---

## valid_key()

```cpp
const string allowed_symbols = "!#$%&'*+-.^_`|~";
```
> The exact set of non-alphanumeric characters allowed in an HTTP header field name (called `tchar` in the RFC). Any other character — space, `@`, `(`, etc. — makes the header invalid.
> **RFC 7230 §3.2.6** — *"tchar = '!' / '#' / '$' / '%' / '&' / '\'' / '*' / '+' / '-' / '.' / '^' / '_' / '\`' / '|' / '~' / DIGIT / ALPHA"*

---

## parseHeaders()

```cpp
string key = toLower(line.substr(0, colon));
```
> All header keys stored lowercase. RFC says header names are case-insensitive, so we normalize to lowercase on ingestion. This way Youssef always does `req.headers["content-type"]` — never worries about case. Team contract: Mehdi stores lowercase, Youssef reverses to `HTTP_CONTENT_TYPE` for CGI envp.
> **RFC 7230 §3.2** — *"Each header field name is case-insensitive."*
> **Team Contract** — lowercase keys always, no exceptions.

```cpp
if (colon > 0 && isspace(line[colon - 1])) {
    setError(req, 400, "400 Bad Request: Space before colon");
```
> A space before the colon (`Content-Type : text/html`) is not allowed. Accepting it enables request-smuggling attacks where a proxy and server disagree on header boundaries.
> **RFC 7230 §3.2.4** — *"No whitespace is allowed between the header field-name and colon."*

```cpp
if (req.headers.count("host") == 0) {
    setError(req, 400, "400 Bad Request: Missing mandatory 'Host' header");
```
> Every HTTP/1.1 request MUST include a `Host` header. Without it, virtual hosting is impossible — the router cannot select which `ServerConfig` to use.
> **RFC 7230 §5.4** — *"A client MUST send a Host header field in all HTTP/1.1 request messages."*

---

## parseBody()

```cpp
if (req.method == "GET" || req.method == "DELETE") {
    req.is_complete = true;
    return;
}
```
> GET and DELETE have no body. Mark complete immediately so Ayman can route the request without waiting for body data that will never arrive.
> **RFC 7231 §4.3.1** — *"A payload within a GET request message has no defined semantics."*
> **RFC 7231 §4.3.5** — same for DELETE.

```cpp
/*! RFC 7230 Section 3.3.3: If both Transfer-Encoding AND Content-Length
    are present, ignore Content-Length and use Transfer-Encoding. */
if (...req.headers["transfer-encoding"] == "chunked") {
```
> When both headers appear, Transfer-Encoding wins. A client that sends both is signaling that the body is chunked — Content-Length may be stale or wrong.
> **RFC 7230 §3.3.3** — *"If Transfer-Encoding and Content-Length are both present, Transfer-Encoding overrides Content-Length."*

```cpp
if (buf.size() >= body_start + 5)
{
    if (buf.compare(buf.size() - 5, 5, "0\r\n\r\n") == 0)
```
> **Guard `>= body_start + 5`:** prevents integer underflow when computing `buf.size() - 5` on a nearly-empty buffer.
> **`buf.compare(buf.size()-5, 5, "0\r\n\r\n")`:** checks only the last 5 bytes — O(1) instead of scanning the entire buffer with `find()`. The terminator is always at the end. On 100MB+ uploads, the old `find()` approach rescanned everything on each epoll event → O(N²) → server freeze. This fixed it.
> **RFC 7230 §4.1** — *"The last chunk is indicated by a chunk-size of zero: `0\r\n\r\n`."*

```cpp
if (!isalldigits(req.headers["content-length"])) {
    setError(req, 400, ...);
```
> Content-Length must be a decimal integer — digits only. A value like `10abc` or `-5` is malformed → 400.
> **RFC 7230 §3.3.2** — *"Content-Length = 1\*DIGIT"*

```cpp
if (target_size > max_body_size) {
    setError(req, 413, "413 Payload Too Large");
```
> If the declared body size exceeds `client_max_body_size` from the config, reject before reading the body. The 42 subject explicitly requires this.
> **42 Subject** — *"Limit the client body size."*
> **nginx** — `client_max_body_size` directive, default 1MB, same behavior.

```cpp
size_t bytes_received = buf.length() - body_start;
if (bytes_received >= target_size) {
    req.body = buf.substr(body_start, target_size);
    req.is_complete = true;
}
else {return;}
```
> If not enough bytes have arrived yet, return without setting `is_complete`. Ayman appends the next `recv()` data and calls `parse()` again. Non-blocking epoll pattern — never block, always return and wait for the next event.

```cpp
setError(req, 411, "411 Length Required");
```
> A POST with neither `Content-Length` nor `Transfer-Encoding` has no defined body length — we don't know when it ends. Accepting it would require reading until connection close, which breaks keep-alive.
> **RFC 7230 §3.3.2** — *"A server MAY respond with 411 if it refuses to accept a request without a defined message body length."*

---

## unchunkBody()

```cpp
req.body.clear();
```
> Clear before accumulating chunks. Ensures no stale data if the function were called more than once.

```cpp
size_t crlf_pos = chunked.find("\r\n", pos);
if (crlf_pos == string::npos)
    break;
```
> Each chunk starts with a size line ending in `\r\n`. If no CRLF is found, the data is incomplete — break and wait for more. `break` (not `return`) because we haven't hit an error, just incomplete data.
> **RFC 7230 §4.1** — *"chunk = chunk-size CRLF chunk-data CRLF"*

```cpp
if (hex_str.empty() || hex_str.find_first_not_of("0123456789abcdefABCDEF") != string::npos) {
    setError(req, 400, ...);
```
> Chunk size must be valid hexadecimal. Empty or non-hex characters mean the chunked data is malformed → 400.
> **RFC 7230 §4.1** — *"chunk-size = 1\*HEXDIG"*

```cpp
if (chunk_size == 0) {
    req.is_complete = true;
    return;
}
```
> The terminator chunk. `chunk_size == 0` means the client finished sending. This is the **only correct place** to set `is_complete` in chunked mode — it means decoding fully succeeded. Setting it outside (after `unchunkBody()` returns) would also mark error paths as complete.
> **RFC 7230 §4.1** — *"last-chunk = 1\*('0') CRLF"*

```cpp
if (total_size + chunk_size > max_body_size) {
    setError(req, 413, ...);
```
> Check the running total BEFORE appending — avoids allocating memory that will be rejected. Checks cumulative size, not just the current chunk size.
> **42 Subject** — body size limit must be enforced.

```cpp
if (chunked.length() < data_start + chunk_size + 2)
    break;
```
> `+2` accounts for the `\r\n` that follows each chunk's data. If not enough bytes yet, break and wait.
> **RFC 7230 §4.1** — each chunk ends with CRLF after the data.

```cpp
pos = data_start + chunk_size + 2;
```
> Advance past the chunk data AND its trailing `\r\n` to the start of the next chunk's size line.
> **RFC 7230 §4.1** — *"chunk = chunk-size CRLF chunk-data CRLF"* — the trailing CRLF is part of the chunk format.

---

## Summary Table

| Code / Variable | What it does | Subject rule | RFC | nginx |
|---|---|---|---|---|
| `find("\r\n\r\n")` | Wait for complete headers | Required | RFC 7230 §3 | standard |
| `request.method.empty()` guard | Parse headers exactly once | — | — | — |
| tab check → 400 | Reject HTAB in request line | — | RFC 7230 §3.1.1 | strict |
| `space_count != 2` → 400 | Exactly 2 SPs in request line | — | RFC 7230 §3.1.1 | strict |
| method 501 | Only GET/POST/DELETE supported | 42 Subject | RFC 7231 §6.6.2 | — |
| URI `> 8192` → 414 | Max URI length | — | RFC 7230 §3.1.1 | 8192 default |
| URI `[0] != '/'` → 400 | Origin-form URI must start with / | — | RFC 7230 §5.3.1 | — |
| `version != "HTTP/1.1"` → 505 | Only HTTP/1.1 accepted | 42 Subject | RFC 7230 §2.6 | — |
| `req.query_string` split at `?` | Query string for CGI | CGI required | RFC 3986 §3.4, RFC 3875 §4.1.7 | standard |
| `allowed_symbols` in `valid_key()` | RFC token chars only in header name | — | RFC 7230 §3.2.6 | strict |
| `toLower(key)` | Normalize header keys lowercase | Team contract | RFC 7230 §3.2 | standard |
| space before colon → 400 | Strict header format | — | RFC 7230 §3.2.4 | strict |
| Host required → 400 | Mandatory in HTTP/1.1 | — | RFC 7230 §5.4 | required |
| GET/DELETE `is_complete = true` | No body for these methods | — | RFC 7231 §4.3.1, §4.3.5 | standard |
| TE overrides CL | Transfer-Encoding takes priority | — | RFC 7230 §3.3.3 | standard |
| last-5-bytes check `buf.compare` | O(1) chunked terminator check | — | RFC 7230 §4.1 | performance |
| `>= body_start + 5` guard | Prevent underflow on small buffer | — | — | — |
| digits-only CL → 400 | Content-Length is decimal | — | RFC 7230 §3.3.2 | strict |
| `target_size > max_body_size` → 413 | Body size limit | 42 Subject | — | `client_max_body_size` |
| partial body wait (no `is_complete`) | Non-blocking epoll pattern | Required | — | standard |
| 411 for POST no CL/TE | Body framing required on POST | — | RFC 7230 §3.3.2 | standard |
| `req.body.clear()` | Clean state before decode | — | — | — |
| hex validation → 400 | Chunk size must be HEXDIG | — | RFC 7230 §4.1 | — |
| `chunk_size == 0` → `is_complete` | Only success path sets complete | — | RFC 7230 §4.1 | — |
| `total_size + chunk_size` check | Cumulative size enforcement | 42 Subject | — | `client_max_body_size` |
| `data_start + chunk_size + 2` | Skip chunk data + trailing CRLF | — | RFC 7230 §4.1 | — |
