# 🎯 Webserv Testing & Exploitation Playbook

This is your step-by-step master guide detailing exactly how to leverage the reference projects, outsmart the 42 official testers, and secure a 100% on the Evaluation Sheet without breaking a sweat.

---

## 🏗️ 1. Exploring the "Reference" Webservs
You have two complete reference servers: `reference_webserv_testing` and `reference_zelb_2.0_webserv_testing`. 

**What are they?**
These are fully completed Webserv projects built by former 42 students. You are not meant to copy-paste them, but to reverse-engineer their logic and watch how a perfect server behaves.

**How to "Play" with them:**
1. **Compile & Run:** Navigate to their folders and type `make`. Once compiled, run them with their default configuration: `./webserv [their_config.conf]`.
2. **The "Ground Truth" Test:** The evaluation sheet demands that if you are unsure of how something should work, you must compare it to NGINX. But even better, you can compare it to these working servers. When you are confused about how an HTTP response header is formatted, you run their binary, use `curl -v http://localhost:8080`, and simply study exactly what string they spit out.
3. **The `poll()` Reverse Engineering:** If Ayman or Mehdi gets stuck on how to handle chunked encoding or `O_NONBLOCK` FDs dropping, you open `zelb_2.0/WebServ.cpp`. You systematically analyze their event loop architecture to see how they handled `POLLIN`/`POLLOUT` states without freezing the server.

---

## 💣 2. The 42 Official Testers (`testers/tester` && `testers/cgi_tester`)
The 42 subject provides two pre-compiled binaries (`tester` and `cgi_tester`) that quite literally hold your grade hostage. The eval sheet says your server *must not crash* under unexpected circumstances.

### `testers/tester` (The Executioner)
**What it is:** A brutal script that bombards your running server with malformed TCP requests.
**How to play with it:**
1. You launch your freshly built server (or a Reference Server to test it out!) on a known port: `./webserv myconfig.conf` binding to `127.0.0.1:8080`.
2. You open a second terminal and run `./testers/tester http://127.0.0.1:8080`.
3. You press `ENTER`. The tester will instantly spoof extreme scenarios: sending headers without bodies, chunked data missing chunks, gigantic URLs, and dropped connections.
4. **The Goal:** If your C++ program prints `Segfault` or throws an unhandled exception and dies: **Grade 0**. If your server survives the barrage, throws `400 Bad Request`, and stays completely alive waiting for the next connection, you pass.

### `testers/cgi_tester`
**What it is:** A fake, specialized `.cgi` binary provided by 42 strictly to test your envp and pipe logic.
**How to play with it:**
1. You configure your `webserv.conf` so that any file ending in `.bla` triggers this specific tester.
2. In Phase 4 (Your CGI Execution Phase), instead of `fork()`ing `/usr/bin/php-cgi`, you `fork()` and `execve("./testers/cgi_tester", ...)`.
3. The official tester will pipe data into your CGI. If you passed the `envp` arrays incorrectly, or if your pipes freeze, the `cgi_tester` will deliberately hang or crash your server. It is purely an integration test for your `pipe()` and `execve()` skills.

---

## 📋 3. Dominating the Evaluation Sheet
The `eval_sheet.txt` is the absolute law. It explicitly outlines the manual tests the evaluator will click through. Here is exactly how to pre-test them yourself before the defense begins:

### 🥊 The Siege Stress Test (Subject Mandate)
**What the Eval Sheet Says:** *"Use Siege to run some stress tests. Availability should be above 99.5% for a simple GET... Verify there is no memory leak... Check if there is no hanging connection."*
**How you play with it:**
1. You install siege: `brew install siege` or `apt-get install siege`.
2. You run `siege -b -c 100 -t 1M http://localhost:8080/`. This opens 100 simultaneous concurrent users hitting your single `poll()` loop nonstop for 1 minute in "benchmark" mode.
3. While it is running, you open `htop` (or macOS Activity Monitor) and watch your `webserv` process. **If the RAM slowly climbs and never drops, you have a Memory Leak. Fail.** **If the CPU locks at 100% and Siege says "Connections Dropped", Ayman's Phase 1 logic failed. Fail.**

### 🛑 The "Multiple Ports / Bad Config" Test
**What the Eval Sheet Says:** *"In the configuration, try to setup the same port multiple times. It should not work. Launch multiple servers at the same time with common ports. Does it work?"*
**How you play with it:**
1. Start your server on port `8080`.
2. Open a new terminal and start *another* instance of your server also on port `8080`.
3. **The Goal:** The second server must gracefully print `"Error: Address already in use"` (checking if `bind()` failed) and shut down cleanly. If it crashes or corrupts the port, you fail.

