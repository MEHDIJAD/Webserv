# HttpParser.cpp — RFC Annotation

Every code block in order. Under each block: exact RFC quote + other resources to know.

RFC sources used:
- RFC 7230 — HTTP/1.1 Message Syntax and Routing
- RFC 7231 — HTTP/1.1 Semantics and Content
- RFC 3986 — URI Generic Syntax
- RFC 3875 — CGI/1.1

## Table of Contents

- [setError()](#seterror)
- [parse() — Main Entry](#parse--main-entry)
- [parseRequestLine()](#parserequestline)
- [valid_key()](#valid_key)
- [parseHeaders()](#parseheaders)
- [parseBody()](#parsebody)
- [unchunkBody()](#unchunkbody)
- [Eval Questions](#eval-questions)

---

## setError()

```cpp
void HttpParser::setError(HttpRequest &req, int code, const string &msg)
{
    cerr << BOLD_RED << "[HttpParser] " << msg << RESET_COLOR << endl;
    req.error_code = code;
    req.is_complete = true;
}
```

**RFC 7230 §3:** The server MUST send a response when it rejects a request. Setting `is_complete = true` is the signal that unblocks Ayman's epoll loop — without it the loop keeps waiting for more bytes from a connection that will never send a valid request.

**Why both `error_code` AND `is_complete`:**
- `error_code` → tells `dispatch()` which error response to build (400, 413, etc.)
- `is_complete = true` → tells Ayman to stop reading and start the response pipeline

**Design:** One call site per error path (~15 uses across the parser). Consistent format, consistent behavior.

---

## parse() — Main Entry

### Header terminator check

```cpp
size_t header_end = raw_buffer.find("\r\n\r\n");
if (header_end == string::npos)
    return;
```

**RFC 7230 §3 — Message Format:**
> "The normal procedure for parsing an HTTP message is to read the start-line into a structure, read each header field into a hash table by field name until the empty line, and then use the parsed data to determine if a message body is expected."

The "empty line" is `\r\n\r\n` — two consecutive CRLFs. If not yet in the buffer, headers are incomplete. Return silently and wait for the next `recv()` event from Ayman.

**RFC 7230 §3.5:**
> "Although the line terminator for the start-line and header fields is the sequence CRLF, a recipient MAY recognize a single LF as a line terminator."

We do NOT implement the LF-only fallback. We require strict `\r\n\r\n`. This is fine — all real browsers and clients send proper CRLF.

---

### Parse-once guard

```cpp
if (request.method.empty()) {
    string header_block = raw_buffer.substr(0, header_end + 2);
    parseRequestLine(...);
    parseHeaders(...);
}
```

**Why `method.empty()` check:** `parse()` is called on every epoll `EPOLLIN` event. TCP can deliver a request in multiple segments. Without this guard, headers would be re-parsed on every `recv()` — wasting CPU and potentially corrupting state. `method.empty()` is `false` after the first successful `parseRequestLine()`.

---

### Body start offset

```cpp
parseBody(raw_buffer, header_end + 4, max_body_size, request);
```

`header_end` is the position of `\r` in `\r\n\r\n`. The body starts at `header_end + 4` — skipping the 4 bytes `\r\n\r\n`.

---

## parseRequestLine()

### Empty / whitespace-only line

```cpp
if (line.empty() || line.find_first_not_of(' ') == string::npos) {
    setError(req, 400, STATUS_400 ": (Empty/Spaces)");
```

**RFC 7230 §3.1.1:**
> "request-line = method SP request-target SP HTTP-version CRLF"

A line with no non-space characters has no valid method, target, or version. Reject with 400.

---

### Tab in request line

```cpp
if (line[i] == '\t') {
    setError(req, 400, STATUS_400 ": Tabs not allowed");
```

**RFC 7230 §3.1.1:**
> "request-line = method SP request-target SP HTTP-version CRLF"

The grammar uses `SP` (0x20, space) — not `HTAB` (0x09, tab). Tabs are not allowed in the request line. RFC 7230 §3.5 further notes that obs-fold (tab continuation) is forbidden in request targets.

---

### Exactly 2 spaces

```cpp
if (space_count != 2 || line[0] == ' ' || line[line.length()-1] == ' '
    || line.find("  ") != string::npos) {
    setError(req, 400, STATUS_400 ": Invalid spacing");
```

**RFC 7230 §3.1.1:**
> "request-line = method SP request-target SP HTTP-version CRLF"

Exactly one `SP` between each of the three tokens. Leading space = method is empty. Trailing space = version has a trailing space. Double space = extra empty token between fields. All are malformed.

---

### Extra tokens check

```cpp
string extra;
if (ss >> extra) {
    setError(req, 400, STATUS_400 ": Too many tokens in request line");
```

**RFC 7230 §3.1.1:** The request-line has exactly 3 fields: method, request-target, HTTP-version. A 4th token is a malformed line.

---

### Method validation — 501

```cpp
if (method != "GET" && method != "POST" && method != "DELETE") {
    setError(req, 501, STATUS_501 ": " + method);
```

**RFC 7231 §6.6.2 — 501 Not Implemented:**
> "The 501 (Not Implemented) status code indicates that the server does not support the functionality required to fulfill the request. This is the appropriate response when the server does not recognize the request method and is not capable of supporting it for any resource."

**NOT 405 — why?** 405 means "I know this method but it's not allowed for this resource." 501 means "I don't know or support this method at all." `PATCH`, `PUT`, `OPTIONS` are 501 — the server doesn't implement them. 405 is for when `DELETE` is sent to a location that only allows `GET`.

**42 Subject:** Only GET, POST, DELETE are required.

---

### URI length — 414

```cpp
if (full_uri.length() > 8192) {
    setError(req, 414, "414 URI Too Long");
```

**RFC 7230 §3.1.1:**
> "A server that receives a request-target that is too long MUST respond with a 414 (URI Too Long) status code."

8192 bytes is the industry-standard limit — Apache and nginx both use it. The RFC doesn't define a specific number; we chose 8192 to match real-world servers.

---

### URI must start with /

```cpp
if (full_uri[0] != '/') {
    setError(req, 400, STATUS_400 ": URI must start with '/'");
```

**RFC 7230 §5.3.1 — origin-form:**
> "origin-form = absolute-path ['?' query]"

The absolute-path starts with `/`. We only support origin-form (the standard browser request format). A URI without leading `/` is either absolute-form (proxy requests — we don't support) or malformed.

---

### HTTP version — 505

```cpp
if (version != "HTTP/1.1") {
    setError(req, 505, STATUS_505 ": " + version);
```

**RFC 7230 §2.6 — Protocol Versioning:**
> "A server can send a 505 (HTTP Version Not Supported) response if it wishes, for any reason, to refuse service of the client's major protocol version."

**42 Subject:** HTTP/1.1 is the required version. HTTP/1.0 requests (no `Host:` header, no persistent connections) return 505. HTTP/2 and HTTP/3 requests return 505.

---

### Query string split

```cpp
size_t q = full_uri.find('?');
if (q != string::npos) {
    req.query_string = full_uri.substr(q + 1);
    req.uri          = full_uri.substr(0, q);
} else {
    req.uri = full_uri;
}
```

**RFC 3986 §3.4 — Query Component (exact text):**
> "The query component contains non-hierarchical data that, along with data in the path component (Section 3.3), serves to identify a resource within the scope of the URI's scheme and naming authority (if any). The query component is indicated by the first question mark ('?') character and terminated by a number sign ('#') character or by the end of the URI."

**RFC 3875 §4.1.7 — QUERY_STRING (exact text):**
> "The QUERY_STRING variable contains a URL-encoded search or parameter string; it provides information to the CGI script to affect or refine the document to be returned by the script. [...] The server MUST set this variable; if the Script-URI does not include a query component, the QUERY_STRING MUST be defined as an empty string ('')."

**Why split here:** Youssef's CGI executor uses `req.query_string` to build the `QUERY_STRING` environment variable. The router uses `req.uri` (without query) to match location prefixes and resolve filesystem paths.

---

## valid_key()

```cpp
const string allowed_symbols = "!#$%&'*+-.^_`|~";
for (size_t i = 0; i < key.length(); i++) {
    char c = key[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
        continue;
    if (allowed_symbols.find(c) != string::npos)
        continue;
    return false;
}
```

**RFC 7230 §3.2.6 — tchar (exact text):**
> `tchar = "!" / "#" / "$" / "%" / "&" / "'" / "*" / "+" / "-" / "." / "^" / "_" / "`" / "|" / "~" / DIGIT / ALPHA`

A header field-name is a "token" = `1*tchar`. Any character outside this set (space, `@`, `(`, `:`, etc.) makes the header name invalid → 400.

**Why validate:** An attacker could inject fake headers with unusual characters to confuse proxies and cause request smuggling. Strict validation at parse time blocks this.

---

## parseHeaders()

### Lowercase normalization

```cpp
string key = toLowerStr(line.substr(0, colon));
```

**RFC 7230 §3.2 — Header Fields (exact text):**
> "Each header field consists of a case-insensitive field name followed by a colon (':'), optional leading whitespace, the field value, and optional trailing whitespace."

Header names are case-insensitive. We normalize to lowercase on ingestion. This way Youssef always does `req.headers["content-type"]` — never worries about case variants like `Content-Type`, `CONTENT-TYPE`, or `content-type`.

**Team contract:** Mehdi stores lowercase → Youssef reverses to `HTTP_CONTENT_TYPE` for CGI `envp[]`.

---

### Space before colon — 400

```cpp
if (colon > 0 && isspace(line[colon - 1])) {
    setError(req, 400, STATUS_400 ": Space before colon in header");
```

**RFC 7230 §3.2.4 — Field Parsing (exact text):**
> "No whitespace is allowed between the header field-name and colon. In the past, differences in the handling of such whitespace have led to security vulnerabilities in request routing and response handling."

And:
> "A server MUST reject any received request message that contains whitespace between a header field-name and colon with a response code of 400 (Bad Request)."

**Security:** A space before the colon was historically used in HTTP request smuggling attacks — a proxy and an origin server would disagree on whether `Content-Length ` (with trailing space) is a valid header, allowing hidden requests to be smuggled through.

---

### Missing colon — 400

```cpp
size_t colon = line.find(":");
if (colon == string::npos) {
    setError(req, 400, STATUS_400 ": Missing colon in header");
```

**RFC 7230 §3.2:** Every header field has the form `field-name ":" OWS field-value OWS`. A line without `:` is not a valid header — reject with 400.

---

### Duplicate Host — 400

```cpp
if (key == "host" && req.headers.count("host") > 0) {
    setError(req, 400, STATUS_400 ": Duplicate Host header");
```

**RFC 7230 §5.4 — Host (exact text):**
> "A client MUST send a Host header field in all HTTP/1.1 request messages. [...] A server MUST respond with a 400 (Bad Request) status code to any HTTP/1.1 request message that lacks a Host header field and to any request message that contains more than one Host header field or a Host header field with an invalid field value."

Two `Host:` headers → 400. This is a mandatory check.

---

### Duplicate Content-Length — 400

```cpp
if (key == "content-length" && req.headers.count("content-length") > 0) {
    setError(req, 400, STATUS_400 ": Duplicate Content-Length header");
```

**RFC 7230 §3.3.2 — Content-Length (exact text):**
> "If a message is received that has multiple Content-Length header fields with field-values consisting of the same decimal value, or a single Content-Length header field with a field value containing a list of identical decimal values (e.g., 'Content-Length: 42, 42'), the recipient MUST either reject the message as invalid [...] A user agent MUST NOT send a message body in a GET request."

**Security:** HTTP Request Smuggling. If a proxy reads the first Content-Length and a server reads the second, they disagree on where the request ends. A hidden second request can be smuggled in the gap.

---

### Missing Host — 400

```cpp
if (req.headers.count("host") == 0) {
    setError(req, 400, STATUS_400 ": Missing mandatory 'Host' header");
```

**RFC 7230 §5.4 (exact text):**
> "A client MUST send a Host header field in all HTTP/1.1 request messages."
> "A server MUST respond with a 400 (Bad Request) status code to any HTTP/1.1 request message that lacks a Host header field."

**Why Host is mandatory:** Without `Host:`, virtual hosting is impossible — the router cannot select which `ServerConfig` handles the request. Multiple sites share the same IP:port; `Host:` is the only way to distinguish them.

---

## parseBody()

### GET and DELETE have no body

```cpp
if (req.method == "GET" || req.method == "DELETE") {
    req.is_complete = true;
    return;
}
```

**RFC 7231 §4.3.1 — GET (exact text):**
> "A payload within a GET request message has no defined semantics; sending a payload body on a GET request might cause some existing implementations to reject the request."

**RFC 7231 §4.3.5 — DELETE (exact text):**
> "A payload within a DELETE request message has no defined semantics; sending a payload body on a DELETE request might cause some existing implementations to reject the request."

Mark complete immediately. Ayman can route without waiting for body bytes that will never arrive.

---

### Transfer-Encoding takes priority over Content-Length

```cpp
if ((req.headers.find("transfer-encoding") != req.headers.end())
    && req.headers["transfer-encoding"] == "chunked") {
    // chunked path
}
else if (req.headers.find("content-length") != req.headers.end()) {
    // content-length path
}
```

**RFC 7230 §3.3.3 — Message Body Length (exact text):**
> "If a message is received with both a Transfer-Encoding and a Content-Length header field, the Transfer-Encoding overrides the Content-Length. Such a message might indicate an attempt to perform request smuggling (Section 9.5) and ought to be handled as an error."

When both headers are present, we use chunked. The Content-Length may be wrong or set by an attacker.

---

### Last-5-bytes gate for chunked

```cpp
if (buf.size() >= body_start + 5)
{
    if (buf.compare(buf.size() - 5, 5, "0\r\n\r\n") == 0)
    {
        string chunked_body = buf.substr(body_start);
        unchunkBody(chunked_body, req, max_body_size);
    }
}
```

**RFC 7230 §4.1 — Chunked Transfer Coding:**
```
chunked-body   = *chunk
                 last-chunk
                 trailer-part
                 CRLF

chunk          = chunk-size [ chunk-ext ] CRLF
                 chunk-data
                 CRLF

chunk-size     = 1*HEXDIG

last-chunk     = 1*("0") [ chunk-ext ] CRLF
```

The last chunk has size zero → `0\r\n\r\n` (zero + CRLF + empty trailer + CRLF = 5 bytes at end).

**`buf.compare(buf.size() - 5, 5, "0\r\n\r\n")`:** O(1) check — only the last 5 bytes. Not `find()` which would scan the whole buffer. On a 100MB upload this makes the difference between O(N²) and O(N).

**`>= body_start + 5` guard:** Prevents integer underflow when the buffer is smaller than 5 bytes.

---

### Content-Length must be digits only

```cpp
if (!isalldigits(req.headers["content-length"])) {
    setError(req, 400, STATUS_400 ": Content-Length must be digits only");
```

**RFC 7230 §3.3.2 — Content-Length (exact text):**
> "Content-Length = 1*DIGIT"

Content-Length is a decimal integer — only digits 0–9. A value like `"10abc"` or `"-5"` is malformed → 400.

---

### Content-Length > max_body_size → 413

```cpp
if (target_size > max_body_size) {
    setError(req, 413, STATUS_413);
```

**42 Subject:** §IV.3 — *"Set the maximum allowed size for client request bodies."*

**nginx official:** `client_max_body_size` directive — same behavior. nginx returns 413 before reading the body if Content-Length exceeds the limit.

**RFC 7231 §6.5.11:** 413 Content Too Large — the server is unwilling to process a request because the payload is larger than the server is willing or able to process.

---

### Partial body — wait for more bytes

```cpp
size_t bytes_received = buf.length() - body_start;
if (bytes_received >= target_size) {
    req.body = buf.substr(body_start, target_size);
    req.is_complete = true;
}
else {return;}
```

**Non-blocking epoll pattern:** TCP can deliver a POST body in multiple segments. If not enough bytes have arrived yet, return without setting `is_complete`. Ayman appends the next `recv()` data and calls `parse()` again. We never block — always return and wait for the next EPOLLIN event.

---

### No Content-Length, no Transfer-Encoding → 411

```cpp
setError(req, 411, STATUS_411);
```

**RFC 7230 §3.3.2 (exact text):**
> "A user agent SHOULD send a Content-Length in a request message when no Transfer-Encoding is sent and the request method defines a meaning for an enclosed payload body."
> "A server MAY respond with 411 (Length Required) if it refuses to accept a request without a defined message body length."

A POST with neither header has no defined body framing. We don't know when the body ends. 411 is the correct response.

---

## unchunkBody()

### Clear before accumulating

```cpp
req.body.clear();
```

We use `req.body.append()` inside the loop — not `=`. If `req.body` has any stale data from a previous call, append would corrupt the result. `clear()` guarantees a clean start.

---

### Find chunk size line

```cpp
size_t crlf_pos = chunked.find("\r\n", pos);
if (crlf_pos == string::npos)
    break;
```

**RFC 7230 §4.1:**
> `chunk = chunk-size [ chunk-ext ] CRLF chunk-data CRLF`

Each chunk starts with its size (in hex) followed by `\r\n`. If no CRLF found — data is incomplete. `break` (not `return`) — incomplete is not an error, just not done yet.

---

### Hex validation — 400

```cpp
if (hex_str.empty() || hex_str.find_first_not_of("0123456789abcdefABCDEF") != string::npos) {
    setError(req, 400, STATUS_400 ": Malformed hex size in chunked body");
```

**RFC 7230 §4.1:**
> `chunk-size = 1*HEXDIG`

Valid hexadecimal: `0-9`, `a-f`, `A-F`. Empty size line or any character outside this set → 400 Bad Request. This catches `XZ`, `5!`, `G`, `-5` — all invalid.

---

### Last chunk → is_complete

```cpp
if (chunk_size == 0) {
    req.is_complete = true;
    return;
}
```

**RFC 7230 §4.1:**
> `last-chunk = 1*("0") [ chunk-ext ] CRLF`

A chunk with size zero signals the end of the chunked body. This is the ONLY correct place to set `is_complete` in chunked mode — it means full decoding succeeded. Setting it outside `unchunkBody()` (after the function returns) would also mark error paths as complete.

---

### Cumulative size check → 413

```cpp
if (total_size + chunk_size > max_body_size) {
    setError(req, 413, STATUS_413);
```

**42 Subject:** Body size limit must be enforced for chunked bodies too.

**Why cumulative:** Check the running total BEFORE appending. Avoids allocating memory that will be rejected. Checks the total assembled size, not just the current chunk. Two 12-byte chunks = 24 bytes total → exceeds a 20-byte limit even though each chunk alone is fine.

---

### Incomplete chunk data — wait

```cpp
if (chunked.length() < data_start + chunk_size + 2)
    break;
```

**RFC 7230 §4.1:** `chunk = chunk-size CRLF chunk-data CRLF`

The `+2` accounts for the trailing `\r\n` after each chunk's data. If not enough bytes in buffer yet, `break` and wait for more TCP data.

---

### Advance past chunk + trailing CRLF

```cpp
pos = data_start + chunk_size + 2;
```

**RFC 7230 §4.1:** `chunk = chunk-size CRLF chunk-data CRLF`

Advance past: chunk data bytes (`chunk_size`) + trailing CRLF (`+2`). The next `pos` is the start of the next chunk's size line.

---

## Eval Questions

---

**Q: What is the difference between 400, 411, 413, 501, 505?**

| Code | Name | When |
|---|---|---|
| 400 | Bad Request | Malformed request line, bad header, invalid chunked data |
| 411 | Length Required | POST with no Content-Length and no Transfer-Encoding |
| 413 | Content Too Large | Body exceeds `client_max_body_size` |
| 501 | Not Implemented | Method is not GET, POST, or DELETE |
| 505 | HTTP Version Not Supported | Not HTTP/1.1 |

---

**Q: Why does your parser set `is_complete = true` even on errors?**
> `is_complete = true` is the signal that tells Ayman's epoll loop: "stop waiting for more data, route this now." Without it, the loop keeps calling `recv()` on a connection that already has an error. We need both `error_code != 0` AND `is_complete = true` to trigger the error response path.

---

**Q: What happens when a chunked request arrives in two TCP segments?**
> First `recv()`: buffer has partial data, `buf.size() - 5` might not end with `0\r\n\r\n` → `parseBody()` returns without calling `unchunkBody()`. Second `recv()`: Ayman appends more bytes, calls `parse()` again. Now the buffer ends with `0\r\n\r\n` → `unchunkBody()` runs and decodes the complete body.

---

**Q: Why do we check `buf.compare(buf.size() - 5, 5, "0\r\n\r\n")` instead of `buf.find("0\r\n\r\n")`?**
> `find()` scans the entire buffer every time `parse()` is called. For a 100MB upload arriving in 25,000 `recv()` calls, that's O(N²). `compare()` on the last 5 bytes is O(1) — the terminator is always at the end of a complete chunked body, never in the middle.

---

**Q: What is Transfer-Encoding: chunked? Give a real-world example.**
> Used when the total body size isn't known before sending starts. Example: a server streaming live video frames — it doesn't know in advance how many frames the client will watch. Each frame is sent as a chunk with its size in hex. When streaming ends, a `0\r\n\r\n` chunk signals the end.

---

**Q: What is HTTP request smuggling? How does your code prevent it?**
> Request smuggling happens when a proxy and origin server disagree on where one request ends and the next begins. Classic attack: send `Content-Length: 5` AND `Transfer-Encoding: chunked`. One server reads 5 bytes, the other reads until the chunked terminator. The gap between them is interpreted as the start of a second request — injecting content into someone else's session.
>
> Our prevention:
> 1. Transfer-Encoding overrides Content-Length (RFC 7230 §3.3.3) — both can't be active
> 2. Duplicate Content-Length → 400 immediately
> 3. Duplicate Host → 400 immediately
> 4. Space before colon → 400 immediately

---

**Q: What is the Host header for and why is it mandatory in HTTP/1.1?**
> RFC 7230 §5.4: "A client MUST send a Host header field in all HTTP/1.1 request messages." The Host header enables virtual hosting — multiple websites sharing the same IP:port. Without it, the server cannot select which `ServerConfig` handles the request. HTTP/1.0 had no Host header — that's one of the key HTTP/1.1 improvements.

---

**Q: Why does your parser store ALL header keys in lowercase?**
> RFC 7230 §3.2: header field names are case-insensitive. Normalizing to lowercase at parse time means every consumer (Youssef's router, CGI executor, Ayman's keep-alive check) uses the same key format without worrying about case. The team contract: Mehdi stores `"content-type"`, Youssef reads `req.headers["content-type"]`, CGI envp reverses to `HTTP_CONTENT_TYPE`.

---

**Q: What is the `tchar` set and why do we validate header keys against it?**
> RFC 7230 §3.2.6 defines `tchar` — the set of characters allowed in a header field name: letters, digits, and `! # $ % & ' * + - . ^ _ ` | ~`. Any character outside this set (space, `@`, `(`, `:`) makes the header name invalid. We reject it with 400. This prevents injection attacks where fake headers with unusual names bypass parsing.

---

**Q: For chunked requests, what does the subject say about CGI?**
> 42 Subject §IV.3: *"For chunked requests, your server needs to un-chunk them, the CGI will expect EOF as the end of the body."*
> This means: we decode the chunked body into `req.body` (unchunkBody does this). The CGI executor then writes `req.body` to a temp file, which becomes the CGI's stdin. When the CGI reads stdin it gets EOF when the temp file ends — exactly what it expects.
