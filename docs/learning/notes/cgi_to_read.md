Let me read every relevant file before saying anything.

Viewed Router.cpp:1-115
Viewed Executor.cpp:230-406
Viewed CGI.cpp:1-150
Viewed Server.cpp:550-650

Now I have the full picture from actual code. Here is the correct, complete CGI flow:

---

## **Complete CGI Flow — From Bytes to Browser**

### **Router Decision Order (Router.cpp lines 14–114)**

```
1. Path traversal check (../) → 400
2. matchLocation()            → 404 if no location matches
3. checkMethod()              → 405 if method not allowed
4. redirect_code != 0         → REDIRECT
5. POST + upload_store set    → UPLOAD_FILE  ← upload wins before CGI!
6. URI ends with .php/.py     → RUN_CGI      ← CGI check (any method GET/POST)
7. access(F_OK)               → 404 if file missing
8. access(R_OK)               → 403 if not readable
9. stat() is directory        → SERVE_AUTOINDEX or index file
10. stat() is regular file:
    - DELETE method           → DELETE_FILE
    - GET/POST                → SERVE_STATIC
```

> **Key facts:**
>
> - Upload (step 5) is checked **before** CGI (step 6) — so `POST /upload/file.php` goes to upload, not CGI
> - CGI (step 6) fires for **both GET and POST** — the method doesn't matter here
> - DELETE on a `.php` file in a non-CGI location goes to `DELETE_FILE`
> - DELETE on a `.php` file **in a CGI location** hits step 6 first → `RUN_CGI` — **but** step 3 blocks DELETE since your config says `methods GET POST` only → **405 before reaching step 6**

---

### **runCgi() — Executor.cpp lines 231–367**

#### **Step A: Guard**

```cpp
if (d.cgi_binary.empty())
    → buildCgiError(500)  // config missing cgi_binary directive
```

#### **Step B: Temp file for stdin**

```
file: /tmp/webserv/cgi_in_<timestamp>_<pid>
```

- **GET**: `req.body` is empty → file created but **empty** → child gets instant EOF on stdin
- **POST**: `req.body` has data → written to file → child reads from it via stdin

Why a file and not a pipe? A pipe has a **64KB kernel buffer**. A 100MB POST body would block the parent for seconds. A file has no limit and the write is immediate.

The `{ }` scope block ensures `in_fd` is **closed before `fork()`** — the child never inherits the write-end.

#### **Step C: Validate the binary**

```cpp
realpath(cgi_binary) → resolves symlinks
access(X_OK)         → must be executable
```

If not → `unlink(temp_file)` + `buildCgiError(500)`.

#### **Step D: Create stdout pipe**

```
pipe_out[0] ← parent reads (epoll watches)
pipe_out[1] ← child writes PHP output
```

#### **Step E: Build envp (CGI.cpp lines 11–76)**

| Env Var           | GET                 | POST                                |
| ----------------- | ------------------- | ----------------------------------- |
| `REQUEST_METHOD`  | `GET`               | `POST`                              |
| `QUERY_STRING`    | `name=youssef`      | empty (usually)                     |
| `CONTENT_LENGTH`  | `0`                 | actual body size                    |
| `CONTENT_TYPE`    | not set             | `application/x-www-form-urlencoded` |
| `SCRIPT_FILENAME` | full path to `.php` | same                                |
| `HTTP_*`          | all request headers | same                                |

All request headers → converted to `HTTP_HEADER_NAME` format (dashes→underscores, uppercase).

#### **Step F: fork()**

**CHILD:**

```
stdin  ← dup2(temp_file, STDIN)
           GET:  empty file → EOF immediately
           POST: body bytes → PHP reads them
stdout ← dup2(pipe_out[1], STDOUT)
close pipe_out[0]  ← child never reads its own output
chdir(script_dir)  ← so PHP relative includes work
execve("/usr/bin/php-cgi", ["php-cgi", "hello.php"], envp)
exit(1)  ← only reached if execve fails
```

**PARENT:**

```
freeEnvp(envp)
close(pipe_out[1])     ← parent never writes to child's stdout
fcntl(pipe_out[0], F_SETFL, O_NONBLOCK)  ← epoll requires non-blocking
client.cgi_pid       = pid
client.cgi_stdout_fd = pipe_out[0]
client.cgi_start     = time(NULL)   ← for timeout tracking
client.cgi_in_path   = in_path      ← for cleanup later
client.state         = EXECUTING_CGI
client.recv_buffer.clear()          ← reused for CGI output accumulation
return  ← immediately back to epoll loop
```

---

### **handleCgiRead() — Server.cpp lines 550–626**

`epoll_wait()` fires `EPOLLIN` on `pipe_out[0]` when PHP writes output.

```
n = read(pipe_out[0], buf, BUFFER_SIZE)

if n > 0:
    client.recv_buffer += buf
    return  ← wait for more (large outputs come in chunks)

if n == 0 (EOF) or n < 0 (error):
    PHP is done. Clean up:
    epoll_ctl(DEL, pipe_fd)
    close(pipe_fd)
    waitpid(cgi_pid)      ← reap child, no zombie
    unlink(cgi_in_path)   ← delete temp file
```

**Build response:**

```
cgi_error = (n < 0) OR (buffer empty) OR (exit code != 0) OR (killed by signal)

if cgi_error → builder.buildError(502, cfg)   ← Bad Gateway, custom page
else         → CGI::parseCgiOutput(recv_buffer)
```

---

### **parseCgiOutput() — CGI.cpp lines 87–149**

PHP output looks like:

```
Status: 200 OK\r\n
Content-Type: text/html\r\n
\r\n
<html>...body...</html>
```

Split on `\r\n\r\n` (or `\n\n` as fallback):

- Everything before → parse as headers
- `Status:` header → sets `r.status_code` and `r.status_text`
- All other headers → stored in `r.headers` (lowercase keys)
- Everything after → `r.body`

If PHP sends no headers at all → entire output goes to `r.body`, status defaults to `200 OK`.

---

### **checkCgiTimeouts() — Server.cpp lines 633+**

Called **every epoll loop iteration** (1-second timeout on `epoll_wait`).

```
for each client where cgi_pid != 0:
    if time(NULL) - cgi_start > CGI_TIMEOUT_SEC (5s):
        kill(cgi_pid, SIGKILL)     ← force kill
        waitpid(cgi_pid)           ← reap zombie
        close + del epoll pipe_fd
        unlink temp file
        → buildError(504, cfg)     ← Gateway Timeout, custom page
```

---

### **Summary table — all cases:**

| Scenario                    | Result                                          |
| --------------------------- | ----------------------------------------------- |
| GET `/cgi-bin/hello.php`    | `QUERY_STRING` env, empty stdin, PHP runs       |
| POST `/cgi-bin/hello.php`   | body → temp file → stdin, PHP reads `$_POST`    |
| POST `/upload/file.php`     | Router step 5 wins → `UPLOAD_FILE` (not CGI!)   |
| DELETE `/cgi-bin/hello.php` | Step 3: `methods GET POST` → **405** before CGI |
| PHP exits with code != 0    | `buildError(502)` → custom 502 page             |
| PHP takes > 5 seconds       | `SIGKILL` + `buildError(504)` → custom 504 page |
| `cgi_binary` not set        | `buildCgiError(500)` immediately                |
| `php-cgi` not executable    | `buildCgiError(500)` + unlink temp file         |
| `pipe()` fails (OS limit)   | `buildCgiError(500)` + unlink temp file         |
| `fork()` fails (OS limit)   | `buildCgiError(500)` + cleanup all              |