### 🌐 The "curl" Limits Test
**What the Eval Sheet Says:** *"Limit the client body (use: curl -X POST -H 'Content-Type: plain/text' --data 'BODY IS HERE write something shorter or longer than body limit')."*
**How you play with it:**
1. You set `client_max_body_size 10;` in your `webserv.conf` (Meaning exactly 10 bytes).
2. You run `curl -X POST -d "THIS IS WAY MORE THAN TEN BYTES OBVIOUSLY" http://localhost:8080/upload`.
3. **The Goal:** Mehdi's Parser (Phase 2) reads the `Content-Length`, compares it against your `ServerConfig` limits (Phase 3), realizes it is too big, and instantly drops the connection with an `HTTP/1.1 413 Payload Too Large`.

---

## 🎯 4. The Isolated Testing Breakdown (By Team Member)
Because 42 forbids microservices, you are required to build a Monolith where everything runs in a single thread. **If you try to test the whole server at once on Day 1, it will crash and you won't know whose code caused the segfault.** You must test in absolute isolation first. 

Here is exactly how Ayman, Mehdi, and Youssef must test their own code *before* merging into the main `poll()` loop.

### 🔌 Ayman's Testing (The Non-Blocking Highway)
Ayman's entire job is to keep the connections alive under extreme pressure. He does not care about HTTP or URLs right now.
1. **The FD Leak Hunt:** Ayman writes a basic loop that accepts connections and immediately closes them. He must run his code with `valgrind --track-fds=yes ./webserv`. Then, test connecting 500 times. If `valgrind` says File Descriptors are remaining open, he instantly fails the project.
2. **The "Slow Client" Test using Telnet:** Ayman must open `telnet localhost 8080`. He types exactly one letter: `G`, and waits 10 seconds. Then types `E`, and waits. If his `recv()` blocks the entire server waiting for him to finish typing `GET`, his `O_NONBLOCK` `fcntl()` implementation is broken.
3. **The Brutal Connection Drop:** Ayman sets up a basic response. Someone uses `curl` to download a massive video file, but forcefully unplugs their ethernet cable (or `ctrl+c`) at 50%. Ayman must verify that the OS sends a `SIGPIPE` signal, his server actively catches/ignores it, safely closes the FD, and keeps running smoothly for other users.

### 🛡️ Mehdi's Testing (The Parser & Bouncer)
Mehdi's parser cannot wait for Ayman's sockets to be finished. He must test his parser using fake input strings locally.
1. **The Dummy Harness:** Mehdi writes his own temporary `main.cpp`. Instead of using Ayman's network sockets, Mehdi uses `std::ifstream` to read a fake, ugly HTTP request from a raw `.txt` file on his physical hard drive directly into his `HttpRequest::parse()` method to see if the internal variables populate correctly.
2. **The Malformed Chunk Attack:** Mehdi creates a text file containing fragmented chunk sizes (e.g., `Transfer-Encoding: chunked` where the hex size says `A` but the body instantly drops and only contains 3 characters). He feeds this text file to his parser. If his C++ while-loop spins infinitely trying to find the missing bytes, he fails. His logic must recognize the chunk is broken, break the loop, and return a `400 Bad Request` flag cleanly.
3. **The Memory Overflow Attack:** Mehdi hardcodes `client_max_body_size = 50`. He feeds his parser a giant 10MB text file. His parser must perfectly stop allocating memory the absolute millisecond it hits byte `51` and instantly flag `413 Payload Too Large`. If he stupidly absorbs the whole 10MB into active RAM before checking the limit variable, he fails.

