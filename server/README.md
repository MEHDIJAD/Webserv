*This project has been created as part of the 42 curriculum by eel-garo, <ayman-login>, <youssef-login>.*

# Webserv

> "This is when you finally understand why URLs start with HTTP"

## Description

**Webserv** is a fully custom HTTP/1.1 server written from scratch in **C++98**. No external
HTTP libraries, no Boost — just sockets, `epoll`, and a hand-rolled request/response pipeline.

The goal of the project is to understand, at a low level, how a production web server like
NGINX actually works: parsing an `nginx`-style configuration file, accepting and managing
many simultaneous client connections without blocking, parsing raw HTTP requests byte by
byte, routing them to the correct handler, executing CGI scripts (PHP, Python), and
assembling spec-compliant HTTP responses — all inside a **single-threaded, non-blocking
event loop**.

The server can be tested with a real web browser, `curl`, or stress-testing tools such as
`siege`, and is expected to behave correctly and remain available under load, exactly like
a real-world server.

### Key features

- Single-threaded event loop built on **`epoll`** (`epoll_create`, `epoll_ctl`, `epoll_wait`)
  — exactly **one** `epoll_wait()` call drives all I/O (listening sockets, clients, and CGI
  pipes), watching for both readability and writability simultaneously.
- `nginx`-style **configuration file** parsing: multiple `server` blocks, multiple
  `listen`/`server_name` (virtual hosting), `location` blocks with longest-prefix matching,
  custom error pages, body-size limits, redirections, method whitelists, autoindex, etc.
- Hand-written **HTTP/1.1 parser** (headers, chunked transfer-encoding, content-length
  bodies, percent-decoding, path-traversal protection).
- **GET / POST / DELETE** support, static file serving, file uploads, and directory listing.
- **CGI execution** (PHP and Python) via `fork`/`pipe`/`execve`, with a 5-second timeout,
  correct working directory (`chdir`), and a fully built environment (`HTTP_*`,
  `QUERY_STRING`, `CONTENT_LENGTH`, etc.).
- Accurate HTTP status codes and default/custom error pages.
- **Bonus:** cookies & session management (see `cgi-bin/session.php`), and support for
  multiple CGI interpreters (PHP + Python).

## Instructions

### Requirements

- Linux (the project targets Ubuntu 22.04 — `epoll` is Linux-only; behaviour and build
  will differ on macOS).
- A C++98-capable compiler (`c++`/`g++`/`clang++`).
- `php-cgi` at `/usr/bin/php-cgi` and `python3` at `/usr/bin/python3` for CGI tests.

### Compilation

```bash
make            # builds the `webserv` binary (-Wall -Wextra -Werror -std=c++98)
make re         # clean rebuild
make clean      # remove object files
make fclean     # remove object files and the binary
```

### Running

```bash
./webserv [configuration file]
```

If no configuration file is given, the server falls back to a default path. Example:

```bash
./webserv config/eval_default.conf
```

The server then listens on every `host:port` declared in the configuration file. Open
your browser at `http://localhost:8080/` (or whichever port you configured), or test it
directly:

```bash
curl -v http://localhost:8080/
```

### Testing

```bash
# Start the server in the background, then run the automated test suite
./webserv config/eval_default.conf &
python3 tests/test_basic.py
pkill webserv

# Shell-based test suites
bash scripts/run_tests.sh
bash scripts/test_all.sh

# Stress test (requires siege) — expect availability >= 99.5%
siege -b -c 50 -t 30S http://localhost:8080/

# Memory / file-descriptor leak check
valgrind --leak-check=full --track-fds=yes ./webserv config/eval_default.conf
```

See `TESTING.md` and `MANUAL_TESTING.md` for the full list of manual test scenarios
(CGI, chunked encoding, virtual hosting, redirects, autoindex, error pages, siege, etc.).

### Configuration file

The configuration format is inspired by NGINX's `server` blocks. From it you can:

- declare one or several `listen <host:port>` / `server_name` pairs (virtual hosting),
- set custom `error_page` mappings and `client_max_body_size`,
- declare `location` blocks defining: allowed `methods`, `root`, `index`, `autoindex`,
  `return` (redirections), `upload_store`, and `cgi_ext`/`cgi_binary` mappings.

Example configuration files used for evaluation live in `config/`.

## Resources

### Classic references

- [RFC 7230](https://datatracker.ietf.org/doc/html/rfc7230) — HTTP/1.1: Message Syntax and Routing
- [RFC 7231](https://datatracker.ietf.org/doc/html/rfc7231) — HTTP/1.1: Semantics and Content
- [RFC 9110](https://datatracker.ietf.org/doc/html/rfc9110) — HTTP Semantics (modern consolidation)
- [MDN — HTTP overview](https://developer.mozilla.org/en-US/docs/Web/HTTP/Overview)
- [The C10K problem](http://www.kegel.com/c10k.html) — non-blocking I/O & event-loop design
- [`man epoll`](https://man7.org/linux/man-pages/man7/epoll.7.html) — Linux epoll(7)
- [NGINX `server`/`location` configuration documentation](https://nginx.org/en/docs/http/ngx_http_core_module.html)
- [CGI specification — RFC 3875](https://datatracker.ietf.org/doc/html/rfc3875)
- Hands-on comparison testing against a local **NGINX** instance and `telnet`, as
  recommended by the subject.

### How AI was used

AI assistance (Claude/Claude Code) was used selectively, always reviewed and understood
by the team before being kept:

- **Learning support**: explaining HTTP/RFC concepts, the `epoll` event-loop model, and
  CGI/environment-variable mechanics in plain language before writing any code.
- **Debugging help**: narrowing down causes of hangs, partial reads/writes, and memory
  leaks (cross-checked with `valgrind` output).
- **Documentation**: drafting/structuring notes, this README, and internal team
  documentation (e.g. `MEHDI/`, architecture notes) — content was reviewed and corrected
  by the team afterwards.
- **Test-script scaffolding**: helping shape `tests/` and `scripts/` test scenarios, which
  were then run, inspected, and adapted by hand.

AI was **not** used to generate the core server logic (the `epoll` loop, the HTTP parser,
the router, or the CGI executor) — those were designed and written by the team so that
every line can be explained and defended during evaluation, per the project's AI guidelines.

## Project structure

```
server/
├── Makefile
├── main.cpp
├── config/        # sample & evaluation configuration files
├── include/       # shared headers, contracts (WebservContracts.hpp), C++98 utilities
├── src/
│   ├── config/    # ConfigParser    — config file → ServerConfig/LocationBlock
│   ├── parser/    # HttpParser      — raw bytes → HttpRequest
│   ├── router/    # Router          — request → RouterDirective (longest-prefix match)
│   ├── executor/  # Executor        — serves files, uploads, deletes, runs CGI
│   ├── cgi/       # CGI             — envp builder, output parser
│   ├── response/  # ResponseBuilder — HttpResponse → wire bytes
│   └── server/    # Server          — epoll event loop, client/CGI fd lifecycle
├── cgi-bin/       # sample CGI scripts (PHP, Python)
├── www/           # static website served by default
├── tests/         # Python automated tests
└── scripts/       # shell-based test suites
```

## Team

| Role | Owner |
|---|---|
| Configuration parsing, HTTP parsing, executor, CGI envp | Mehdi (`eel-garo`) |
| Router, CGI lifecycle, response builder | Youssef |
| Server / `epoll` event loop | Ayman |
