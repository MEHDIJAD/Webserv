*This project has been created as part of the 42 curriculum by eel-garo, Ayman and Youssef.*

# Webserv

**An HTTP/1.1 web server written from scratch in C++98: one thread, one `epoll` loop, no HTTP libraries. It reads an NGINX-style config, serves static sites, uploads and deletes files, runs PHP and Python CGI, and stays up under load.**

```text
$ ./webserv config/eval_default.conf
$ curl -i http://127.0.0.1:8080/
HTTP/1.1 200 OK
Server: webserv/1.0
Content-Length: 14779
Connection: keep-alive
```

**Contents:** [What it does](#what-it-does) · [How it works](#how-it-works) · [Run it](#run-it) · [Test it](#test-it) · [Configuration](#configuration) · [Team](#team) · [What I learned](#what-i-learned) · [Learning notes](#learning-notes)

## What it does

- **Non-blocking I/O:** a single `epoll_wait()` drives every socket: listening sockets, clients and CGI pipes, for reading and writing.
- **NGINX-style config:** several `server` blocks, several ports, virtual hosts (`server_name`), `location` blocks with longest-prefix matching, custom error pages, body-size limits, redirects, method whitelists, autoindex.
- **Hand-written HTTP parser:** headers, `Content-Length` and `chunked` bodies, percent-decoding, path-traversal protection, duplicate `Host` rejected (RFC 7230 §5.4).
- **GET / POST / DELETE:** static files, file uploads, directory listing, deletes.
- **CGI:** PHP and Python through `fork` / `pipe` / `execve`, with a full environment (`QUERY_STRING`, `CONTENT_LENGTH`, `HTTP_*`), the right working directory and a 5-second timeout.
- **Correct status codes** and default or custom error pages.
- **Bonus:** cookies and sessions (`cgi-bin/session.php`), several CGI interpreters.

## How it works

```mermaid
flowchart LR
    C["💻 Client<br/>browser · curl · siege"] -->|TCP| E["🔁 Server<br/>one epoll loop"]
    E -->|raw bytes| P["🧩 HttpParser<br/>headers · chunked · limits"]
    P -->|HttpRequest| R["🧭 Router<br/>host + longest prefix"]
    R -->|RouterDirective| X["⚙️ Executor<br/>file · upload · delete"]
    X -->|.php / .py| G["🐍 CGI<br/>fork · pipe · execve"]
    G -->|pipe fd| E
    X --> B["📦 ResponseBuilder<br/>status · headers · body"]
    B -->|HttpResponse| E
    E -->|send| C
    F["📄 ConfigParser<br/>runs once at start"] -.->|ServerConfig| E
    F -.->|LocationBlock| R

    classDef net fill:#1E3A5F,stroke:#5B8CFF,color:#ffffff
    classDef mine fill:#C2501A,stroke:#FFB088,color:#ffffff
    classDef logic fill:#123D2E,stroke:#34D399,color:#ffffff
    class C,E net
    class P,F,X mine
    class R,G,B logic
```

Each client is a small state machine: `READING_HEADERS → READING_BODY → EXECUTING_CGI → WRITING_RESPONSE → DONE`. On `DONE` the connection is kept alive or closed. The modules only talk through the shared structs in `include/WebservContracts.hpp`.

## Run it

Linux only (`epoll`), tested on Ubuntu 22.04. Needs a C++98 compiler, and `php-cgi` and `python3` in `/usr/bin` for CGI.

```bash
make                                 # builds ./webserv  (-Wall -Wextra -Werror -std=c++98)
./webserv config/eval_default.conf   # then open http://localhost:8080/
```

On macOS, run it in a Linux container:

```bash
docker run --rm -it -p 8080:8080 -v "$PWD":/src gcc:12 bash -c "cd /src && make && ./webserv config/eval_default.conf"
```

## Test it

```bash
./webserv config/eval_default.conf &
python3 tests/test_basic.py                    # automated checks
bash scripts/run_tests.sh                      # shell test suite
siege -b -c 50 -t 30S http://localhost:8080/   # stress: availability should stay at 99.5% or more
valgrind --leak-check=full --track-fds=yes ./webserv config/eval_default.conf
```

`TESTING.md` and `MANUAL_TESTING.md` list every manual scenario: CGI, chunked bodies, virtual hosts, redirects, autoindex, error pages, siege. The 42 `tester` and `cgi_tester` binaries are not in the repo; download them from the subject page into `tests/`.

## Configuration

```nginx
server {
    listen               8080;
    server_name          localhost;
    client_max_body_size 10m;
    root                 ./www/site1;
    error_page 404       ./www/errors/404.html;

    location / {
        methods   GET;
        index     index.html;
    }
    location /browse/ {
        methods   GET;
        autoindex on;
    }
    location /upload/ {
        methods      POST DELETE;
        upload_store ./www/upload;
    }
    location /cgi-bin/ {
        methods    GET POST;
        root       ./cgi-bin;
        cgi_ext    .php;
        cgi_binary /usr/bin/php-cgi;
    }
}
```

More examples, including broken ones that must be rejected, are in `config/`.

## Team

| Part | Owner |
|---|---|
| **ConfigParser, HttpParser, Executor, CGI environment** | **El Mehdi El Garouaz** (`eel-garo`) |
| Router, CGI lifecycle, ResponseBuilder | Youssef |
| Server and `epoll` event loop | Ayman |

## What I learned

- How a request really travels: TCP connection, bytes in a buffer, a parsed request, a route, a response.
- Why a server must never block: one slow client cannot freeze the others, so every read and write goes through `epoll`.
- Reading RFCs (7230, 7231, 3875) and turning each rule into code. Every rule in `HttpParser.cpp` cites its RFC section.
- Parsing untrusted input safely: size limits, chunked decoding, path traversal, malformed requests answered with the right 4xx.
- Processes and file descriptors: `fork`, `pipe`, `dup2`, `execve`, timeouts and cleanup without leaks.
- Working as a team through a shared contract (`WebservContracts.hpp`).

## Learning notes

Everything I wrote while learning is in [`docs/`](docs/):

- [`docs/learning/`](docs/learning/): interactive HTML guides (HTTP, TCP, epoll, routing, CGI, cookies), the NGINX sandbox, socket and epoll sandboxes, and a router sandbox.
- [`docs/eval-prep/`](docs/eval-prep/): my evaluation notes, RFC links and annotated parsers.

## Resources

- [RFC 7230](https://datatracker.ietf.org/doc/html/rfc7230) and [RFC 7231](https://datatracker.ietf.org/doc/html/rfc7231), HTTP/1.1 · [RFC 9110](https://datatracker.ietf.org/doc/html/rfc9110), HTTP semantics · [RFC 3875](https://datatracker.ietf.org/doc/html/rfc3875), CGI
- [`man 7 epoll`](https://man7.org/linux/man-pages/man7/epoll.7.html) · [The C10K problem](http://www.kegel.com/c10k.html) · [NGINX core module docs](https://nginx.org/en/docs/http/ngx_http_core_module.html)

### How AI was used

AI (Claude) helped explain HTTP, RFC rules, `epoll` and CGI in plain language, narrow down bugs (checked with `valgrind`), shape test scripts and structure documentation. The core server logic (event loop, parsers, router, executor) was designed and written by the team, so every line can be explained and defended at evaluation.