### 🔗 Youssef's Testing (Config, Router, & CGI)
You own the actual web logic and application layers. Your testing requires mocking Mehdi's structural output.
1. **The Config Segfault Test:** You intentionally create a broken `webserv.conf` (e.g., missing closing brackets `}`, duplicate ports that shouldn't exist, invalid paths with spelling errors). When you boot the server, your config parser must throw a clean, safely caught C++ exception (e.g., `Error: Missing bracket on line 42`) and exit safely. If it segfaults: Grade 0.
2. **The Fake Request Router Test:** You manually hardcode a fake `HttpRequest` C++ object inside your `main.cpp`: `req.setMethod("POST"); req.setUri("/images/cat.jpg");`. You pass this fake object into your active Router class. Without the network server even running, you `std::cout` the output. Does your Router correctly map that URI path to `/var/www/uploads/cat.jpg` based on the config? Does it verify an upload is actively allowed in that specific block?
3. **The CGI Deadlock Test (The Final Boss):** You isolate Phase 4 totally alone. You write a tiny `main()` that `fork()`s the official `testers/cgi_tester` binary. You pipe 10MB of absolute garbage data physically into its `stdin`. You use `waitpid(WNOHANG)` inside a dummy loop. If your computer explicitly locks up because the Linux 64KB pipe buffer is full and your code isn't reading the CGI `stdout` incrementally, you instantly know your CGI architecture is deadlocking.

---

### 🔥 Conclusion: Your Master Testing Order of Operations
1. **Week 1-2:** Peek at the Reference Servers if your team gets completely lost on how to implement `poll()` arrays securely. Do not guess—look at how the reference code aggressively manages FDs.
2. **Week 3-4:** Build your parts natively. Do NOT use the 42 `tester` yet. Use standard `curl -v` and regular web browsers (Google Chrome Network Tab) to verify that your basic HTTP/1.1 string formatting isn't fundamentally rejected by standard, forgiving clients.
3. **Week 5 (Final Boss):** Boot up the fully integrated Monolith structure. Launch `siege` and the `testers/tester` executioner binary. Run `valgrind` over the entire server while they run in parallel. If it stays completely alive for 10 solid minutes under maximum attack without leaking a single byte of memory, you are ready for your 42 evaluation.

---

## 🧰 5. Reference Server Testing — Commands to Learn Their Behavior

Before writing your own server, run the reference servers and study their exact behavior with these commands. This is how you know what "correct" looks like.

### Compile and Run the References

```bash
# Reference 1 — zelb 2.0
cd all_references/reference_zelb_2.0_webserv_testing
make
./webserv webserv.conf              # or whatever their config is named

# Reference 2 — reference_webserv_testing
cd all_references/reference_webserv_testing
make
./webserv config/default.conf
```

### Study Their Exact HTTP Responses

```bash
# See EVERY header they send — compare against yours later
curl -v http://localhost:8080/

# See response for a static file — check Content-Type, Date, Content-Length
curl -v http://localhost:8080/index.html

# See response for a directory — check if autoindex HTML is generated
curl -v http://localhost:8080/

# Upload a file — study their 201 response format
curl -v -F "file=@/tmp/test.txt" http://localhost:8080/upload/

# Test DELETE — study their 204 response
curl -v -X DELETE http://localhost:8080/upload/test.txt

# Test a CGI script — study their envp and output format
curl -v "http://localhost:8080/cgi-bin/test.php?name=world"

# Test POST with body — study Content-Length handling
curl -v -X POST -H "Content-Type: text/plain" --data "hello world" http://localhost:8080/

# Test unknown method — study their 405 or 400 response
curl -v -X PATCH http://localhost:8080/

# Test oversized body — study their 413 response
curl -v -X POST --data "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA" http://localhost:8080/upload/

# Virtual host test — study Host header matching
curl -v --resolve mysite.local:8080:127.0.0.1 http://mysite.local:8080/

# Test a redirect — study Location header format
curl -v -L http://localhost:8080/old-path
```

### Study Their Headers in Browser F12

```
1. Run a reference server
2. Open Chrome → go to http://localhost:8080/index.html
3. Press F12 → Network tab
4. Click the request → Headers tab
5. Study:
   - Response Headers: Date, Content-Type, Content-Length, Connection, Server
   - Request Headers: Host, User-Agent, Accept, Connection
6. Compare to what NGINX sends (run NGINX on a different port)
```

---

## 🔬 6. Most Used Commands — Breakdown Per Person

### 🔗 Youssef — Config / Router / CGI (Most Curl-Heavy)

Youssef writes the most HTTP-facing code — he verifies correctness of every response.

```bash
# ── CONFIG PARSER TESTING ────────────────────────────────
./webserv config/valid_multi_server.conf       # must start cleanly
./webserv config/duplicate_port.conf           # must exit with error message
./webserv config/missing_listen.conf           # must exit with error message

# ── ROUTER / STATIC FILE TESTING ─────────────────────────
curl -v http://localhost:8080/index.html       # check status 200, Content-Type, headers
curl -v http://localhost:8080/missing.html     # must return 404 with error page
curl -v http://localhost:8080/secret/file      # must return 403 if no read perms

# ── AUTOINDEX TESTING ────────────────────────────────────
curl -v http://localhost:8080/uploads/         # must return HTML directory listing

# ── VIRTUAL HOST TESTING (eval sheet requirement) ─────────
curl -v --resolve site1.local:8080:127.0.0.1 http://site1.local:8080/
curl -v --resolve site2.local:8080:127.0.0.1 http://site2.local:8080/

# ── REDIRECT TESTING ─────────────────────────────────────
curl -v http://localhost:8080/old-url          # must see 301 + Location header
curl -v -L http://localhost:8080/old-url       # -L follows the redirect

# ── UPLOAD (POST) TESTING ────────────────────────────────
curl -v -F "file=@/tmp/test.txt" http://localhost:8080/upload/
curl -v -X POST -H "Content-Type: text/plain" --data "hello" http://localhost:8080/upload/
curl -v http://localhost:8080/upload/test.txt  # verify uploaded file is retrievable

# ── DELETE TESTING ───────────────────────────────────────
curl -v -X DELETE http://localhost:8080/upload/test.txt      # must return 204
curl -v -X DELETE http://localhost:8080/upload/test.txt      # must return 404 (already deleted)

# ── CGI TESTING ──────────────────────────────────────────
curl -v "http://localhost:8080/cgi-bin/test.php"
curl -v "http://localhost:8080/cgi-bin/test.php?name=youssef&lang=fr"
curl -v -X POST --data "input=hello" http://localhost:8080/cgi-bin/test.php
curl -v http://localhost:8080/cgi-bin/infinite_loop.php    # must 504 after 5s

# ── BODY LIMIT TESTING ───────────────────────────────────
curl -v -X POST -H "Content-Type: plain/text" \
  --data "BODY IS HERE write something shorter or longer than body limit" \
  http://localhost:8080/upload/                              # must 413 if over limit

# ── RESPONSE HEADER INSPECTION ───────────────────────────
curl -I -L http://localhost:8080/index.html    # headers only, fast check
curl -sI http://localhost:8080/ | grep -E "HTTP|Content|Date|Connection"
```

---

### 🛡️ Ayman — Sockets / poll() / Event Loop (Most Infrastructure-Heavy)

Ayman verifies connection handling, FD management, and stress resilience.

```bash
# ── BASIC CONNECTIVITY ───────────────────────────────────
telnet localhost 8080                          # raw TCP connection
# then type: GET / HTTP/1.1\r\nHost: localhost\r\n\r\n

# ── SLOW CLIENT TEST (O_NONBLOCK verification) ────────────
telnet localhost 8080
# type: G  (wait 5 seconds)
# type: E  (wait 5 seconds)
# type: T  (wait 5 seconds)
# the server must keep serving OTHER clients during this wait

# ── FD LEAK HUNT ─────────────────────────────────────────
valgrind --track-fds=yes --leak-check=full ./webserv config/default.conf
# connect/disconnect 100 times, then check valgrind output
# must show: "FILE DESCRIPTORS: X open at exit" → must be 0

# ── SOCKET STATE MONITORING ──────────────────────────────
netstat -an | grep 8080                        # see LISTEN, ESTABLISHED, TIME_WAIT states
ss -tnp | grep 8080                            # faster version (Linux)
lsof -i :8080                                  # all processes using port 8080
lsof -p $(pgrep webserv) | grep -c "IPv"      # count open sockets in your process

# ── OPEN FD COUNT MONITORING ──────────────────────────────
lsof -p $(pgrep webserv) | wc -l              # total open FDs — should stay stable under siege
watch -n 1 "lsof -p $(pgrep webserv) | wc -l" # real-time FD count monitoring

# ── MEMORY MONITORING DURING SIEGE ───────────────────────
htop                                           # watch RAM % for webserv PID
watch -n 1 "ps -o rss= -p $(pgrep webserv)"   # RSS memory in KB — must not grow infinitely

# ── FD LIMIT SETUP (IMPORTANT before siege on macOS) ──────
ulimit -n 1024                                 # raise from macOS default of 256
ulimit -n                                      # verify current limit

# ── STRESS TESTING ───────────────────────────────────────
siege -b -c 50 -t 1M http://localhost:8080/          # 50 concurrent, 1 minute benchmark
siege -b -c 100 -t 30S http://localhost:8080/index.html  # 100 concurrent, 30 seconds
# Availability must be ≥ 99.5% — if not, Ayman's poll loop has a bug

# ── ABRUPT DISCONNECT TEST ───────────────────────────────
curl http://localhost:8080/ &    # start download in background
kill %1                          # kill it mid-transfer → server must keep running

# ── MULTIPLE CONNECTIONS TEST ─────────────────────────────
for i in $(seq 1 20); do curl -s http://localhost:8080/ & done; wait
# all 20 must complete without any hanging

# ── PORT REUSE TEST ──────────────────────────────────────
./webserv config/default.conf &    # start first instance on 8080
./webserv config/default.conf      # second instance must fail: "Address already in use"

# ── RUN OFFICIAL TESTERS ──────────────────────────────────
./ubuntu_tester                               # Linux — must pass all checks
./tester http://127.0.0.1:8080               # macOS — run on school iMac
./ubuntu_cgi_tester                          # Linux CGI tester
./cgi_tester http://127.0.0.1:8080          # macOS CGI tester
```

---

### ⚙️ Mehdi — Parser (Most Telnet/Malformed-Request-Heavy)

Mehdi tests his parser's resilience against every bad input pattern the evaluator will try.

```bash
# ── BASIC PARSER VERIFICATION ────────────────────────────
curl -v -X GET http://localhost:8080/                    # basic GET
curl -v -X POST --data "name=alice" http://localhost:8080/ # basic POST
curl -v -X DELETE http://localhost:8080/test.txt         # basic DELETE

# ── MALFORMED REQUEST ATTACKS (via telnet) ────────────────
telnet localhost 8080
# Then type these exact strings (press Enter after each line, Ctrl+] to exit):

# Attack 1: Path traversal
GET /../../../etc/passwd HTTP/1.1\r\nHost: localhost\r\n\r\n

# Attack 2: URL-encoded traversal
GET /%2E%2E%2F%2E%2E%2Fetc%2Fpasswd HTTP/1.1\r\nHost: localhost\r\n\r\n

# Attack 3: Negative Content-Length
POST / HTTP/1.1\r\nContent-Length: -1\r\nHost: localhost\r\n\r\n

# Attack 4: Malformed chunked (non-hex size)
POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\nHost: localhost\r\n\r\nZZZZ\r\nhello\r\n0\r\n\r\n

# Attack 5: 500 headers
# (write a script that generates 500 headers and pipes them via telnet)

# ── BODY SIZE LIMIT TESTING ───────────────────────────────
# Set client_max_body_size 10; in config (10 bytes)
curl -v -X POST -H "Content-Type: plain/text" \
  --data "MORE THAN TEN BYTES" http://localhost:8080/upload/     # must 413

curl -v -X POST -H "Content-Type: plain/text" \
  --data "short" http://localhost:8080/upload/                   # must 200/201

# ── CHUNKED ENCODING TESTING ──────────────────────────────
# Send a valid chunked request
printf "POST / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n" | nc localhost 8080

# ── CONTENT-LENGTH MISMATCH ───────────────────────────────
# Content-Length claims 5 bytes but sends more — parser must read only 5
printf "POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nhello EXTRA GARBAGE" | nc localhost 8080

# ── ERROR CODE VERIFICATION (browser F12) ─────────────────
# Send each attack, open F12 → Network tab → verify Status Code:
# Path traversal  → 400 Bad Request
# Negative C-L    → 400 Bad Request
# Oversized body  → 413 Payload Too Large
# Unknown method  → 400 or 501 Not Implemented
# Missing Host    → 400 Bad Request (HTTP/1.1 requires Host)
```

---

## ⚡ 7. Quick Command Aliases — Add to Your Shell Config

These aliases save time during daily testing. Add them to your `~/.zshrc` or `~/.bashrc`:

### curl Aliases

```bash
# Basic Aliases
alias c='curl'                              # Quick curl shorthand
alias cdwn='curl -L -C - -O'              # Resumable download
alias chead='curl -I -L'                   # Fetch headers only (fast check)
alias cverb='curl -v -L'                   # Verbose debugging — see full exchange

# API Testing Functions
cgetjson() { curl -s -H "Accept: application/json" "$1" | jq .; }  # GET JSON pretty-print
cpost()    { curl -s -X POST -H "Content-Type: application/json" -d "$2" "$1"; }
cput()     { curl -s -X PUT  -H "Content-Type: application/json" -d "$2" "$1"; }
cdel()     { curl -s -X DELETE "$1"; }     # DELETE request

# Advanced Network — Most useful for Youssef
cresolve() { curl -v --resolve "$1:$2" "$3"; }        # DNS override: cresolve site.local 8080 http://site.local:8080/
chost()    { curl -v -H "Host: $1" "$2"; }            # Override Host header
cauth()    { curl -v -u "$1:$2" "$3"; }               # Basic auth test

# Webserv-specific shortcuts
alias ctest='curl -v http://localhost:8080/'           # Fast local test
alias ctest_cgi='curl -v http://localhost:8080/cgi-bin/test.php'
alias ctest_upload='curl -v -F "file=@/tmp/test.txt" http://localhost:8080/upload/'
alias ctest_delete='curl -v -X DELETE http://localhost:8080/upload/test.txt'
```

### jq Aliases (JSON Response Debugging)

```bash
alias jqp='jq .'                            # Pretty print JSON
alias jqk='jq keys'                         # List all keys
alias jql='jq length'                        # Count items

jval()   { jq -r ".$1"; }                   # Extract single value: curl ... | jval status
jfield() { jq -r ".[] | .$1"; }            # Extract field from array
jfields(){ jq -r ".[] | {$*}"; }           # Extract multiple fields as table
jfind()  {
  if [ "$3" = "-c" ]; then
    jq --arg k "$1" --arg v "$2" '.[] | select(.[$k] | contains($v))'
  else
    jq --arg k "$1" --arg v "$2" '.[] | select(.[$k] == $v)'
  fi
}
```

### Network Utility Aliases

```bash
# Your current IP — useful for testing from another machine
alias myip='curl -s ifconfig.me'

# Quick local HTTP server on any port — useful for serving test files to your webserv
serve() {
    local port="${1:-8000}"
    echo "Starting HTTP server on port $port"
    echo "Serving: $(pwd)"
    echo "Access at: http://localhost:$port"
    echo "Press Ctrl+C to stop"
    if command -v python3 &>/dev/null; then
        python3 -m http.server "$port"
    elif command -v python &>/dev/null; then
        python -m SimpleHTTPServer "$port"
    elif command -v php &>/dev/null; then
        php -S "localhost:$port"
    else
        echo "Error: No server found (install python3)"
        return 1
    fi
}

# Socket monitoring
alias ports='ss -tnlp'                                # All listening ports (Linux)
alias fds='lsof -p $(pgrep webserv) | wc -l'        # Count open FDs in webserv
alias watchfds='watch -n 1 "lsof -p \$(pgrep webserv) | wc -l"'  # Real-time FD monitor
alias memwatch='watch -n 1 "ps -o rss= -p \$(pgrep webserv)"'     # Real-time RAM in KB
```

---

## 🏆 8. Command Usage by Person — Quick Reference

| Command | Youssef | Ayman | Mehdi | Purpose |
|---|:---:|:---:|:---:|---|
| `curl -v URL` | ✅ Primary | ✅ Basic | ✅ Basic | Full request/response debugging |
| `chead URL` | ✅ Daily | ✅ Basic | ✅ Basic | Quick header check |
| `cverb URL` | ✅ Daily | — | — | Verbose CGI/router debug |
| `cresolve domain ip URL` | ✅ Primary | — | — | Virtual host testing |
| `chost header URL` | ✅ Primary | — | — | Host header override |
| `cdel URL` | ✅ Primary | — | — | DELETE executor testing |
| `cpost URL data` | ✅ Primary | — | ✅ Primary | POST / body testing |
| `telnet localhost 8080` | — | ✅ Primary | ✅ Primary | Raw TCP / malformed requests |
| `nc localhost 8080` | — | ✅ Basic | ✅ Primary | Netcat for custom payloads |
| `valgrind --track-fds=yes` | — | ✅ Primary | — | FD leak detection (Linux) |
| `leaks --atExit --` | — | ✅ Primary | — | FD/mem leak detection (macOS) |
| `siege -b -c 50` | — | ✅ Primary | — | Stress test poll loop |
| `netstat -an \| grep 8080` | — | ✅ Primary | — | Socket state monitoring |
| `ss -tnp` | — | ✅ Primary | — | Linux socket monitoring |
| `lsof -i :8080` | — | ✅ Primary | — | Who owns port 8080 |
| `watchfds` (alias) | — | ✅ Primary | — | Real-time FD count |
| `memwatch` (alias) | — | ✅ Primary | — | Real-time RAM monitoring |
| `htop` | — | ✅ Primary | — | Process + memory overview |
| `ulimit -n 1024` | — | ✅ Must-run | — | Raise FD limit before siege |
| `ubuntu_tester` | ✅ Run | ✅ Run | ✅ Run | Official Linux tester |
| `mac_tester` | ✅ Run | ✅ Run | ✅ Run | Official macOS tester |
| `cgi_tester` | ✅ Primary | — | — | CGI pipe/envp tester |
| Browser F12 Network | ✅ Primary | ✅ Basic | ✅ Primary | Visual header inspection |
| `jqp` / `jval` | ✅ Basic | — | ✅ Basic | Parse JSON responses |
| `myip` (alias) | — | ✅ Basic | — | External IP for multi-machine tests |
| `serve 8000` (alias) | ✅ Basic | ✅ Basic | ✅ Basic | Quick local file server |

---

## 🔍 9. Deep Debugging Tools — What to Use When curl Isn't Enough

These are the tools that reveal what is actually happening at the system level. Use them when you have a bug you cannot reproduce with curl alone.

### `strace` — Watch Every System Call (Linux only)

When poll() silently doesn't fire, or a recv() hangs, or a file descriptor mysteriously closes — `strace` shows you exactly which syscall is blocking and on which FD.

```bash
# Attach to running webserv and trace all system calls
strace -f -e trace=network,read,write,poll,select ./webserv config/default.conf

# Filter to only poll() calls — see what FDs it's watching and what fires
strace -f -e trace=poll ./webserv config/default.conf

# Attach to a running process by PID (without restarting)
strace -f -p $(pgrep webserv)

# Most useful: trace with timestamps
strace -f -tt -e trace=network,poll ./webserv config/default.conf
```

**Who uses it:** Ayman (poll() debugging), Youssef (CGI fork/pipe tracing).

**macOS equivalent:** `dtruss` (requires SIP disabled) or use `lldb` instead.

---

### `tcpdump` — See Exact Bytes on the Wire

When chunked encoding breaks, when headers are malformed, or when you need to see EXACTLY what bytes your server sends — this is the tool. No guessing.

```bash
# Capture all traffic on localhost port 8080, show ASCII
tcpdump -i lo -A -s 0 port 8080

# On macOS (loopback interface is lo0)
tcpdump -i lo0 -A -s 0 port 8080

# Save capture to file, open with Wireshark for visual inspection
tcpdump -i lo -w /tmp/webserv_capture.pcap port 8080
wireshark /tmp/webserv_capture.pcap  # if Wireshark is installed

# Watch only HTTP requests (GET/POST lines)
tcpdump -i lo -A -s 0 port 8080 | grep -E "^(GET|POST|DELETE|HTTP)"
```

**Who uses it:** Mehdi (verify chunked encoding bytes), Ayman (verify partial send bytes), Youssef (verify CGI response format).

---

### `diff` — Compare Your Server Against the Reference

Section 1 says "compare against reference servers." This is the exact command to do it.

```bash
# Step 1: Start the reference server on port 9090
cd all_references/reference_zelb_2.0_webserv_testing && ./webserv config.conf
# (assuming it binds to 9090 or adjust its config)

# Step 2: Start YOUR server on port 8080

# Step 3: Capture both responses and diff them
diff <(curl -s -v http://localhost:8080/index.html 2>&1) \
     <(curl -s -v http://localhost:9090/index.html 2>&1)

# Check only response headers (not the body, which may differ)
diff <(curl -sI http://localhost:8080/index.html) \
     <(curl -sI http://localhost:9090/index.html)

# Check a CGI response
diff <(curl -s http://localhost:8080/cgi-bin/test.php) \
     <(curl -s http://localhost:9090/cgi-bin/test.php)

# Automate: compare all test routes at once
for path in "/" "/index.html" "/missing.html" "/cgi-bin/test.php"; do
    echo "=== $path ==="
    diff <(curl -sI "http://localhost:8080$path") \
         <(curl -sI "http://localhost:9090$path")
done
```

**Who uses it:** All three. Run this every time you finish a feature. Zero diff in headers = you match the reference.

---

### `printf | nc` — The Precise Malformed Request Tool

More powerful than telnet because you control exact bytes including `\r\n`. Use this for scripted attack batteries. Mehdi should build his entire attack test suite using `printf | nc`.

```bash
# Basic GET
printf "GET / HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n" | nc localhost 8080

# POST with body
printf "POST /upload/ HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello" | nc localhost 8080

# Attack: path traversal
printf "GET /../../../etc/passwd HTTP/1.1\r\nHost: localhost\r\n\r\n" | nc localhost 8080

# Attack: URL-encoded traversal
printf "GET /%2E%2E%2Fetc%2Fpasswd HTTP/1.1\r\nHost: localhost\r\n\r\n" | nc localhost 8080

# Attack: negative Content-Length
printf "POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: -1\r\n\r\n" | nc localhost 8080

# Attack: valid chunked
printf "POST / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n\r\n" | nc localhost 8080

# Attack: malformed chunked (non-hex size)
printf "POST / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\nZZZZ\r\nhello\r\n0\r\n\r\n" | nc localhost 8080

# Attack: Content-Length says 5 but body has 50 bytes
printf "POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nhelloEXTRAGARBAGEPADDINGTHATSHOULDBEIGNORED" | nc localhost 8080

# Missing Host header (HTTP/1.1 requires it — must return 400)
printf "GET / HTTP/1.1\r\n\r\n" | nc localhost 8080

# HTTP/1.0 request (no Host header — valid for 1.0)
printf "GET / HTTP/1.0\r\n\r\n" | nc localhost 8080
```

**Who uses it:** Mehdi (primary — malformed request battery), Ayman (raw disconnect testing).

---

### Cookie / Session Testing

The subject requires cookie support. The evaluator tests it. These are the exact commands.

```bash
# Send a cookie with a request (Youssef's session validation)
curl -v -H "Cookie: session_id=abc123" http://localhost:8080/protected/

# Alternative syntax
curl -v -b "session_id=abc123" http://localhost:8080/protected/

# Save cookies to a file (server sets them via Set-Cookie header)
curl -v -c /tmp/cookies.txt http://localhost:8080/login

# Reuse saved cookies on next request (authenticated access)
curl -v -b /tmp/cookies.txt http://localhost:8080/dashboard/

# Send multiple cookies at once
curl -v -H "Cookie: session_id=abc123; user=alice; theme=dark" http://localhost:8080/

# Test that a protected route returns 401 with no cookie
curl -v http://localhost:8080/protected/

# Test that the same route returns 200 with a valid cookie
curl -v -b "session_id=valid_session_id_here" http://localhost:8080/protected/
```

**Who uses it:** Youssef (session/route validation), evaluator (will test this during eval).

---

### Keep-Alive vs Connection: Close Testing

Ayman's keep-alive logic has no test commands in the playbook. These cover it.

```bash
# HTTP/1.1 default = keep-alive — server must keep connection open
curl -v --http1.1 http://localhost:8080/index.html

# Explicitly request keep-alive
curl -v -H "Connection: keep-alive" http://localhost:8080/

# Explicitly request close — server must close after response
curl -v -H "Connection: close" http://localhost:8080/

# HTTP/1.0 default = close — server must close after response
curl -v --http1.0 http://localhost:8080/

# HTTP/1.0 with keep-alive override (rare but valid)
curl -v --http1.0 -H "Connection: keep-alive" http://localhost:8080/

# Verify keep-alive works with multiple requests on same connection
curl -v --http1.1 -H "Connection: keep-alive" \
  http://localhost:8080/index.html \
  http://localhost:8080/style.css \
  http://localhost:8080/logo.png
# All 3 requests must complete on the same TCP connection — watch "Re-using connection" in curl output

# Verify server closes cleanly after Connection: close
curl -v -H "Connection: close" http://localhost:8080/
# Response must include: Connection: close header
# TCP must show FIN after the response (visible in tcpdump)
```

**Who uses it:** Ayman (verify keep-alive state machine), Mehdi (verify Connection header parsing).

---

### `curl --http1.0` — HTTP Version Testing

Mehdi's parser sets different `Connection` defaults based on HTTP version. Test both explicitly.

```bash
# HTTP/1.0 request — Mehdi must default to Connection: close
curl -v --http1.0 http://localhost:8080/

# HTTP/1.1 request — Mehdi must default to Connection: keep-alive
curl -v --http1.1 http://localhost:8080/

# Verify the server sends the correct Content-Length on HTTP/1.0
curl -sI --http1.0 http://localhost:8080/index.html | grep -i "content-length"

# HTTP/1.0 has no Transfer-Encoding: chunked — server must NOT chunk on 1.0
curl -v --http1.0 http://localhost:8080/large_file.html
# Response must have Content-Length, NOT Transfer-Encoding: chunked
```

---

### `ab` — Apache Benchmark (Siege Alternative, Pre-installed)

`ab` is pre-installed on most Linux/macOS machines. Use it if `siege` is not available.

```bash
# Check if available
which ab

# 1000 requests, 50 concurrent — equivalent to siege
ab -n 1000 -c 50 http://localhost:8080/

# 10000 requests, 100 concurrent — heavy stress
ab -n 10000 -c 100 http://localhost:8080/index.html

# With keep-alive (HTTP/1.1 mode)
ab -n 1000 -c 50 -k http://localhost:8080/

# POST test
ab -n 500 -c 20 -p /tmp/post_body.txt -T "text/plain" http://localhost:8080/upload/

# Read the output:
# - "Requests per second" → throughput
# - "Failed requests" → must be 0
# - "Non-2xx responses" → must be 0
# - "Transfer rate" → sanity check
```

---

## 📊 10. Pre-Evaluation Final Checklist

Run this exact sequence the day before evaluation. If all pass, you are ready.

```bash
# === PLATFORM SAFETY ===
grep -rn "kqueue\|epoll\|accept4\|MSG_NOSIGNAL" src/  # must be ZERO
grep -rn "poll\|select" src/ | wc -l                  # must be exactly 1
grep -rn "errno" src/*.cpp                             # must be ZERO after recv/send

# === COMPILATION ===
make fclean && make                                    # clean build — zero warnings

# === BASIC SMOKE TEST ===
./webserv config/default.conf &
curl -v http://localhost:8080/index.html               # must return 200
curl -v http://localhost:8080/missing.html             # must return 404
curl -v -X DELETE http://localhost:8080/upload/x.txt  # must return 404 (file missing)
curl -v -F "file=@/tmp/test.txt" http://localhost:8080/upload/  # must return 201
curl -v http://localhost:8080/upload/test.txt          # must return 200 (just uploaded)
curl -v -X DELETE http://localhost:8080/upload/test.txt # must return 204
curl -v http://localhost:8080/cgi-bin/test.php         # must return 200 with CGI output

# === DIFF AGAINST REFERENCE ===
# Run reference on port 9090, compare key responses

# === KEEP-ALIVE ===
curl -v --http1.1 http://localhost:8080/index.html http://localhost:8080/style.css
# must say "Re-using connection"

# === FD LEAK CHECK ===
valgrind --track-fds=yes --leak-check=full ./webserv config/default.conf &
siege -b -c 20 -t 30S http://localhost:8080/
# after siege: check valgrind output → ZERO open FDs, ZERO leaked bytes

# === STRESS TEST ===
siege -b -c 50 -t 1M http://localhost:8080/
# Availability must be ≥ 99.5%

# === OFFICIAL TESTERS ===
./ubuntu_tester                                        # must pass ALL checks
./ubuntu_cgi_tester                                   # must pass ALL checks

# === ON SCHOOL IMAC (before push) ===
make fclean && make                                    # compile with Apple Clang
./tester http://127.0.0.1:8080                        # must pass
./cgi_tester http://127.0.0.1:8080                   # must pass
```
