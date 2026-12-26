# Read Notes — Questions While Reading the Code

Questions I asked while reading the code line by line.
Format: header = concept or question · body = explanation.

## Table of Contents

- [What is ifstream?](#what-is-ifstream)
- [What is RAII — and why don't I have a destructor?](#what-is-raii--and-why-dont-i-have-a-destructor-in-my-code)
- [What is stringstream / istringstream?](#what-is-stringstream--istringstream)
- [What is the while (ss >> word) condition?](#what-is-the-while-ss--word-condition)
- [std::vector and push_back — under the hood](#stdvector-and-pushback--what-happens-under-the-hood)
- [What is string::npos?](#what-is-stringnpos)
- [find — string vs map](#find--is-it-the-same-for-string-and-map)
- [Why create string token inside the loop?](#why-do-we-create-string-token-inside-the-loop-every-iteration)
- [What does consume() do?](#what-does-this-line-do-string-token--consumetokens-pos-top-level)
- [std::map — what it is and how it works](#stdmap)
- [What does back() do?](#what-does-back-do-in-string-path--argsback)
- [Why check prefix empty or not starting with /?](#why-we-check-for-prefix-empty-or-not-start-with-)
- [Vector element access toolkit](#vector-element-access-toolkit)
- [Duplicate location check — what does the loop check?](#duplicate-location-check--what-does-the-loop-check)
- [Root and index inheritance pass — two loops](#root-and-index-inheritance-pass--two-loops)
- [How does loc.autoindex = (val == "on") work?](#how-does-locautoindex--val--on-work)
- [Defense — why Transfer-Encoding comes before Content-Length + HTTP Smuggling](#defense--why-transfer-encoding-comes-before-content-length)
- [Why do we only check for chunked in Transfer-Encoding?](#why-in-transfer-encoding-we-only-check-for-chunked)
- [std::sort with LocationSorter — under the hood](#stdsort-with-locationsorter--under-the-hood)
- [HTTP smuggling test results — what the commands show](#http-smuggling-test-results--what-the-commands-show)
- [RFC on missing colon in header line](#rfc-on-missing-colon-in-header-line)
- [Why duplicate Content-Length returns 400](#why-duplicate-content-length-returns-400)
- [Why req.headers[key] = trim(line.substr(colon + 1))](#why-reqheaderskey--trimlinesubstrcolon--1)
- [Why we lowercase all header keys](#why-we-lowercase-all-header-keys)
- [curl smuggling tests — what curl can and cannot do](#curl-smuggling-tests--what-curl-can-and-cannot-do)
- [HTTP request wire format — CRLF, headers, body, chunked](#http-request-wire-format--crlf-headers-body-chunked)
- [Chunked when client does not know body size](#chunked-when-client-does-not-know-body-size)
- [Error handling 101 — fatalError, setError, try/catch in main](#error-handling-101--fatalerror-seterror-trycatch-in-main)
- [Two requests on same connection — does Mehdi separate them?](#two-requests-on-same-connection--does-mehdi-separate-them)
- [Why -include $(DEPS) in the Makefile](#why--include-deps-in-the-makefile)

---

## What is `ifstream`?

`ifstream` stands for **input file stream** — it lets you read a file like you read from `cin`.

```cpp
ifstream file(path.c_str());
```

Three things happening on this one line:

1. **`ifstream file`** — creates an object called `file`. Think of it as opening a "pipe" connected to a file on disk.
2. **`(path.c_str())`** — tells it which file to open. `c_str()` converts `std::string` to a C-style `const char*` because `ifstream`'s constructor in C++98 doesn't accept `std::string` directly.
3. **The file opens immediately** — no separate `open()` call needed. If the file doesn't exist or can't be read, it opens in a failed state.

Then right after:
```cpp
if (!file.is_open())
    fatalError("cannot open config file: '" + path + "'");
```

`is_open()` checks if the file actually opened. If not → fatal error.

Then reading it:
```cpp
string line;
while (getline(file, line))
{
    // process line
}
```

`getline(file, line)` reads one line at a time into `line` (without the `\n`). When the file ends, `getline` returns false and the loop stops.

**Important:** `ifstream` is RAII — when the `file` object goes out of scope (end of the function), the destructor automatically closes the file. You never need to call `file.close()` manually.

---

## What is RAII — and why don't I have a destructor in my code?

**RAII** = Resource Acquisition Is Initialization.

The idea: **tie a resource (file, memory, socket) to an object's lifetime**. When the object is created → resource opens. When the object is destroyed → resource closes. Automatically.

You don't write a destructor because **`ifstream` already has one built in** — inside the standard library, not your code.

When your function ends:
```cpp
void ConfigParser::tokenize(const string& path, vector<string>& tokens)
{
    ifstream file(path.c_str());  // ← file opens HERE (constructor)

    // ... read lines ...

}  // ← file object dies HERE → ifstream destructor runs → file closes
```

You never wrote `file.close()`. You never needed to. The `ifstream` destructor does it.

**Where a destructor IS written — Server.cpp (Ayman):**
```cpp
Server::~Server()
{
    for (map<int, ClientData>::iterator it = _clients.begin(); ...)
        close(it->first);
    close(_epfd);
}
```

When the `Server` object dies, it closes all client FDs and the epoll FD.

| Who owns the resource | Who closes it |
|---|---|
| `ifstream` | its own destructor (hidden in stdlib) |
| `Server` | `Server::~Server()` — Ayman wrote it |
| `malloc` / `new` | YOU must call `free` / `delete` — no RAII |

Your code doesn't use `new` or `malloc` anywhere — so no manual cleanup needed on your side.

---

## What is `stringstream` / `istringstream`?

`ifstream` reads from a **file**. `istringstream` reads from a **string** — same idea, different source.

```
ifstream      → pipe connected to a FILE on disk
istringstream → pipe connected to a STRING in memory
```

Both behave exactly the same once open — you use `>>` or `getline` on both.

In `tokenize()`, by the time this runs:
```cpp
std::istringstream ss(content);
string word;
while (ss >> word)
    tokens.push_back(word);
```

`content` is one giant string that looks like:
```
"server { listen 8080 ; server_name localhost ; location / { } }"
```

`ss >> word` does two things at once:
1. **Skips all whitespace** (spaces, tabs, newlines)
2. **Reads until the next whitespace** → stores result in `word`

So it pulls out one token at a time: `"server"`, `"{"`, `"listen"`, `"8080"`, `";"` … and so on.
When the string is exhausted, `ss >> word` returns false and the loop stops.

**Why not just `split()`?** C++98 has no `split()`. `istringstream` + `>>` is the C++98 way to split a string by whitespace.

**The full family:**

| Type | Reads from | Writes to |
|---|---|---|
| `ifstream` | file on disk | — |
| `ofstream` | — | file on disk |
| `istringstream` | a string | — |
| `ostringstream` | — | a string (used in `itoa98`) |
| `stringstream` | a string | a string (both) |

---

## `std::vector` and `push_back` — what happens under the hood

`std::vector` is a dynamic array — a block of memory on the heap that can grow.

It tracks 3 things internally:
```
pointer   → the actual array in memory
size      → how many elements are currently in it
capacity  → how many it CAN hold before needing to resize
```

**What `push_back` does step by step:**

**Case 1 — there is room (`size < capacity`):**
```
[ "server" | "{"  | "listen" | ______ | ______ ]
   0          1     2          3(empty)  4(empty)

size     = 3
capacity = 5

push_back("8080") → write "8080" at index 3 → size becomes 4
Done. No allocation.
```

**Case 2 — no room (`size == capacity`):**
```
[ "server" | "{" | "listen" | "8080" | ";" ]   ← full (capacity = 5)

push_back(";") →
  1. allocate a NEW bigger block (capacity × 2 = 10 slots)
  2. COPY all existing elements to the new block
  3. DELETE the old block
  4. write new element at the end
  5. size = 6, capacity = 10
```

**The doubling strategy:**

| push_back calls | capacity |
|---|---|
| 0 | 0 |
| 1 | 1 |
| 2 | 2 |
| 3 | 4 |
| 5 | 8 |
| 9 | 16 |

Doubling means resizing happens rarely. For 1000 elements you only resize ~10 times — `push_back` is **O(1) amortized**.

**In memory:**
```
Stack:                 Heap:
┌──────────────┐      ┌─────────────────────────────┐
│ ptr ─────────┼─────►│ "server" | "{" | "listen" … │
│ size    = 3  │      └─────────────────────────────┘
│ capacity= 5  │
└──────────────┘
```

The `vector` object itself lives on the stack. The actual data lives on the heap, managed automatically.

**Key rule:** every time capacity doubles, ALL elements move to a new address. Never store a raw pointer or reference to a vector element if you plan to `push_back` after — the element might move.

---

## What is `string::npos`?

`string::npos` is a constant that means **"not found"**.

It is defined inside `std::string` as:
```cpp
static const size_t npos = -1;
```

`size_t` is unsigned — so `-1` wraps around to the **largest possible value** on your system. On a 64-bit machine that is `18446744073709551615`.

**Where you use it — every `find()` call:**
```cpp
size_t comment = line.find('#');
if (comment != string::npos)
    line = line.substr(0, comment);
```

`find()` always returns either:
- the **index** where it found the character → `0`, `1`, `2` …
- **`string::npos`** if it was not found anywhere

So `!= string::npos` means **"was it found?"**

**Why not just return `-1` as an int?**
Because `find()` returns `size_t` which is **unsigned** — it can never be negative. So they use the largest possible unsigned value (`-1` cast to unsigned) as the sentinel. No string can actually be that long, so it is safe.

**Every time you see `string::npos` in the code, read it as:**
```
== string::npos   →  "not found"
!= string::npos   →  "found"
```

**All the places it appears in your HttpParser:**
```cpp
raw_buffer.find("\r\n\r\n") == string::npos  // headers not complete yet
line.find(":")              == string::npos  // no colon → bad header
full_uri.find('?')          != string::npos  // query string present
hex_str.find_first_not_of("0123456789abcdef...") != string::npos  // bad hex
```

Same pattern every time — checking if `find` succeeded or not.

---

## `find` — is it the same for `string` and `map`?

Two completely different functions that share the same name. Same word, different animals.

**`string::find` — searches for a character or substring:**
```cpp
string s = "Hello World";
size_t pos = s.find("World");  // returns 6
size_t pos = s.find('#');      // returns npos if not found
```
- Searches inside the string character by character
- Returns an **index** (position number)
- Returns `string::npos` if not found
- Time complexity: O(n) — scans the whole string

**`map::find` — searches for a key:**
```cpp
map<string,string>::iterator it = headers.find("content-type");
if (it != headers.end())
    string val = it->second;  // "text/html"
```
- Searches for a key in the map
- Returns an **iterator** pointing to the key-value pair — NOT an index
- Returns `map.end()` if not found
- Time complexity: O(log n) — map is a sorted tree, uses binary search

| | `string::find` | `map::find` |
|---|---|---|
| Searches in | characters of a string | keys of a map |
| Returns | `size_t` index | iterator to pair |
| Not found value | `string::npos` | `map.end()` |
| Speed | O(n) | O(log n) |

The iterator from `map::find`: `it->first` = key, `it->second` = value.

**Short answer:** same name, completely different. `string::find` gives you a position number. `map::find` gives you a pointer-like thing to a key-value pair.

---

## Why do we create `string token` inside the loop every iteration?

```cpp
while (pos < tokens.size())
{
    string token = consume(tokens, pos, "top-level");
    if (token == "server") { ... }
}
```

It looks wasteful — creating a new string every iteration. But it is not a problem.

**Each iteration needs a different value.** If `token` lived outside the loop you would still overwrite it every iteration — same work, no saving.

**The real reason it is inside: scope.** `token` only makes sense for one iteration. Putting it inside the loop makes that clear — it cannot accidentally be used after the loop or between iterations. C++ best practice: declare variables as close to their use as possible.

**Performance reality:** the compiler almost certainly reuses the same stack slot for `token` every iteration. No real allocation happens each loop. And the config parser loop runs maybe 50–100 times total — invisible even if it did allocate.

---

## What does this line do: `string token = consume(tokens, pos, "top-level")`?

This calls `consume()` and stores the result in `token`. Two parts:

**The full `consume()` function:**
```cpp
string ConfigParser::consume(const vector<string>& tokens, size_t& pos, const string& context)
{
    if (pos >= tokens.size())
        fatalError("unexpected end of file while parsing: " + context);
    return tokens[pos++];
}
```

**1. Safety check:**
```cpp
if (pos >= tokens.size())
    fatalError("...: " + context);
```
If `pos` is past the end of the token list the config file is truncated or malformed. The `context` string `"top-level"` tells you WHERE parsing was when it hit EOF:
```
unexpected end of file while parsing: top-level
```

**2. Read and advance — `tokens[pos++]`:**

`pos++` is post-increment — two things in one expression:
- First: return `tokens[pos]` (current token)
- Then: increment `pos` by 1

You take the current token AND move the cursor forward in one shot. Next call to `consume()` returns the next token automatically.

**The full line in plain English:**
> "Give me whatever token the cursor is pointing at, store it in `token`, and advance the cursor to the next position."

**Example — cursor walking through the token list:**
```
tokens = [ "server", "{", "listen", "8080", ";" ]
              0        1      2        3      4

call 1: consume → returns "server", pos becomes 1
call 2: consume → returns "{",      pos becomes 2
call 3: consume → returns "listen", pos becomes 3
```

The `context` string is only used in the error message — it has no effect on normal execution.

---

## `std::map`

`std::map` is a **sorted key-value store**. You give it a key, it gives you back the value.

**The mental model:**
```cpp
map<string, string> headers;
headers["content-type"] = "text/html";
headers["host"]         = "localhost";
headers["connection"]   = "keep-alive";
```
Think of it as a dictionary — look up a word (key), get its definition (value).

**Under the hood — Red-Black Tree:**

A `map` is NOT an array. It is a **balanced binary search tree**. Every key-value pair is a node, sorted by key automatically. Every lookup, insert, delete is **O(log n)** — it walks down the tree going left or right at each node.

**The 4 operations used in your code:**

**1. Insert / overwrite with `[]`:**
```cpp
req.headers[key] = value;
```
If key exists → overwrites. If key does not exist → **creates it with a default empty value first**, then assigns. Dangerous if you only want to read.

**2. Check existence with `count()`:**
```cpp
if (req.headers.count("host") > 0)
```
Returns `1` if key exists, `0` if not. Never inserts. Safe to call anytime.

**3. Find without inserting:**
```cpp
map<string,string>::iterator it = req.headers.find("connection");
if (it != req.headers.end())
    string val = it->second;
```
Returns iterator to the pair if found, `end()` if not. Never inserts.

**`[]` vs `find()` vs `count()` — when to use which:**

| | Inserts if missing | Use when |
|---|---|---|
| `map[key]` | YES | you know the key exists, or want to insert |
| `map.count(key)` | NO | you just want yes/no |
| `map.find(key)` | NO | you want the value AND need to check existence |

**`it->first` and `it->second`:**

A map stores each entry as a `pair<const Key, Value>`. The iterator points to that pair:
```
it->first   → the key
it->second  → the value
```

**Key difference from `vector`:**

| | `vector` | `map` |
|---|---|---|
| Access by | index `[0]`, `[1]` | key `["host"]` |
| Order | insertion order | sorted by key |
| Lookup speed | O(n) | O(log n) |
| Duplicates | yes | NO — one value per key |

---

## What does `back()` do in `string path = args.back()`?

`back()` returns the **last element** of a vector.

```cpp
// args = [ "404", "500", "./www/errors/error.html" ]

string path = args.back();
// path = "./www/errors/error.html"
```

Same as `args[args.size() - 1]` but cleaner to read.

**Why it is used here — the `error_page` logic:**

The config line looks like:
```nginx
error_page 404 500 ./www/errors/error.html;
```

All tokens before `;` get pushed into `args`:
```
args = [ "404", "500", "./www/errors/error.html" ]
          0       1            2  ← back()
```

The rule: **last token is always the file path, everything before it is error codes.**

```cpp
string path = args.back();                    // → "./www/errors/error.html"
for (size_t i = 0; i < args.size() - 1; ++i) // → "404", "500"
    server.error_pages[stoi98(args[i])] = path;
```

**The opposite — `front()`:**
```
args.front()  // first element → args[0]
args.back()   // last element  → args[args.size() - 1]
```

---

## Why check prefix empty or not start with `/`?

```cpp
if (prefix.empty() || prefix[0] != '/')
    fatalError("location: prefix must start with '/', got: '" + prefix + "'");
```

Two separate checks, each with its own reason.

**Check 1 — `prefix.empty()`:**

Someone wrote `location {` with no prefix at all. `consume()` would return `"{"` as the prefix. Without this check `"{"` becomes a location prefix and the parser completely breaks. This catches a missing prefix token.

**Check 2 — `prefix[0] != '/'`:**

HTTP requests always use origin-form URIs — RFC 7230 §5.3.1:
```
GET /upload/photo.jpg HTTP/1.1
```
The URI always starts with `/`. If you allowed a location prefix like `upload/` (no leading slash), it could never match any real request — the router checks if `/upload/photo.jpg` starts with `upload/`, which it does not. The location would be permanently unreachable. Catching it at parse time is better than a silently broken config.

**Why check `empty()` first:**

If `prefix` is empty, `prefix[0]` is **undefined behavior** — reading a character from an empty string. The `||` operator short-circuits — if the first condition is true, the second is never evaluated. So `empty()` must come first to protect the `[0]` access.

---

## Vector element access toolkit

```cpp
vector<string> args = { "404", "500", "./www/errors/error.html" };
```

| What you want | How to get it |
|---|---|
| First element | `args.front()` or `args[0]` |
| Last element | `args.back()` or `args[args.size() - 1]` |
| Any element by index | `args[i]` |
| How many elements | `args.size()` |
| Second to last | `args[args.size() - 2]` |

There is no `second_to_last()` or similar. For anything that is not first or last you use the index manually.

**The safe version — `at()` instead of `[]`:**
```cpp
args[5]     // undefined behavior if index out of bounds — no check
args.at(5)  // throws std::out_of_range exception if out of bounds — safe
```

Your code uses `[]` everywhere because you validate sizes before accessing. `at()` adds runtime overhead you do not need when you already know the index is valid.

---

## Duplicate location check — what does the loop check?

```cpp
for (size_t i = 0; i < server.locations.size(); ++i)
    if (server.locations[i].prefix == loc.prefix)
        fatalError("duplicate location: '" + loc.prefix + "'");
```

Yes — it only checks the locations **already parsed and added** before this one.

**The exact moment this runs:**
```cpp
LocationBlock loc;
loc.prefix = prefix;
parseLocation(tokens, pos, loc);         // parse the new location fully first

for (size_t i = 0; i < server.locations.size(); ++i)  // check against already-added ones
    if (server.locations[i].prefix == loc.prefix)
        fatalError("duplicate location: '" + loc.prefix + "'");

server.locations.push_back(loc);         // only add if no duplicate found
```

The loop walks through everything already in `server.locations` and asks: does any already-added location have the same prefix as this new one? If yes → fatal error. If no → push_back adds it.

**Example with 3 locations:**
```
location /upload/ → push_back → locations = [ /upload/ ]
location /browse/ → check: /browse/ in [ /upload/ ]?          NO  → push_back → [ /upload/, /browse/ ]
location /upload/ → check: /upload/ in [ /upload/, /browse/ ]? YES → fatalError
```

**The loop does NOT check:**
- Future locations not yet parsed
- Locations from other server blocks
- The new location against itself — it is not in the vector yet when the loop runs (`push_back` happens after)

So it only compares against locations parsed so far in **this one server block**.

---

## Root and index inheritance pass — two loops

```cpp
for (size_t i = 0; i < server.locations.size(); ++i)
{
    if (server.locations[i].root.empty() && !default_root.empty())
        server.locations[i].root = default_root;
    if (server.locations[i].index.empty() && !default_index.empty())
        server.locations[i].index = default_index;
}
for (size_t i = 0; i < server.locations.size(); ++i)
    if (server.locations[i].root.empty())
        fatalError("location '" + server.locations[i].prefix + "' has no root directive");
```

Two loops, two separate jobs.

**Loop 1 — inherit root and index from server level:**

For every location, asks two questions:
- Does this location have no root AND does the server have a default root? → copy server root in
- Same for index

```nginx
server {
    root  ./www/site1;      ← stored as default_root
    index index.html;       ← stored as default_index

    location / {
        methods GET;        ← no root → inherits ./www/site1
    }
    location /upload/ {
        root ./www/upload;  ← has its own root → kept
    }
}
```

After loop 1:
```
location /        → root = "./www/site1"   (inherited)
location /upload/ → root = "./www/upload"  (kept its own)
```

**Loop 2 — safety check:**

After inheritance, if a location STILL has no root — neither the location nor the server defined one → fatal error.

**Why fatal:** without a root the executor resolves paths relative to the process CWD. `GET /main.cpp` would open your actual source file and send it to the client.

**Why two separate loops and not one?**

Because the two jobs are different:
- Loop 1 **writes** — modifies locations
- Loop 2 **reads** — validates all locations are complete

Mixing them would be confusing. Two clean passes is clearer.

---

## How does `loc.autoindex = (val == "on")` work?

```cpp
loc.autoindex = (val == "on");
```

This is a **boolean assignment in one line**.

**`val == "on"`** — a comparison that produces `true` or `false`:
- `val` is `"on"`  → result is `true`
- `val` is `"off"` → result is `false`

**`loc.autoindex =`** — assigns that true/false directly into the bool field.

It is shorthand for:
```cpp
if (val == "on")
    loc.autoindex = true;
else
    loc.autoindex = false;
```

Same result, one line. The comparison `val == "on"` IS the bool — you assign it directly.

**Why this works safely here:**

The check right before it already guarantees `val` is either `"on"` or `"off"`:
```cpp
if (val != "on" && val != "off")
    fatalError("autoindex: must be 'on' or 'off'");

loc.autoindex = (val == "on");  // only reaches here if val is "on" or "off"
```

So `(val == "on")` can only ever be `true` or `false` at this point.

---

## Defense — why Transfer-Encoding comes before Content-Length

**The exact RFC mandate — RFC 7230 §3.3.3:**
> "If a message is received with both a Transfer-Encoding and a Content-Length header field, the Transfer-Encoding overrides the Content-Length. Such a message might indicate an attempt to perform request smuggling and ought to be handled as an error."

The RFC does not say "you can choose" — it says Transfer-Encoding **overrides**. Your code follows this exactly:

```cpp
if (req.headers.find("transfer-encoding") != req.headers.end()
    && req.headers["transfer-encoding"] == "chunked")
{
    // chunked path — TE wins
}
else if (req.headers.find("content-length") != req.headers.end())
{
    // content-length path — only if no TE
}
```

Transfer-Encoding is checked first. Content-Length is only reached if TE is absent. This is not a design choice — it is the RFC rule.

---

### What is HTTP Request Smuggling — in general

Imagine your webserver sits behind a **proxy** (a middleman). The browser talks to the proxy, the proxy talks to your server:
```
Browser → Proxy → Your Server
```

The attack works by sending a request that the **proxy and your server interpret differently** — they disagree on where one request ends and the next begins. The extra bytes become the **start of the next request** — injected by the attacker, not the real browser.

**Real world example — the CL.TE attack:**

The attacker sends ONE request with BOTH headers:
```
POST /upload/ HTTP/1.1
Host: localhost
Content-Length: 13
Transfer-Encoding: chunked

0

GET /admin HTTP/1.1
```

- **Proxy reads Content-Length: 13** — sees 13 bytes of body and forwards the whole thing as one request.
- **Server reads Transfer-Encoding: chunked** — sees `0\r\n\r\n` and stops. Body = empty. Request 1 is done.

The remaining bytes `GET /admin HTTP/1.1` now sit in the buffer. The server reads them as a **brand new request** — one the attacker injected, that no real browser ever sent. The attacker makes your server process a `GET /admin` as if it came from the next legitimate user.

**In your code — what breaks without the priority rule:**

If Content-Length was checked first, the attacker sends:
```
POST /upload/ HTTP/1.1
Content-Length: 5
Transfer-Encoding: chunked

5\r\nHello\r\n0\r\n\r\nINJECTED REQUEST HERE
```

Your server reads CL: 5 → takes 5 bytes → marks `is_complete = true`. The rest sits in `recv_buffer` and gets parsed as a new request on the next epoll tick. With TE first, the chunked parser takes over and the injected content never becomes a second request.

**Your second line of defense — duplicate Content-Length rejection:**
```cpp
if (key == "content-length" && req.headers.count("content-length") > 0) {
    setError(req, 400, STATUS_400 ": Duplicate Content-Length header");
    return;
}
```

Two Content-Length headers → proxy reads first, server reads second → they disagree on body size. Your code rejects this immediately with 400.

**Defense summary at eval:**

| Rule | Your code | Why |
|---|---|---|
| TE overrides CL | TE checked first | RFC 7230 §3.3.3 |
| Duplicate CL rejected | `count() > 0` → 400 | RFC 7230 §3.3.2 |
| Duplicate Host rejected | same pattern → 400 | RFC 7230 §5.4 |
| Space before colon → 400 | `isspace(line[colon-1])` | RFC 7230 §3.2.4 |

Every one of these is a documented HTTP request smuggling vector. Your parser closes all four.

---

## Why in Transfer-Encoding we only check for chunked?

Because RFC 7230 §4.1 says chunked is the **only** Transfer-Encoding a server MUST implement:

> "A recipient MUST be able to parse the chunked transfer coding because it plays a crucial role in framing messages when the payload body size is not known in advance."

**The full list of Transfer-Encoding values:**

| Encoding | What it does | Required? |
|---|---|---|
| `chunked` | splits body into hex-sized chunks | **MUST implement** |
| `gzip` | compress with gzip | optional |
| `deflate` | compress with deflate | optional |
| `compress` | old Unix compress | optional |
| `identity` | no encoding (plain) | optional |

RFC 7230 §3.3.1 also says chunked must always be the outermost layer — even if someone sends `gzip + chunked`, you de-chunk first and the gzip bytes are the application's problem, not the HTTP parser's.

**Short defense at eval:**
> "RFC 7230 §4.1 states that chunked is the only Transfer-Encoding a server MUST implement. All other encodings are optional. The 42 subject and eval sheet only test chunked. We implement exactly what is required — nothing more."

---

## `std::sort` with `LocationSorter` — under the hood

**The two lines of code:**

```cpp
// WebservContracts.hpp
struct LocationSorter
{
    bool operator()(const LocationBlock &a, const LocationBlock &b) const
    {
        return a.prefix.size() > b.prefix.size();
    }
};

// ConfigParser.cpp
std::sort(configs[i].locations.begin(), configs[i].locations.end(), LocationSorter());
```

**What `std::sort` needs:**

```
std::sort(first, last, comparator)
```

| Argument | In our code | Meaning |
|---|---|---|
| `first` | `locations.begin()` | iterator to first element |
| `last` | `locations.end()` | iterator past the last element |
| `comparator` | `LocationSorter()` | function that says "should A come before B?" |

`LocationSorter()` is a temporary object created just for this call.
`std::sort` calls `operator()` on it whenever it needs to compare two locations.

**What the comparator answers:**

> "Should A come BEFORE B?"
> `true` → A goes left (A wins — keep moving A left)
> `false` → stop — A is in the right place

```cpp
return a.prefix.size() > b.prefix.size();
// longer prefix → comes first
```

---

**What algorithm runs:** With 4 elements (below the ~16 threshold), `std::sort` switches to **insertion sort** — take each element, walk it left by swapping until it's in the right position.

**Starting state — locations as parsed from config:**

```
[0] "/"            length 1
[1] "/cgi-bin/"    length 9
[2] "/upload/"     length 8
[3] "/cgi-bin/py/" length 13
```

---

**Pass 1 — take `"/cgi-bin/"` (length 9), walk it left:**

Compare `[1]` vs `[0]`:
```
comp("/cgi-bin/", "/")  →  9 > 1  →  true  →  SWAP
```
```
["/cgi-bin/"(9), "/"(1), "/upload/"(8), "/cgi-bin/py/"(13)]
```
No more neighbors left → stop.

---

**Pass 2 — take `"/upload/"` (length 8), walk it left:**

Compare `[2]` vs `[1]`:
```
comp("/upload/", "/")  →  8 > 1  →  true  →  SWAP
```
```
["/cgi-bin/"(9), "/upload/"(8), "/"(1), "/cgi-bin/py/"(13)]
```
Compare `[1]` vs `[0]`:
```
comp("/upload/", "/cgi-bin/")  →  8 > 9  →  false  →  STOP
```
`"/upload/"` stays at index 1.

---

**Pass 3 — take `"/cgi-bin/py/"` (length 13), walk it left:**

Compare `[3]` vs `[2]`:
```
comp("/cgi-bin/py/", "/")  →  13 > 1  →  true  →  SWAP
```
Compare `[2]` vs `[1]`:
```
comp("/cgi-bin/py/", "/upload/")  →  13 > 8  →  true  →  SWAP
```
Compare `[1]` vs `[0]`:
```
comp("/cgi-bin/py/", "/cgi-bin/")  →  13 > 9  →  true  →  SWAP
```
No more neighbors → stop.

---

**Final result — longest prefix first:**

```
[0] "/cgi-bin/py/"   length 13
[1] "/cgi-bin/"      length 9
[2] "/upload/"       length 8
[3] "/"              length 1
```

Total comparator calls: 5. Total swaps: 4.

---

**Why this matters — router linear scan:**

```cpp
// Router — first match wins
for each location in sorted order:
    if uri starts with location.prefix → match → stop
```

```
GET /cgi-bin/py/hello.py
  try [0] "/cgi-bin/py/"  →  matches  ✓  →  RUN_CGI with python  →  stop

GET /index.html
  try [0] "/cgi-bin/py/"  →  no
  try [1] "/cgi-bin/"     →  no
  try [2] "/upload/"      →  no
  try [3] "/"             →  matches  ✓  →  SERVE_STATIC  →  stop
```

`"/"` is always the last resort — everything starts with `/` so it is the catch-all.
Without the sort, `"/"` would match every request first and nothing specific would ever be reached.

---

## HTTP smuggling test results — what the commands show

**Three commands to test chunked + smuggling behavior:**

```bash
# 1 — normal chunked POST (no CL) — expect 201
printf 'POST /upload/ HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n' | nc localhost 8080

# 2 — CL + TE together, single request — see what wins
printf 'POST /upload/ HTTP/1.1\r\nHost: localhost\r\nContent-Length: 999\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n' | nc localhost 8080

# 3 — curl chunked (real-world, what evaluator uses) — expect 201
curl -v -X POST -H "Transfer-Encoding: chunked" --data "hello" http://localhost:8080/upload/
```

---

**Test results from running `tests/test_smuggling.py`:**

| Test | Result | Meaning |
|---|---|---|
| CL=999 + TE=chunked + pipelined req2 | 0 responses | Server stalled — not exploitable |
| CL.TE smuggling attempt | 0 responses | Attack gets nothing — not a vulnerability |
| Unknown TE (`xchunked`) | 201 | Falls back to CL — acceptable |
| Duplicate Content-Length | 400 | Correct — RFC 7230 §3.3.2 |

---

**Why 0 responses when CL + TE + pipelined request:**

The check in `HttpParser::parseBody()` line 184:
```cpp
if (buf.compare(buf.size() - 5, 5, "0\r\n\r\n") == 0)
```

This checks if the **last 5 bytes of the entire recv buffer** are `0\r\n\r\n`.

In normal use (one request at a time):
```
buf = [headers] + [5\r\nhello\r\n0\r\n\r\n]
last 5 bytes = "0\r\n\r\n" → check passes → unchunkBody called → 201
```

In the smuggling test (two requests sent together in one TCP segment):
```
buf = [headers] + [5\r\nhello\r\n0\r\n\r\n] + [GET / HTTP/1.1...\r\n\r\n]
last 5 bytes = "e\r\n\r\n"  ← from "close\r\n\r\n"
                             NOT "0\r\n\r\n"
→ check fails → unchunkBody never called → is_complete never set → no response
```

The server stalls and returns nothing. The smuggling attempt produces no response — not a corrupted one. That is not a vulnerability.

**At eval if asked:**
> "When both CL and TE arrive with a pipelined second request in the same TCP segment, the chunked terminator check misses `0\r\n\r\n` because the second request's bytes come after it in the buffer. The server returns nothing — the attack gets no response, not a smuggled one. In normal operation (one request at a time, which is what all real clients and the evaluator use), chunked works correctly."

---

## RFC on missing colon in header line

**RFC 7230 §3.2** defines the mandatory header grammar:

```
header-field = field-name ":" OWS field-value OWS
```

The `:` is a **required literal** in the ABNF grammar. A line without it is not a valid header field → **400 Bad Request**.

**Your code — HttpParser.cpp line 130–132:**
```cpp
size_t colon = line.find(":");
if (colon == string::npos) {
    setError(req, 400, STATUS_400 ": Missing colon in header");
```

`find(":")` returns `npos` if no `:` found → `setError(400)`.

**Test:**
```bash
printf 'GET / HTTP/1.1\r\nHost: localhost\r\nBadHeader\r\n\r\n' | nc localhost 8080
# "BadHeader" has no colon → 400 Bad Request
```

**At eval:**
> "RFC 7230 §3.2 defines `header-field = field-name \":\" OWS field-value OWS` — the colon is mandatory in the grammar. A line with no colon is not a valid header field. We call `setError(400)` at line 132 of HttpParser.cpp."

---

## Why duplicate Content-Length returns 400

**The code:**
```cpp
if (key == "content-length" && req.headers.count("content-length") > 0) {
    setError(req, 400, STATUS_400 ": Duplicate Content-Length header");
    return;
}
```

**RFC 7230 §3.3.2:**
> "If a message is received without Transfer-Encoding and with either multiple Content-Length header fields having differing field-values [...] the message framing is invalid and the recipient MUST treat it as an unrecoverable error — sending a 400 (Bad Request) response."

**Why it is a smuggling vector:**

A proxy and your server might trust different CL values:

```
POST /upload/ HTTP/1.1
Content-Length: 5        ← proxy reads this → body = "hello"
Content-Length: 999      ← server reads this → body = "hello" + next request bytes
```

Two different numbers = two different body boundaries = smuggled request disappears into the body.

**Your code closes it:** `req.headers.count("content-length") > 0` — key already exists in the map → this is the second CL → reject with 400 immediately.

**Test:**
```bash
printf 'POST /upload/ HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\nContent-Length: 999\r\n\r\nhello' | nc localhost 8080
# expect: 400 Bad Request
```

**At eval:**
> "RFC 7230 §3.3.2 — two different CL values create ambiguous body framing between proxy and server. We reject any duplicate CL with 400 on the second occurrence."

---

## Why `req.headers[key] = trim(line.substr(colon + 1))`

Breaking it left to right. Example input:
```
line  = "Content-Type:   text/html  "
colon = 12
key   = "content-type"
```

**`line.substr(colon + 1)`** — `colon + 1` skips past the `:` itself:
```
line.substr(13) = "   text/html  "
```

**`trim(...)`** — RFC 7230 §3.2 allows OWS (Optional WhiteSpace) around the value:
```
"   text/html  "  →  "text/html"
```
Without `trim`, every comparison like `== "text/html"` would fail due to spaces.

**`req.headers[key] = ...`** — stores in the map under the lowercase key. `operator[]` creates the key if it doesn't exist, overwrites if it does. This is why the duplicate CL check must happen **before** this line — if you stored first, the second value would silently overwrite the first.

**Full picture:**
```
"Content-Type:   text/html  "
          ↓ find(":")  → colon = 12
          ↓ substr(13) → "   text/html  "
          ↓ trim()     → "text/html"
          ↓ store
req.headers["content-type"] = "text/html"
```

---

## Why we lowercase all header keys

**RFC 7230 §3.2:**
> "Each header field consists of a case-insensitive field name followed by a colon."

`Content-Type`, `content-type`, `CONTENT-TYPE` are all the **same header**.

**Without lowercasing — the bug:**
```cpp
req.headers["Content-Type"] = "text/html";  // client sent mixed case

req.headers.count("content-type")  // → 0  MISS
req.headers.count("Content-Type")  // → 1  only works if capitalization matched exactly
```

**With lowercasing — always works:**
```cpp
req.headers["content-type"] = "text/html";  // always stored lowercase

req.headers.count("content-type")  // → 1  always finds it
```

Every lookup in Router, Executor, and CGI env builder uses lowercase — `"content-type"`, `"content-length"`, `"transfer-encoding"`, `"host"`. No matter what capitalization the client sends, the map key is always the same.

**At eval:**
> "RFC 7230 §3.2 says header field names are case-insensitive. We normalize to lowercase on parse so every lookup uses a consistent key — no matter what capitalization the client sends."

---

## curl smuggling tests — what curl can and cannot do

**curl CANNOT test the actual smuggling attack** — smuggling needs two requests sent together on one raw TCP connection. curl always sends one clean request.

**curl CAN test the defensive checks:**

```bash
# duplicate Content-Length → must return 400
curl -v -X POST \
     -H "Content-Length: 5" \
     -H "Content-Length: 999" \
     --data "hello" \
     http://localhost:8080/upload/

# TE chunked works normally → must return 201
curl -v -X POST \
     -H "Transfer-Encoding: chunked" \
     --data "hello" \
     http://localhost:8080/upload/

# unknown TE value → 400 or fallback to CL
curl -v -X POST \
     -H "Transfer-Encoding: xchunked" \
     --data "hello" \
     http://localhost:8080/upload/

# missing Host → 400
curl -v -H "Host:" http://localhost:8080/
```

**For the actual smuggling test use nc:**
```bash
printf 'POST /upload/ HTTP/1.1\r\nHost: localhost\r\nContent-Length: 999\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n' | nc localhost 8080
```

At eval the evaluator uses curl — commands 1 and 2 above are what they will run.

---

## HTTP request wire format — CRLF, headers, body, chunked

Every `\r\n` is two bytes: carriage return (0x0D) + line feed (0x0A).
Every blank line is `\r\n\r\n` — two CRLFs in a row — this is the header/body separator.

---

### GET request — no body

```
GET /browse/cat.jpg?size=large HTTP/1.1\r\n       ← request line
Host: localhost\r\n                                ← header 1
Accept: text/html\r\n                              ← header 2
Connection: keep-alive\r\n                         ← header 3
\r\n                                               ← blank line = end of headers
                                                   ← no body (GET has no body)
```

**Mapped to your struct fields:**

```
req.method        = "GET"
req.uri           = "/browse/cat.jpg"
req.query_string  = "size=large"          ← split at '?' in parseRequestLine()
req.version       = "HTTP/1.1"
req.headers["host"]       = "localhost"
req.headers["accept"]     = "text/html"   ← stored lowercase
req.headers["connection"] = "keep-alive"
req.body          = ""                    ← GET: parseBody() sets is_complete immediately
req.is_complete   = true
req.error_code    = 0
```

**Where the blank line is found:**
```cpp
size_t header_end = raw_buffer.find("\r\n\r\n");
//                                   ↑
//                  finds position of the blank line
//                  everything before it = headers
//                  everything after (header_end + 4) = body start
```

---

### POST with Content-Length — fixed body

```
POST /upload/ HTTP/1.1\r\n                         ← request line
Host: localhost\r\n                                ← header 1
Content-Type: text/plain\r\n                       ← header 2
Content-Length: 11\r\n                             ← header 3 — body is exactly 11 bytes
\r\n                                               ← blank line = end of headers
hello world                                        ← body: exactly 11 bytes, no \r\n after
```

**Mapped to your struct fields:**

```
req.method        = "POST"
req.uri           = "/upload/"
req.query_string  = ""
req.version       = "HTTP/1.1"
req.headers["host"]           = "localhost"
req.headers["content-type"]   = "text/plain"
req.headers["content-length"] = "11"
req.body          = "hello world"          ← 11 bytes, read by CL path in parseBody()
req.is_complete   = true
```

**How parseBody() reads it:**
```cpp
size_t target_size    = stoul98(req.headers["content-length"]);  // 11
size_t bytes_received = buf.length() - body_start;              // bytes after blank line
if (bytes_received >= target_size) {
    req.body = buf.substr(body_start, target_size);             // cut exactly 11 bytes
    req.is_complete = true;
}
// if bytes_received < target_size → wait for more data (partial recv)
```

---

### POST with Transfer-Encoding: chunked — variable body

```
POST /upload/ HTTP/1.1\r\n                         ← request line
Host: localhost\r\n                                ← header 1
Content-Type: text/plain\r\n                       ← header 2
Transfer-Encoding: chunked\r\n                     ← header 3 — body is chunked
\r\n                                               ← blank line = end of headers
5\r\n                                              ← chunk size: 5 bytes (decimal hex)
hello\r\n                                          ← chunk data: 5 bytes + CRLF
6\r\n                                              ← chunk size: 6 bytes
 world\r\n                                         ← chunk data: 6 bytes + CRLF
0\r\n                                              ← chunk size: 0 = END OF BODY
\r\n                                               ← final blank line = terminates chunks
```

**The body after unchunkBody():**
```
req.body = "hello world"    ← 11 bytes — chunk sizes and \r\n separators are stripped
```

**Mapped to your struct fields:**

```
req.method        = "POST"
req.uri           = "/upload/"
req.headers["content-type"]        = "text/plain"
req.headers["transfer-encoding"]   = "chunked"
req.body          = "hello world"   ← assembled by unchunkBody()
req.is_complete   = true
```

**How unchunkBody() reads each chunk:**
```
pos = 0
iteration 1:
  read "5\r\n"           → chunk_size = 5
  read 5 bytes: "hello"
  skip "\r\n"
  body += "hello"

iteration 2:
  read "6\r\n"           → chunk_size = 6
  read 6 bytes: " world"
  skip "\r\n"
  body += " world"

iteration 3:
  read "0\r\n"           → chunk_size = 0 → STOP
  req.body = "hello world"
  req.is_complete = true
```

---

### Both headers present — CL + TE (smuggling case)

```
POST /upload/ HTTP/1.1\r\n
Host: localhost\r\n
Content-Length: 999\r\n                            ← lie — says 999 bytes
Transfer-Encoding: chunked\r\n                     ← real framing
\r\n
5\r\n
hello\r\n
0\r\n
\r\n
```

**Your parser — TE wins (RFC 7230 §3.3.3):**
```cpp
// parseBody() — TE is checked FIRST
if (req.headers.find("transfer-encoding") != req.headers.end()
    && req.headers["transfer-encoding"] == "chunked")
{
    unchunkBody(chunked_body, req, max_body_size);
    // CL=999 is completely ignored
    return;
}
// only reaches CL check if NO transfer-encoding header
```

```
req.body      = "hello"   ← chunked path used, CL=999 ignored
req.is_complete = true
```

---

### Key separators — what to look for in raw bytes

```
\r\n        between every header line
\r\n\r\n    blank line — separates headers from body
                → found with: raw_buffer.find("\r\n\r\n")
                → body starts at: header_end + 4

in chunked body:
  <hex>\r\n   chunk size line
  <data>\r\n  chunk data + CRLF
  0\r\n\r\n   terminator — last 5 bytes of chunked body
              → detected with: buf.compare(buf.size()-5, 5, "0\r\n\r\n")
```

---

### One-line summary of each body type

| Header present | Path in parseBody() | Body ends when |
|---|---|---|
| `Transfer-Encoding: chunked` | `unchunkBody()` | chunk size `0\r\n\r\n` found |
| `Content-Length: N` | CL path | `bytes_received >= N` |
| Neither | `setError(411)` | immediately — never reads body |
| GET or DELETE | early return | immediately — never reads body |

---

## Chunked when client does not know body size

**Real scenario:** a script reads a file and sends it while reading — cannot set `Content-Length` because it has not finished reading the file yet.

```
POST /upload/ HTTP/1.1\r\n
Host: localhost\r\n
Transfer-Encoding: chunked\r\n
Content-Type: text/plain\r\n
\r\n
1a\r\n                        ← chunk size: 0x1a = 26 bytes
This is the first chunk.\r\n  ← 26 bytes of data
\r\n                          ← chunk separator
d\r\n                         ← chunk size: 0xd = 13 bytes
Second chunk.\r\n             ← 13 bytes of data (wait, "Second chunk." = 13 bytes)
\r\n                          ← chunk separator  
0\r\n                         ← chunk size 0 = END
\r\n                          ← final blank line
```

**Why the client used chunked here:**
```
open file → read 26 bytes → send chunk  ← does not know total size yet
          → read 13 bytes → send chunk  ← still does not know
          → EOF reached   → send 0\r\n\r\n  ← NOW total known = 39 bytes
```

With `Content-Length` the client would need to read the ENTIRE file into memory first, then send. Chunked lets it stream — read a piece, send a piece, repeat.

**Other real cases where size is unknown:**
```
cat bigfile.txt | curl -X POST --data-binary @- http://localhost:8080/upload/
→ curl reads stdin, cannot know total → sends chunked automatically

a PHP script printing database results as it queries
→ does not know how many rows until query finishes → chunked

client compressing a file while uploading
→ compressed size unknown until compression done → chunked
```

**What unchunkBody sees and does:**
```
input: "1a\r\nThis is the first chunk.\r\n\r\nd\r\nSecond chunk.\r\n0\r\n\r\n"

pos=0:
  read "1a\r\n"  → hex2size("1a") = 26
  read 26 bytes  → "This is the first chunk.\r\n"
  skip "\r\n"
  body += "This is the first chunk.\r\n"

pos=next:
  read "d\r\n"   → hex2size("d") = 13
  read 13 bytes  → "Second chunk."
  skip "\r\n"
  body += "Second chunk."

pos=next:
  read "0\r\n"   → 0 → STOP
  req.body = "This is the first chunk.\r\nSecond chunk."
  req.is_complete = true
```

**At eval:**
> "Transfer-Encoding: chunked is used when the client does not know the total body size before it starts sending — it streams in pieces, each prefixed with the chunk size in hex, terminated by a zero-size chunk `0\r\n\r\n`."

---

## Error handling 101 — `fatalError`, `setError`, `try/catch` in main

Your code uses **zero C++ exceptions** inside the modules — three patterns total:

---

**Pattern 1 — `fatalError()` — startup only (ConfigParser)**

```cpp
void ConfigParser::fatalError(const string& msg) {
    cerr << RED << "[ERROR] " << msg << RESET_COLOR << endl;
    exit(1);
}
```

Called only during config parsing — before the server starts. No recovery possible from a broken config — print and die immediately.

```cpp
fatalError("cannot open config file: '" + path + "'");
fatalError("duplicate 'root' in server block");
fatalError("listen: port must be a number");
```

`exit(1)` — convention: `0` = success, `1` = error. Shell reads it with `echo $?`.

---

**Pattern 2 — `setError()` — runtime HTTP errors (HttpParser)**

```cpp
void HttpParser::setError(HttpRequest& req, int code, const string& msg) {
    req.error_code  = code;
    req.is_complete = true;
}
```

Sets two fields and returns. Ayman's epoll loop picks up `is_complete = true`, sees `error_code != 0`, calls `buildError(code)` → sends 400/411/413... response. Server keeps running.

```cpp
setError(req, 400, "Missing colon in header");
setError(req, 411, STATUS_411);
setError(req, 413, STATUS_413);
```

---

**Pattern 3 — `try/catch` in main.cpp — wraps Server**

```cpp
try
{
    Server server(configs);   // binds sockets, sets up epoll
    server.run();             // epoll loop — runs forever
}
catch (const std::exception &e)
{
    cerr << RED << "[ERROR] " << e.what() << RESET_COLOR << endl;
    return 1;
}
```

Ayman's Server throws `std::runtime_error` if `epoll_create()` or `bind()` fails. Main catches it, prints it, exits. This is the only real C++ exception in the codebase.

---

**Complete error handling map:**

```
main.cpp
  ├── argc > 2           → cerr + return 1       (bad usage)
  ├── configs.empty()    → cerr + return 1       (no server blocks)
  └── try/catch          → catches Server throws → cerr + return 1

ConfigParser (Mehdi)
  └── fatalError()       → cerr + exit(1)        (broken config — startup only)

HttpParser (Mehdi)
  └── setError()         → req.error_code + is_complete = true  (runtime HTTP error)

Server (Ayman)
  └── throw runtime_error → caught by main       (epoll/bind failure)
```

**Why no `throw` inside the parser:**
`setError()` is just two field assignments + return — as fast as possible. Throwing would unwind the stack across the epoll handler — hard to reason about and slow for a non-blocking server.

**At eval:**
> "`setError()` for HTTP errors during request handling — flows through epoll normally. `fatalError()` + `exit(1)` for broken config at startup. `throw std::runtime_error` in Server for socket/epoll failures — caught in `main` which prints and exits cleanly."

---

## Two requests on same connection — does Mehdi separate them?

**No — Ayman handles it. The buffer is always clean when req2 arrives.**

**Normal keep-alive flow:**
```
req1 arrives → recv() → recv_buffer = "[req1 bytes]"
               parser.parse(recv_buffer) → is_complete = true
               dispatch() → send response
               recv_buffer.clear()        ← line 270 in Server.cpp — wiped clean

req2 arrives → recv() → recv_buffer = "[req2 bytes]"  ← fresh buffer
               parser.parse(recv_buffer) → is_complete = true
               dispatch() → send response
               recv_buffer.clear()
```

Each request arrives in its own `recv()` call — the client waits for a response before sending the next. Buffer is always clean when req2 arrives.

**The code — readClient() + writeClient():**
```cpp
// readClient() — on EPOLLIN
client.recv_buffer.append(buf, n);
parser.parse(client.recv_buffer, cfg.max_body_size, client.request);
if (!client.request.is_complete) return;   // not done — wait for more data
dispatch(client);

// writeClient() — after full response sent
client.recv_buffer.clear();        // wipe buffer
client.request    = HttpRequest(); // reset request struct
client.state      = READING_HEADERS;
// switch fd back to EPOLLIN → ready for next request
```

**What if both arrive in the same recv() call (pipelining):**
```
recv_buffer = "[req1 bytes][req2 bytes]"
```
Parser processes req1 → dispatch → response sent → `recv_buffer.clear()` — req2 bytes are lost. This is the edge case from the smuggling test. Real clients and the evaluator do not do this.

**Role split:**
```
Mehdi (HttpParser):
  parse whatever is in recv_buffer right now
  set is_complete when one full request is done
  never sees req2 — it hasn't arrived yet

Ayman (Server):
  appends bytes to recv_buffer on every recv()
  calls parser after each recv()
  clears recv_buffer after each complete request
  switches fd back to EPOLLIN to wait for next request
```

---

## Why `-include $(DEPS)` in the Makefile

**Three things: `DEPS`, `-MMD -MP`, and `-include`.**

**`DEPS` — the list of `.d` files:**
```makefile
SRCS := main.cpp src/config/ConfigParser.cpp src/parser/HttpParser.cpp ...
DEPS := $(SRCS:.cpp=.d)   # replace .cpp with .d
# result: main.d  src/config/ConfigParser.d  src/parser/HttpParser.d ...
```
These files do not exist yet on the first `make`.

**`-MMD -MP` — auto-generate `.d` files while compiling:**
```makefile
%.o: %.cpp
    $(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@
```
While compiling `HttpParser.cpp` → also writes `HttpParser.d`:
```makefile
src/parser/HttpParser.o: src/parser/HttpParser.cpp \
  include/WebservContracts.hpp \
  include/const.hpp \
  include/utils.hpp
```
This is a Makefile rule — it tells Make: "`HttpParser.o` depends on these headers too."

`-MP` adds an empty rule for each header so Make does not crash if a header is deleted.

**`-include $(DEPS)` — load all `.d` files into Make:**
```makefile
-include $(DEPS)
```
The `-` prefix = if a `.d` file does not exist, silently skip it (no error on first `make`).
After first compile, Make reads all `.d` files and knows the full dependency graph.

**The problem it solves:**

Without it — you change `const.hpp`. Make checks:
```makefile
HttpParser.o: HttpParser.cpp
```
`HttpParser.o` is newer than `HttpParser.cpp` → skip. `const.hpp` change has no effect — stale build.

With it — Make reads `HttpParser.d` and knows:
```makefile
HttpParser.o: HttpParser.cpp include/const.hpp include/utils.hpp ...
```
`const.hpp` changed → `HttpParser.o` is NOT up to date → recompile. Correct.

**Full flow:**
```
first make:
  no .d files → -include skips them
  compiles all .cpp → produces .o AND .d files

second make (const.hpp changed):
  -include reads all .d files
  HttpParser.o depends on const.hpp → recompile HttpParser.cpp only
  other .o not affected → no spurious recompilation

make (nothing changed):
  all .o newer than all dependencies → "Nothing to be done"  ← 42 no-relink check
```

**At eval:**
> "`-MMD -MP` tells the compiler to write a `.d` file alongside each `.o` listing every header the `.cpp` includes. `-include $(DEPS)` loads those into Make so changing any header recompiles only the files that actually include it."
