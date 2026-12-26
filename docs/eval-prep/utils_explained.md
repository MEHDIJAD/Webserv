# utils.hpp / const.hpp / WebservContracts.hpp — Full Explanation

Two sections: what Mehdi used to build his modules, and what teammates depend on.
For each item: what it does, what C++ concept underlies it, and what to understand for eval.

## Table of Contents

- [Section 1 — What Mehdi Used](#section-1--what-mehdi-used)
  - [itoa98](#itoa98)
  - [stoi98](#stoi98)
  - [stoul98](#stoul98)
  - [hex2size](#hex2size)
  - [trim](#trim)
  - [toLower](#tolower)
  - [isalldigits](#isalldigits)
  - [isValidMethod](#isvalidmethod)
  - [STATUS_ constants](#status_-constants)
  - [CRLF / CRLF2 / CR / LF](#crlf--crlf2--cr--lf)
  - [BUFFER_SIZE](#buffer_size)
- [Section 2 — What Teammates Used](#section-2--what-teammates-used)
  - [ClientState enum](#clientstate-enum)
  - [HttpRequest struct](#httprequest-struct)
  - [HttpResponse struct](#httpresponse-struct)
  - [ClientData struct](#clientdata-struct)
  - [RouterDirective + DirectiveType](#routerdirective--directivetype)
  - [LocationBlock + LocationSorter](#locationblock--locationsorter)
  - [ServerConfig struct](#serverconfig-struct)
  - [Color macros](#color-macros)
  - [CGI_TIMEOUT_SEC / MAX_EPOLL_EVENTS / BACKLOG](#cgi_timeout_sec--max_epoll_events--backlog)
  - [PAGE_* constants](#page_-constants)
  - [PHP_CGI_PATH / PYTHON3_PATH](#php_cgi_path--python3_path)

---

## Section 1 — What Mehdi Used

---

### itoa98

```cpp
template <typename T>
string itoa98(T value)
{
    std::ostringstream oss;
    oss << value;
    return oss.str();
}
```

**What it does:** Converts any numeric type (int, size_t, long) to a `std::string`.

**Why it exists:** `std::to_string()` was introduced in C++11. This project uses `-std=c++98` — `to_string` does not exist. `itoa98` is the C++98 replacement.

**C++ concept — templates:**
```cpp
template <typename T>
```
`T` is a placeholder for any type. When you write `itoa98(404)`, the compiler instantiates it as `itoa98<int>(404)`. When you write `itoa98(1048576ul)`, it becomes `itoa98<unsigned long>(1048576ul)`. One function, many types.

**C++ concept — ostringstream:**
`std::ostringstream` is an "output string stream" — like `cout` but writes to a `string` instead of the terminal. `oss << value` converts `value` to its string representation. `oss.str()` returns that string.

**Where Mehdi used it:**
- `fatalError("invalid port " + itoa98(configs[i].port))` — error messages with numeric values
- `fatalError("duplicate error_page code: " + itoa98(error_code))`

---

### stoi98

```cpp
inline int stoi98(const string &s)
{
    return atoi(s.c_str());
}
```

**What it does:** Converts a `string` to `int`.

**Why it exists:** `std::stoi()` is C++11. We use `atoi()` from `<cstdlib>` which is C89 and available in C++98.

**C++ concept — `inline`:** The `inline` keyword suggests the compiler should copy the function body at the call site instead of calling a separate function. Eliminates call overhead for tiny functions like this. In modern compilers it's usually done automatically — the `inline` here is mainly a hint.

**C++ concept — `c_str()`:** `string::c_str()` returns a `const char*` (C-style null-terminated string). `atoi()` needs a `const char*` — `.c_str()` bridges C++ `string` to C functions.

**Risk:** `atoi("abc")` returns `0` silently. That's why we always call `isalldigits()` BEFORE `stoi98()` to validate the string first.

**Where Mehdi used it:**
- `server.port = stoi98(port)` — port from config
- `stoi98(code_str)` — error_page code
- `loc.redirect_code = stoi98(code)` — return code

---

### stoul98

```cpp
inline size_t stoul98(const string &s)
{
    return static_cast<size_t>(strtoul(s.c_str(), NULL, 10));
}
```

**What it does:** Converts a string to `size_t` (unsigned, base 10).

**Why `size_t` not `int`:** Body sizes and Content-Length values can be very large — a 2GB file has `Content-Length: 2147483648`. `int` overflows at ~2.1 billion. `size_t` is unsigned and at least 64-bit on modern systems.

**`strtoul` — base 10:** The third argument `10` means decimal. `strtoul(s, NULL, 16)` would be hex — that's what `hex2size` uses.

**C++ concept — `static_cast<>`:** Safe explicit type conversion. `strtoul` returns `unsigned long`. `size_t` might be a different type (it's implementation-defined). `static_cast` makes the conversion explicit and safe.

**Where Mehdi used it:**
- `stoul98(num) * multiplier` in `parseBodySize()` — body size from config
- `size_t target_size = stoul98(req.headers["content-length"])` in `parseBody()` — Content-Length value

---

### hex2size

```cpp
inline size_t hex2size(const string &s)
{
    return static_cast<size_t>(strtoul(s.c_str(), NULL, 16));
}
```

**What it does:** Converts a hexadecimal string to `size_t`.

**Why base 16:** Chunk sizes in chunked transfer encoding are hex. `"5"` = 5 bytes, `"A"` = 10 bytes, `"1F"` = 31 bytes.

**Same as stoul98 but base 16:** `strtoul(s, NULL, 16)` parses hex. `"a"`, `"A"`, `"0a"`, `"FF"` all work — hex is case-insensitive in `strtoul`.

**Where Mehdi used it:**
- `size_t chunk_size = hex2size(hex_str)` in `unchunkBody()` — convert the hex chunk size to bytes

---

### trim

```cpp
inline string trim(const string &s)
{
    const string ws    = " \t\r\n";
    size_t       start = s.find_first_not_of(ws);
    if (start == string::npos)
        return "";
    size_t end = s.find_last_not_of(ws);
    return s.substr(start, end - start + 1);
}
```

**What it does:** Removes leading and trailing whitespace (spaces, tabs, carriage returns, newlines) from a string.

**`find_first_not_of`:** Scans left to right, returns index of first character NOT in the given set. If the entire string is whitespace → returns `string::npos`.

**`find_last_not_of`:** Scans right to left, returns index of last character NOT in the given set.

**`substr(start, length)`:** `end - start + 1` is the length. The `+1` is because `end` is an index (zero-based), not a length — we need to include that character.

**Where Mehdi used it:**
- `req.headers[key] = trim(line.substr(colon + 1))` in `parseHeaders()` — strips the optional whitespace (`OWS`) that RFC 7230 allows after the colon in headers: `Content-Type: text/html` → value is `"text/html"` not `" text/html"`.

---

### toLower

```cpp
inline string toLower(const string &s)
{
    string out = s;
    for (size_t i = 0; i < out.size(); i++)
        if (out[i] >= 'A' && out[i] <= 'Z')
            out[i] += 32;
    return out;
}
```

**What it does:** Returns a new string with all uppercase letters converted to lowercase.

**`+= 32`:** In ASCII, `'A'` = 65, `'a'` = 97. The difference is 32. Adding 32 to any uppercase letter gives its lowercase version. This only touches letters `A-Z` — numbers, symbols, already-lowercase letters are unchanged.

**Why not `tolower()` from `<cctype>`:** `tolower()` takes a `char` and has undefined behavior on negative values (which can happen for non-ASCII characters). The manual range check `>= 'A' && <= 'Z'` is safe for any input.

**Where Mehdi used it:**
- Via `toLowerStr()` wrapper in `HttpParser.hpp`: `string key = toLowerStr(line.substr(0, colon))` in `parseHeaders()`

---

### isalldigits

```cpp
inline bool isalldigits(const string& token) {
    if (token.empty()) return false;
    for (size_t i = 0; i < token.size(); ++i) {
        if (!isdigit(token[i])) {return false;}
    }
    return true;
}
```

**What it does:** Returns `true` only if the string is non-empty and contains ONLY digit characters (0–9).

**Why it exists:** `atoi("abc")` returns 0 silently. `strtoul("abc", ...)` returns 0 silently. We must validate before converting.

**`isdigit(c)`:** Standard C function from `<cctype>`. Returns non-zero if `c` is a digit character. Safe for ASCII input.

**Where Mehdi used it:**
- `isalldigits(port)` — port in config must be numeric
- `isalldigits(code_str)` — error_page code must be numeric
- `isalldigits(req.headers["content-length"])` — Content-Length header must be digits only
- `isalldigits(code)` — redirect code must be numeric

---

### isValidMethod

```cpp
inline bool isValidMethod(const string& m) {
    return m == "GET" || m == "POST" || m == "DELETE";
}
```

**What it does:** Returns `true` only for the three HTTP methods the 42 subject requires.

**Where Mehdi used it:**
- `parseLocation()` — `methods` directive validation: rejects PATCH, PUT, OPTIONS, etc. at config parse time
- `parseRequestLine()` — method validation: unsupported methods get 501 Not Implemented

---

### STATUS_ constants

```cpp
#define STATUS_200 "200 OK"
#define STATUS_201 "201 Created"
#define STATUS_204 "204 No Content"
#define STATUS_301 "301 Moved Permanently"
#define STATUS_302 "302 Found"
#define STATUS_400 "400 Bad Request"
#define STATUS_401 "401 Unauthorized"
#define STATUS_403 "403 Forbidden"
#define STATUS_404 "404 Not Found"
#define STATUS_405 "405 Method Not Allowed"
#define STATUS_408 "408 Request Timeout"
#define STATUS_411 "411 Length Required"
#define STATUS_413 "413 Content Too Large"
#define STATUS_500 "500 Internal Server Error"
#define STATUS_501 "501 Not Implemented"
#define STATUS_502 "502 Bad Gateway"
#define STATUS_504 "504 Gateway Timeout"
#define STATUS_505 "505 HTTP Version Not Supported"
```

**What it does:** Each `#define` is a preprocessor text substitution. Before compilation, the compiler replaces every `STATUS_400` with the literal string `"400 Bad Request"`.

**C++ concept — `#define` vs `const string`:**
- `#define STATUS_400 "400 Bad Request"` — compile-time text substitution, no memory allocated, can be concatenated with `": " + message` using `STATUS_400 ": Tabs not allowed"` (adjacent string literals are concatenated by the compiler)
- `const string STATUS_400 = "400 Bad Request"` — an actual object in memory

**Why we use `#define` here:** Because `setError(req, 400, STATUS_400 ": Tabs not allowed")` works. Two adjacent string literals `"400 Bad Request" ": Tabs not allowed"` are combined at compile time to `"400 Bad Request: Tabs not allowed"`. You can't do this with `const string`.

**Where Mehdi used it:**
- Every `setError()` call in `HttpParser.cpp`

---

### CRLF / CRLF2 / CR / LF

```cpp
#define CR    "\r"
#define LF    "\n"
#define CRLF  "\r\n"
#define CRLF2 "\r\n\r\n"
```

**What it does:** Named constants for the HTTP line terminators.

**RFC 7230 §3:** HTTP uses CRLF (`\r\n`) as the line terminator for the start-line and all header fields. The headers are terminated by a blank line, which is `\r\n\r\n` (CRLF followed by CRLF).

**Why separate constants instead of hardcoding:** `"\r\n\r\n"` is easy to mistype as `"\r\n\r"` or `"\r\n"`. Named constants make the intent clear and the bug impossible.

---

### BUFFER_SIZE

```cpp
#define BUFFER_SIZE       4096
#define BUFFER_SIZE_LARGE 65536
```

**What it does:** The size of the stack buffer used for `recv()` and `read()`.

**Where used:**
- Ayman: `char buf[BUFFER_SIZE]; ssize_t n = recv(fd, buf, BUFFER_SIZE, 0);`
- CGI: `char buf[BUFFER_SIZE]; ssize_t n = read(pipe_fd, buf, sizeof(buf) - 1);`

**Why 4096:** TCP typically delivers data in chunks aligned to the OS page size (4096 bytes). Reading 4096 bytes at a time is efficient. `BUFFER_SIZE_LARGE = 65536` matches the max TCP window size for large CGI outputs.

---

## Section 2 — What Teammates Used

---

### ClientState enum

```cpp
enum ClientState {
    READING_HEADERS,
    READING_BODY,
    EXECUTING_CGI,
    WRITING_RESPONSE,
    DONE
};
```

**What it does:** Represents the current phase of each client connection. Ayman's epoll loop reads this state to decide what to do with each fd.

**C++ concept — enum:** An enumeration assigns integer values to named constants. `READING_HEADERS = 0`, `READING_BODY = 1`, etc. They make code readable: `client.state == EXECUTING_CGI` instead of `client.state == 2`.

**State machine flow:**
```
READING_HEADERS → (headers complete) → READING_BODY
READING_BODY    → (is_complete=true) → EXECUTING_CGI or WRITING_RESPONSE
EXECUTING_CGI   → (pipe EOF)        → WRITING_RESPONSE
WRITING_RESPONSE → (all bytes sent) → DONE
DONE            → keep-alive?       → READING_HEADERS : close(fd)
```

**Who owns transitions:** Ayman transitions states. Mehdi's parser sets `is_complete = true` which triggers Ayman to move forward.

---

### HttpRequest struct

```cpp
struct HttpRequest {
    string              method;
    string              uri;
    string              query_string;
    string              version;
    map<string, string> headers;
    string              body;
    bool                is_complete;
    int                 error_code;
    int                 server_idx;
};
```

**What it does:** The container for everything Mehdi's parser extracts from a raw HTTP request. Built by Mehdi, read by Youssef (routing) and Ayman (state transitions on `is_complete`).

**C++ concept — struct vs class:** In C++ a `struct` is identical to a `class` except all members are `public` by default. We use `struct` here because the Iron Contract requires all fields to be publicly accessible by all three modules.

**Critical fields for eval:**
- `is_complete = true` → Ayman routes the request
- `error_code != 0` → Ayman calls `buildError()` instead of routing
- `headers` → ALL keys lowercase — team contract
- `server_idx` → which `ServerConfig` to use for this request

---

### HttpResponse struct

```cpp
struct HttpResponse {
    int                 status_code;
    string              status_text;
    map<string, string> headers;
    string              body;
    string              raw;
};
```

**What it does:** Container for Youssef's built response. `raw` is the fully assembled HTTP wire string that Ayman sends via `send()`.

**Who fills it:** Youssef's `ResponseBuilder::assemble()` fills all fields. Ayman only reads `raw` and `client.send_buffer` (which is set from `raw`).

---

### ClientData struct

```cpp
struct ClientData {
    int          fd;
    ClientState  state;
    string       recv_buffer;
    string       send_buffer;
    size_t       bytes_sent;
    HttpRequest  request;
    HttpResponse response;
    int          cgi_pid;
    int          cgi_stdout_fd;
    time_t       cgi_start;
    string       cgi_in_path;
    int          server_idx;
    bool         keep_alive;
};
```

**What it does:** Everything Ayman needs to manage one client connection. Created on `accept()`, destroyed on `close()`. Stored in `_clients` map (fd → ClientData).

**Key for eval:**
- `recv_buffer` — raw TCP bytes accumulate here, Mehdi's parser reads from here
- `send_buffer` — fully assembled HTTP response, Ayman drains this via `send()`
- `bytes_sent` — partial send tracking. `send()` may not send everything in one call
- `cgi_pid` — the child process ID. Ayman uses `waitpid()` + `kill()` on timeout
- `cgi_stdout_fd` — the pipe FD that Ayman registers with epoll to receive CGI output

**C++ concept — aggregation:** `ClientData` contains `HttpRequest` and `HttpResponse` by value — they are embedded directly, not pointed to. No heap allocation needed.

---

### RouterDirective + DirectiveType

```cpp
enum DirectiveType {
    SERVE_STATIC,
    SERVE_AUTOINDEX,
    UPLOAD_FILE,
    DELETE_FILE,
    RUN_CGI,
    REDIRECT,
    DIRECTIVE_ERROR
};

struct RouterDirective {
    DirectiveType type;
    string        resolved_path;
    string        location_url;
    string        cgi_binary;
    string        allow_str;
    int           error_code;
};
```

**What it does:** Youssef's `Router::route()` returns one of these. It tells the Executor what to do and where to find the file.

**`type`:** The action. Based on this, `dispatch()` in Server.cpp calls the right Executor function.

**`resolved_path`:** The full filesystem path. Example: `GET /upload/photo.jpg` with `root ./www/upload` → `resolved_path = "./www/upload/photo.jpg"`. Mehdi's `serveStatic()` and `deleteFile()` use this.

**`error_code`:** Used when `type == DIRECTIVE_ERROR`. Could be 404 (file not found), 405 (method not allowed), 403 (forbidden).

---

### LocationBlock + LocationSorter

```cpp
struct LocationBlock {
    string         prefix;
    vector<string> methods;
    string         root;
    bool           autoindex;
    string         index;
    string         upload_store;
    string         cgi_ext;
    string         cgi_binary;
    string         redirect_url;
    int            redirect_code;
};

struct LocationSorter {
    bool operator()(const LocationBlock &a, const LocationBlock &b) const {
        return a.prefix.size() > b.prefix.size();
    }
};
```

**What it does:** `LocationBlock` stores one `location {}` block from the config. `LocationSorter` sorts them longest-prefix first.

**C++ concept — operator overloading:** `LocationSorter` overloads `operator()` to make it a "functor" (function object). `std::sort` takes a comparator — it can be a function pointer or a functor. `LocationSorter()` creates a temporary instance, and `std::sort` calls `instance(a, b)` to compare two locations.

**Why sort:** Youssef's `matchLocation()` does a linear scan — first match wins. `location /upload/` (8 chars) must come before `location /` (1 char), otherwise `/upload/photo.jpg` would match `/` first, which is wrong.

---

### ServerConfig struct

```cpp
struct ServerConfig {
    string                host;
    int                   port;
    string                server_name;
    map<int, string>      error_pages;
    size_t                max_body_size;
    vector<LocationBlock> locations;
};
```

**What it does:** One `server {}` block from the config. Ayman uses `port` to bind. Youssef uses `locations` for routing. Mehdi uses `max_body_size` for body size enforcement.

**`error_pages`:** `map<int, string>` — maps error code (int) to HTML file path (string). `error_pages[404] = "./www/errors/404.html"`. Youssef's `ResponseBuilder::buildError()` looks up this map.

---

### Color macros

```cpp
#define RESET_COLOR "\033[0m"
#define RED         "\033[31m"
#define GREEN       "\033[32m"
#define BOLD_RED    "\033[1;31m"
#define BOLD_GREEN  "\033[1;32m"
#define BOLD_YELLOW "\033[1;33m"
// ...
```

**What it does:** ANSI escape codes for terminal color output.

**How it works:** `\033[` starts an escape sequence. The number selects the color (`31` = red, `32` = green, `33` = yellow). `m` ends the sequence. `\033[0m` resets to default.

**Usage:**
```cpp
cerr << BOLD_RED << "[ERROR] " << message << RESET_COLOR << endl;
```
Output: bright red `[ERROR] message`, then color reset so the terminal goes back to normal.

**Why `RESET_COLOR` at the end:** Without it, the color stays on for everything printed after — the user's next terminal input would be red too.

---

### CGI_TIMEOUT_SEC / MAX_EPOLL_EVENTS / BACKLOG

```cpp
#define CGI_TIMEOUT_SEC  5
#define MAX_EPOLL_EVENTS 1024
#define BACKLOG          128
```

**CGI_TIMEOUT_SEC = 5:** If a CGI script doesn't finish in 5 seconds, Ayman kills it and sends 504 Gateway Timeout. A PHP script that hangs (infinite loop, database timeout) would otherwise block that client slot forever.

**MAX_EPOLL_EVENTS = 1024:** The max number of events `epoll_wait()` returns in one call. `struct epoll_event events[MAX_EPOLL_EVENTS]` — this is a stack array. 1024 events × 12 bytes each = ~12KB, fine on the stack.

**BACKLOG = 128:** The second argument to `listen(fd, backlog)`. This is the maximum number of pending connections the OS will queue before rejecting new ones. 128 is the typical value — `SOMAXCONN` on Linux is also 128 by default.

---

### PAGE_* constants

```cpp
#define PAGE_400 "./www/errors/400.html"
#define PAGE_404 "./www/errors/404.html"
// ...
#define PAGE_DELETE_OK   "./www/errors/delete_successful.html"
#define PAGE_UPLOAD_OK   "./www/errors/upload_successful.html"
```

**What it does:** Default error page paths used by `ResponseBuilder::buildError()` when no custom `error_page` is configured for that code.

**42 Subject:** §IV.1 — *"Your server must have default error pages if none are provided."*

---

### PHP_CGI_PATH / PYTHON3_PATH

```cpp
#define PHP_CGI_PATH "/usr/bin/php-cgi"
#define PYTHON3_PATH "/usr/bin/python3"
#define CGI_TEMP_DIR "/tmp/"
```

**What it does:** Absolute paths to CGI interpreters on the eval machine (Ubuntu 22.04).

**Why absolute paths:** `execve()` requires the full path to the binary — it does not search `$PATH`. `/usr/bin/php-cgi` is always correct on Ubuntu. `/opt/homebrew/bin/php-cgi` (Homebrew on macOS) would fail on the eval machine.

**CGI_TEMP_DIR:** Where Youssef writes the POST body to disk as stdin for the CGI child process.
