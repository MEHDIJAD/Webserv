# STL Cheatsheet — Every Standard Function Used in Webserv

Explained like cpp modules 05–09. For each function: signature, what it returns, key behaviors,
and a real example from the webserv code.

## Table of Contents

- [std::string](#stdstring)
  - [find()](#find)
  - [find_first_not_of()](#find_first_not_of)
  - [find_last_not_of()](#find_last_not_of)
  - [substr()](#substr)
  - [compare()](#compare)
  - [append()](#append)
  - [clear()](#clear)
  - [size() / length()](#size--length)
  - [empty()](#empty)
  - [c_str()](#c_str)
  - [operator[]](#operator)
  - [operator+= / operator+](#operator--operator-1)
- [std::vector](#stdvector)
  - [push_back()](#push_back)
  - [begin() / end()](#begin--end)
  - [size()](#size)
  - [operator[]](#operator-1)
- [std::map](#stdmap)
  - [operator[]](#operator-2)
  - [find()](#find-1)
  - [count()](#count)
  - [erase()](#erase)
  - [begin() / end()](#begin--end-1)
  - [size()](#size-1)
- [std::sort()](#stdsort)
- [std::ostringstream](#stdostringstream)
- [std::istringstream](#stdistringstream)
- [std::ifstream / std::ofstream](#stdifstream--stdofstream)
- [std::getline()](#stdgetline)
- [Iterators](#iterators)
- [Useful C functions used in C++98](#useful-c-functions-used-in-c98)

---

## std::string

`string` in this project is `std::string` (because `const.hpp` `#define string std::string`).

A `string` is a dynamic array of characters that manages its own memory — unlike a C char array.

---

### find()

```cpp
size_t string::find(const string &str, size_t pos = 0) const;
size_t string::find(char c, size_t pos = 0) const;
size_t string::find(const char *s, size_t pos = 0) const;
```

**Returns:** Index of first occurrence of `str`/`c`/`s` starting from `pos`. Returns `string::npos` if not found.

**`string::npos`:** A special value (usually `size_t(-1)`, which is the maximum `size_t` value). Always compare with `== string::npos` to check "not found."

**Key behavior:** Searches left to right. The second argument lets you start from a specific position.

**Examples from webserv:**

```cpp
// HttpParser — find header terminator
size_t header_end = raw_buffer.find("\r\n\r\n");
if (header_end == string::npos)
    return;  // headers not complete yet

// HttpParser — find colon in header line
size_t colon = line.find(":");
if (colon == string::npos)
    setError(req, 400, "Missing colon");

// ConfigParser — find : in "127.0.0.1:8080"
size_t col = val.find(':');
if (col != string::npos)
    server.host = val.substr(0, col);

// HttpParser — find ? in URI for query string
size_t q = full_uri.find('?');
```

---

### find_first_not_of()

```cpp
size_t string::find_first_not_of(const string &chars, size_t pos = 0) const;
size_t string::find_first_not_of(const char *chars, size_t pos = 0) const;
```

**Returns:** Index of first character NOT in `chars`. `string::npos` if all characters are in `chars`.

**Think of it as:** "Find the first character that doesn't belong to this set."

**Examples from webserv:**

```cpp
// HttpParser — detect all-whitespace request line
if (line.find_first_not_of(' ') == string::npos)
    setError(req, 400, "Empty/Spaces");

// HttpParser — validate hex string (chunk size)
if (hex_str.find_first_not_of("0123456789abcdefABCDEF") != string::npos)
    setError(req, 400, "Malformed hex size");

// utils.hpp — trim: find start of non-whitespace
size_t start = s.find_first_not_of(" \t\r\n");
```

---

### find_last_not_of()

```cpp
size_t string::find_last_not_of(const string &chars, size_t pos = npos) const;
```

**Returns:** Index of LAST character NOT in `chars`. Scans right to left. `string::npos` if all chars are in the set.

**Example from webserv:**

```cpp
// utils.hpp — trim: find end of non-whitespace
size_t end = s.find_last_not_of(" \t\r\n");
return s.substr(start, end - start + 1);
```

---

### substr()

```cpp
string string::substr(size_t pos = 0, size_t len = npos) const;
```

**Returns:** A new string that is a copy of a portion of the original.
- `pos` — starting index
- `len` — number of characters to copy. If omitted (or `npos`), copies to end of string.

**Examples from webserv:**

```cpp
// HttpParser — extract header key before colon
string key = line.substr(0, colon);

// HttpParser — extract URI without query string
req.uri = full_uri.substr(0, q);

// HttpParser — extract query string after ?
req.query_string = full_uri.substr(q + 1);

// HttpParser — extract body starting at body_start
string chunked_body = buf.substr(body_start);

// ConfigParser — extract host from "127.0.0.1:8080"
string host = val.substr(0, colon);
string port_str = val.substr(colon + 1);

// ConfigParser — strip comment from line
line = line.substr(0, comment);
```

**Important:** `substr` creates a COPY — it doesn't modify the original string.

---

### compare()

```cpp
int string::compare(size_t pos, size_t len, const char *s) const;
```

**Returns:** `0` if equal, negative if less, positive if greater.

**Why use `compare()` instead of `==`:** When you only want to compare a PORTION of the string, not the whole thing. `compare(pos, len, s)` compares `len` characters starting at `pos`.

**Example from webserv:**

```cpp
// HttpParser — check last 5 bytes for "0\r\n\r\n"
if (buf.compare(buf.size() - 5, 5, "0\r\n\r\n") == 0)
    unchunkBody(chunked_body, req, max_body_size);
```

Without `compare()`, you'd need `buf.substr(buf.size()-5) == "0\r\n\r\n"` which creates a temporary string — `compare()` is O(1) with no allocation.

---

### append()

```cpp
string& string::append(const char *s, size_t n);
string& string::append(const string &str);
```

**Returns:** Reference to `*this` (allows chaining).
**What it does:** Adds characters to the end of the string, growing it as needed.

**Examples from webserv:**

```cpp
// Server.cpp — accumulate recv() data into buffer
client.recv_buffer.append(buf, n);  // buf is char[], n is bytes received

// HttpParser — accumulate decoded chunk data
req.body.append(chunked.substr(data_start, chunk_size));

// Server.cpp — accumulate CGI pipe output
client.recv_buffer.append(buf, n);
```

**vs `+=`:** `s.append(buf, n)` appends exactly `n` bytes from a `char*`, including any null bytes. `s += buf` stops at the first null byte (C-string behavior). For binary data from `recv()`, always use `append(buf, n)`.

---

### clear()

```cpp
void string::clear();
```

**What it does:** Empties the string. After this, `s.size() == 0` and `s.empty() == true`.

**Examples from webserv:**

```cpp
// HttpParser — reset body before re-decoding chunks
req.body.clear();

// Server.cpp — reset buffers on keep-alive
client.recv_buffer.clear();
client.send_buffer.clear();
```

---

### size() / length()

```cpp
size_t string::size() const;
size_t string::length() const;
```

**Returns:** Number of characters in the string. `size()` and `length()` are identical — use either.

**Examples from webserv:**

```cpp
// HttpParser — check URI length for 414
if (full_uri.length() > 8192)
    setError(req, 414, "414 URI Too Long");

// HttpParser — check buffer has enough bytes for last-chunk
if (buf.size() >= body_start + 5)
```

---

### empty()

```cpp
bool string::empty() const;
```

**Returns:** `true` if the string has zero characters.
**Same as:** `size() == 0`, but clearer to read.

**Examples from webserv:**

```cpp
// HttpParser — detect empty request line
if (line.empty())
    setError(req, 400, "Empty line");

// ConfigParser — check if redirect URL was provided
if (loc.redirect_url.empty())
    fatalError("return: URL cannot be empty");

// utils.hpp — trim returns "" for all-whitespace input
if (start == string::npos) return "";
```

---

### c_str()

```cpp
const char* string::c_str() const;
```

**Returns:** A pointer to a null-terminated C-style string containing the same characters.

**Why needed:** C functions like `atoi()`, `strtoul()`, `fopen()`, `execve()`, `access()`, `stat()` take `const char*` — they don't know about `std::string`. `c_str()` bridges the gap.

**Examples from webserv:**

```cpp
// utils.hpp
atoi(s.c_str())        // stoi98
strtoul(s.c_str(), ...) // stoul98, hex2size
ifstream file(path.c_str())  // ConfigParser tokenize()

// Executor
access(d.resolved_path.c_str(), F_OK)
stat(d.resolved_path.c_str(), &st)
unlink(path.c_str())
```

**Warning:** The returned pointer is valid only as long as the `string` object is not modified or destroyed. Never store `c_str()` and then modify the string.

---

### operator[]

```cpp
char& string::operator[](size_t pos);
const char& string::operator[](size_t pos) const;
```

**Returns:** Reference to the character at position `pos`. No bounds check — out of bounds is undefined behavior.

**Examples from webserv:**

```cpp
// HttpParser — check first character of URI
if (full_uri[0] != '/')
    setError(req, 400, "URI must start with '/'");

// HttpParser — check last character of line
if (line[line.length() - 1] == ' ')
    setError(req, 400, "Trailing space");

// ConfigParser — check unit suffix (last char of "10m")
char unit = value[value.size() - 1];
```

---

### operator+= / operator+

```cpp
string& operator+=(const string &str);
string& operator+=(const char *s);
string  operator+(const string &lhs, const string &rhs);
```

**Examples from webserv:**

```cpp
// ConfigParser — build error messages
fatalError("listen: port must be a number, got: '" + port + "'");
fatalError("invalid port " + itoa98(port) + " in server");

// ConfigParser — tokenize: build content string
content += ' ';
content += c;
```

---

## std::vector

`vector` in this project is `std::vector` (from `const.hpp #define`).

A `vector` is a dynamic array — it grows automatically when you add elements. Elements are stored contiguously in memory (like a C array, but it manages its own size).

---

### push_back()

```cpp
void vector<T>::push_back(const T &value);
```

**What it does:** Adds `value` to the end of the vector. If the vector is full, it allocates a larger buffer (usually doubles capacity) and moves all elements.

**Examples from webserv:**

```cpp
// ConfigParser — collect tokens
tokens.push_back(word);

// ConfigParser — add location to server
server.locations.push_back(loc);

// ConfigParser — add parsed method to location
loc.methods.push_back(method);

// ConfigParser — collect configs
configs.push_back(server);
```

---

### begin() / end()

```cpp
iterator vector<T>::begin();
iterator vector<T>::end();
```

**`begin()`:** Points to the first element.
**`end()`:** Points ONE PAST the last element — NOT the last element itself. `end()` is a sentinel — you never dereference it.

**Used with `std::sort()`:**

```cpp
// ConfigParser — sort locations longest-prefix first
std::sort(configs[i].locations.begin(), configs[i].locations.end(), LocationSorter());
```

**Used in range loops (C++11 style — we avoid this in C++98):**
In C++98 we use index loops instead:
```cpp
for (size_t i = 0; i < server.locations.size(); ++i)
    if (server.locations[i].root.empty()) ...
```

---

### size()

```cpp
size_t vector<T>::size() const;
```

**Returns:** Number of elements currently in the vector.

**Examples from webserv:**

```cpp
// ConfigParser
if (args.size() >= 2) { ... }
for (size_t i = 0; i < configs.size(); ++i) { ... }
for (size_t i = 0; i < server.locations.size(); ++i) { ... }
```

---

### operator[]

```cpp
T& vector<T>::operator[](size_t i);
```

**Returns:** Reference to element at index `i`. No bounds check.

```cpp
// ConfigParser
_configs[i].locations
tokens[pos]
```

---

## std::map

`map` in this project is `std::map` (from `const.hpp #define`).

A `map` is a sorted associative container. Keys are sorted (alphabetically for strings, numerically for ints). Each key maps to exactly one value. Internally it's a Red-Black Tree — all operations are O(log n).

---

### operator[]

```cpp
V& map<K, V>::operator[](const K &key);
```

**Returns:** Reference to the value for `key`. If `key` doesn't exist, it is **inserted with a default value** (empty string for `string`, 0 for `int`).

**Warning:** `map["key"]` always inserts if missing. Use `count()` or `find()` to check before using `[]` if you don't want insertion.

**Examples from webserv:**

```cpp
// HttpParser — store header key-value
req.headers[key] = trim(line.substr(colon + 1));

// HttpParser — read header value
req.headers["transfer-encoding"] == "chunked"
req.headers["content-length"]

// ConfigParser — store error page
server.error_pages[error_code] = path;
```

---

### find()

```cpp
iterator map<K, V>::find(const K &key);
const_iterator map<K, V>::find(const K &key) const;
```

**Returns:** Iterator to the element if found, `map.end()` if not found.

**How to use:**
```cpp
map<string, string>::iterator it = req.headers.find("content-length");
if (it != req.headers.end()) {
    string val = it->second;  // it->first is key, it->second is value
}
```

**vs `operator[]`:** `find()` does NOT insert missing keys. Use `find()` when you just want to check if a key exists without creating it.

**Examples from webserv:**

```cpp
// HttpParser
if (req.headers.find("transfer-encoding") != req.headers.end())
    ...

// Server.cpp
map<string, string>::const_iterator it = client.request.headers.find("connection");
if (it != client.request.headers.end() && it->second == "close")
    keep_alive = false;
```

---

### count()

```cpp
size_t map<K, V>::count(const K &key) const;
```

**Returns:** `1` if key exists, `0` if not. (A `map` has at most one element per key — so it's always 0 or 1.)

**Simpler than `find()` when you just need a yes/no answer.**

**Examples from webserv:**

```cpp
// HttpParser — check for duplicate Host
if (req.headers.count("host") > 0)
    setError(req, 400, "Duplicate Host header");

// HttpParser — check Host is present
if (req.headers.count("host") == 0)
    setError(req, 400, "Missing Host header");

// ConfigParser — check duplicate error_page code
if (server.error_pages.count(error_code))
    fatalError("duplicate error_page code");

// Server.cpp — check if fd is a CGI pipe
if (_cgi_fd_to_client.count(fd))
    handleCgiRead(fd);
```

---

### erase()

```cpp
size_t map<K, V>::erase(const K &key);
iterator map<K, V>::erase(iterator it);
```

**What it does:** Removes the element with the given key (or the element at the given iterator position).

**Examples from webserv:**

```cpp
// Server.cpp — remove CGI pipe mapping when done
_cgi_fd_to_client.erase(pipe_fd);

// Server.cpp — remove client when closed
_clients.erase(fd);
```

---

### begin() / end()

```cpp
iterator map<K, V>::begin();
iterator map<K, V>::end();
```

**Used to iterate over all entries:**

```cpp
// Server.cpp — check CGI timeouts for all clients
for (map<int, ClientData>::iterator it = _clients.begin();
     it != _clients.end(); ++it)
{
    ClientData &c = it->second;  // it->first = fd, it->second = ClientData
    if (c.cgi_pid == 0) continue;
    ...
}
```

**`it->first`** = key, **`it->second`** = value. This is because a `map` iterator points to a `pair<const K, V>`.

---

### size()

```cpp
size_t map<K, V>::size() const;
```

Number of key-value pairs in the map.

---

## std::sort()

```cpp
#include <algorithm>

void std::sort(RandomAccessIterator first, RandomAccessIterator last);
void std::sort(RandomAccessIterator first, RandomAccessIterator last, Compare comp);
```

**What it does:** Sorts elements in range `[first, last)` in place. Default: ascending order using `operator<`. With comparator: uses `comp(a, b)` — returns `true` if `a` should come before `b`.

**The range `[first, last)` is half-open:** Includes `first`, excludes `last`. That's why you pass `begin()` and `end()`.

**Example from webserv:**

```cpp
// ConfigParser — sort locations longest-prefix first
std::sort(configs[i].locations.begin(),
          configs[i].locations.end(),
          LocationSorter());
```

`LocationSorter::operator()(a, b)` returns `a.prefix.size() > b.prefix.size()`. So `std::sort` puts longer prefixes first — the element where the comparator returns `true` comes earlier.

**Time complexity:** O(N log N) average. N = number of locations per server — tiny in practice.

**C++ concept — functor as comparator:** `LocationSorter()` creates a temporary object. `std::sort` calls `comparator(a, b)` for every comparison. The overloaded `operator()` makes the object callable like a function.

---

## std::ostringstream

```cpp
#include <sstream>

std::ostringstream oss;
oss << value;           // write any type to the stream
std::string s = oss.str();  // get the result as a string
```

**What it does:** An "output string stream" — like `cout` but writes to an internal `string` buffer instead of the terminal.

**Why useful in C++98:** `std::to_string()` doesn't exist in C++98. The `<<` operator converts any type with a stream output operator to string.

**Example from webserv:**

```cpp
// utils.hpp — itoa98
template <typename T>
string itoa98(T value) {
    std::ostringstream oss;
    oss << value;
    return oss.str();
}

// Executor.cpp — generate autoindex HTML
std::ostringstream html;
html << "<html><body><h1>Index of " << uri << "</h1><table>";
html << "<tr><td>" << name << "</td><td>" << size << "</td></tr>";
html << "</table></body></html>";
return html.str();
```

**`oss.str()`:** Returns the accumulated string. `oss.str("")` clears it.

---

## std::istringstream

```cpp
#include <sstream>

std::istringstream ss(content);
string word;
while (ss >> word)       // reads whitespace-separated tokens
    tokens.push_back(word);
```

**What it does:** An "input string stream" — reads from a string as if it were a file or `cin`.

**`ss >> word`:** Reads the next whitespace-delimited token. Skips all leading whitespace (spaces, tabs, newlines). Returns a falsy value when the string is exhausted (end of stream).

**Example from webserv:**

```cpp
// ConfigParser — tokenize: split content into words
std::istringstream ss(content);
string word;
while (ss >> word)
    tokens.push_back(word);

// HttpParser — parse request line tokens
std::stringstream ss(line);
string method, full_uri, version;
if (!(ss >> method >> full_uri >> version))
    setError(req, 400, "Malformed request line");
```

**vs `split()` (doesn't exist in C++98):** `istringstream` + `>>` is the C++98 way to split by whitespace. For splitting by a specific delimiter, you'd use `getline(ss, token, delimiter)`.

---

## std::ifstream / std::ofstream

```cpp
#include <fstream>

std::ifstream file(path.c_str());  // open for reading
if (!file.is_open())               // check success
    fatalError("cannot open: " + path);

std::string content, line;
while (std::getline(file, line))   // read line by line
    content += line;

file.close();                       // optional — destructor closes it
```

**`ifstream`:** Input file stream — reads from a file.
**`ofstream`:** Output file stream — writes to a file.

**Examples from webserv:**

```cpp
// ConfigParser — read config file
ifstream file(path.c_str());
while (getline(file, line)) { ... }

// Executor — serve static file
ifstream f(path.c_str(), ios::binary);
string body((std::istreambuf_iterator<char>(f)),
             std::istreambuf_iterator<char>());

// Executor — write upload file
ofstream out(filepath.c_str(), ios::binary);
out.write(req.body.c_str(), req.body.size());
```

**C++ concept — RAII:** The file is automatically closed when the `ifstream` object goes out of scope (its destructor calls `close()`). You don't need to manually close it.

**`ios::binary` flag:** Opens in binary mode — no newline translation. Needed for images, PDFs, any non-text file.

---

## std::getline()

```cpp
bool std::getline(istream &is, string &str);
bool std::getline(istream &is, string &str, char delim);
```

**What it does:** Reads characters from `is` into `str` until:
- Default: newline `\n` is found (newline consumed but not stored)
- With delimiter: until `delim` is found

**Returns:** Reference to the stream, which is truthy if read succeeded, falsy at end-of-file.

**Example from webserv:**

```cpp
// ConfigParser — read config file line by line
while (getline(file, line)) {
    // process line
}
```

---

## Iterators

An iterator is an object that points to an element in a container. It works like a pointer — you dereference it (`*it`), increment it (`++it`), and compare with other iterators (`it != container.end()`).

**Two patterns you see in webserv:**

**Pattern 1 — index loop (C++98 style):**
```cpp
for (size_t i = 0; i < configs.size(); ++i)
    processConfig(configs[i]);
```

**Pattern 2 — iterator loop (works for any container):**
```cpp
for (map<int, ClientData>::iterator it = _clients.begin();
     it != _clients.end(); ++it)
{
    int fd = it->first;         // key
    ClientData &c = it->second; // value
}
```

**Why `it->second` not `(*it).second`:** `it->second` is shorthand for `(*it).second`. The iterator points to a `pair<const K, V>`. `.first` is the key, `.second` is the value.

**`const_iterator`:** Read-only iterator. Use when you don't need to modify the element:
```cpp
map<string,string>::const_iterator it = req.headers.find("connection");
```

---

## Useful C functions used in C++98

These are C standard library functions available in C++ via `<cstdlib>`, `<cstring>`, etc.

---

### atoi / strtoul

```cpp
int atoi(const char *str);               // decimal string → int
unsigned long strtoul(const char *str, char **endptr, int base);
```

Used by `stoi98()` and `stoul98()` / `hex2size()`. Always validate the string with `isalldigits()` before calling `atoi` — it returns 0 silently on invalid input.

---

### isdigit / isspace / isalpha

```cpp
int isdigit(int c);   // true if '0'-'9'
int isspace(int c);   // true if ' ', '\t', '\n', '\r', '\f', '\v'
int isalpha(int c);   // true if 'a'-'z' or 'A'-'Z'
```

Used in header validation (`valid_key()`), whitespace detection, config parsing.

---

### memset / memcpy

```cpp
void *memset(void *ptr, int value, size_t n);   // fill n bytes with value
void *memcpy(void *dst, const void *src, size_t n); // copy n bytes
```

Ayman uses `memset` to zero-initialize `struct epoll_event` before passing to `epoll_ctl`:
```cpp
struct epoll_event ev;
std::memset(&ev, 0, sizeof(ev));
ev.events = EPOLLIN;
ev.data.fd = fd;
```

Without `memset(&ev, 0, sizeof(ev))`, the struct has garbage in padding bytes — `epoll_ctl` might behave unpredictably.

---

### time() / strftime()

```cpp
time_t time(time_t *t);
size_t strftime(char *buf, size_t max, const char *format, const struct tm *tm);
```

Used in:
- Logging: `time(NULL)` + `localtime()` + `strftime(buf, sizeof(buf), "%H:%M:%S", lt)` → formatted timestamp
- CGI timeout: `time(NULL) - c.cgi_start > CGI_TIMEOUT_SEC`
- Response: HTTP `Date:` header generation

---

### access() / stat() / unlink()

```cpp
int access(const char *path, int mode);  // F_OK=exists, R_OK=readable, W_OK=writable
int stat(const char *path, struct stat *buf);  // get file info (size, type, mtime)
int unlink(const char *path);            // delete a file
```

Used by Youssef's Router and Executor:
- `access(path, F_OK)` → returns 0 if file exists, -1 if not → 404
- `access(path, R_OK)` → returns 0 if readable, -1 if not → 403
- `stat(path, &st)` → `S_ISDIR(st.st_mode)` checks if it's a directory
- `unlink(path)` → DELETE handler
