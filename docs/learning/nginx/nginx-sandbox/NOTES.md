# nginx-sandbox — Progress Log

## Step 1 — Docker setup (macOS)

nginx uses `epoll` (Linux kernel API) — on macOS it falls back to `kqueue`.
Docker gives a real Linux container so nginx behavior matches our C++ server.

```bash
# Install Docker Desktop → https://www.docker.com/products/docker-desktop/
docker --version          # verify Docker is running
docker pull nginx:alpine  # download the nginx image (~40 MB Alpine Linux)
```

**Key concepts:**
- **Image** = frozen blueprint (nginx binary + Alpine Linux baked in)
- **Container** = live running instance of that image
- **`-v` bind mount** = shared folder between Mac and container (no copying needed)

---

## Step 2 — File structure

Created the www/ layout that nginx will serve:

```bash
mkdir -p www/{site1,site2,upload,errors}
echo "<h1>Site 1</h1>" > www/site1/index.html
echo "<h1>Site 2</h1>" > www/site2/index.html
chmod 777 www/upload
for code in 400 403 404 405 408 411 413 500 501 505; do
  echo "<h1>Error $code</h1>" > www/errors/${code}.html
done
```

**Result:**
```
nginx-sandbox/
├── nginx.conf          ← next step
└── www/
    ├── site1/index.html
    ├── site2/index.html
    ├── upload/          (chmod 777 — writable by nginx)
    └── errors/
        └── 400 403 404 405 408 411 413 500 501 505 .html
```

---

## Step 3 — nginx.conf

Created `nginx.conf` with container-relative paths (`/www/...` not Mac absolute paths).
All `root` directives point to `/www/site1`, `/www/site2` etc. because `www/` is mounted at `/www` inside the container.

---

## Step 4 — Start the container

```bash
cd /Users/eelgaro/Desktop/CODE/Webserv/nginx/nginx-sandbox

docker run --name nginx-sandbox \
  -p 8080:8080 \
  -p 8081:8081 \
  -v "$(pwd)/nginx.conf:/etc/nginx/nginx.conf:ro" \
  -v "$(pwd)/www:/www:ro" \
  -d nginx:alpine
```

| Flag | What it does |
|---|---|
| `--name nginx-sandbox` | Names the container so you can stop/reload it by name |
| `-p 8080:8080` | Mac port 8080 → container port 8080 |
| `-p 8081:8081` | Mac port 8081 → container port 8081 |
| `-v $(pwd)/nginx.conf:/etc/nginx/nginx.conf:ro` | Mounts your config into the container (read-only) |
| `-v $(pwd)/www:/www:ro` | Mounts your www folder at `/www` inside container (read-only) |
| `-d` | Runs in background (detached) |

Verify it's running:
```bash
docker ps   # nginx-sandbox should appear with status Up
```

---

## Step 5 — Enter the container shell

The container is already running nginx in the background (`-d`).
To get a terminal *inside* the Linux container:

```bash
docker exec -it nginx-sandbox sh
```

| Part | What it does |
|---|---|
| `docker exec` | Run a command inside a running container |
| `-it` | `-i` keeps stdin open, `-t` gives a real terminal (interactive mode) |
| `nginx-sandbox` | Name of the container to enter |
| `sh` | The shell to open (Alpine uses `sh`, not `bash`) |

Once inside you will see a prompt like `/ #` — you are now root inside Linux.

Useful commands once inside:
```sh
nginx -t              # test config syntax
nginx -s reload       # reload config without restart
nginx -s stop         # stop nginx
nginx                 # start nginx manually
cat /etc/nginx/nginx.conf   # confirm your mounted config is visible
ls /www/              # confirm your www/ folder is mounted
exit                  # leave the container (nginx keeps running)
```

Or reload from outside without entering:
```bash
docker exec nginx-sandbox nginx -s reload
```

> **Simple:** `docker exec` opens a terminal door into the running container without stopping it.
> **Technical:** `-it` allocates a pseudo-TTY and keeps stdin open so you get an interactive shell session inside the container's Linux namespace.

Verify your mounts are working once inside:
```sh
ls /www/              # should show site1/ site2/ upload/ errors/
cat /etc/nginx/nginx.conf   # should show your config
nginx -t              # should print: configuration file ... syntax is ok
```

---

## Step 6 — curl tests

Run each test and compare the status code:

```bash
# Test 1 — 200 GET
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/

# Test 2 — 404
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/nope.html

# Test 3 — wrong method (KEY DIFFERENCE)
curl -s -o /dev/null -w "%{http_code}" -X DELETE http://localhost:8080/
# nginx → 403   your C++ server → 405

# Test 4 — redirect
curl -v http://localhost:8080/old/ 2>&1 | grep "< HTTP"
# Both → 301
```

| Flag | What it does |
|---|---|
| `-s` | Silent — hides progress bar |
| `-o /dev/null` | Discards the response body |
| `-w "%{http_code}"` | Prints only the status code |
| `-X DELETE` | Sends a DELETE request instead of GET |
| `-v` | Verbose — shows full request/response headers |
| `2>&1 \| grep "< HTTP"` | Filters only the status line from verbose output |

---

## Container lifecycle commands

```bash
docker stop nginx-sandbox        # graceful stop
docker start nginx-sandbox       # restart a stopped container (keeps mounts)
docker rm -f nginx-sandbox       # force stop + delete (need docker run again)
```

| Command | What it does |
|---|---|
| `docker stop` | Graceful shutdown — nginx finishes current requests then stops |
| `docker start` | Restarts an existing stopped container (keeps your mounts) |
| `docker rm -f` | Force stop + delete the container entirely (need `docker run` again to recreate) |

---

## Step 7 — Virtual hosting tests

nginx picks which `server {}` block to use based on the `Host:` header in the request.

```bash
# Test 1 — site1.local → served from /www/site1
curl -s -H "Host: site1.local" http://localhost:8081/
# result: <h1>Site 1</h1>

# Test 2 — site2.local → served from /www/site2
curl -s -H "Host: site2.local" http://localhost:8081/
# result: <h1>Site 2</h1>

# Test 3 — unknown host → falls back to first server {} block on 8081
curl -s -H "Host: unknown.local" http://localhost:8081/
# result: <h1>Site 1</h1>
```

| Flag | What it does |
|---|---|
| `-H "Host: site1.local"` | Manually sets the `Host` header — nginx reads this to pick the right `server {}` block |

**Results summary:**

| Host header | Port | Root served | Status |
|---|---|---|---|
| `site1.local` | 8081 | `/www/site1` | ✓ |
| `site2.local` | 8081 | `/www/site2` | ✓ |
| `unknown.local` | 8081 | `/www/site1` (fallback) | ✓ |

> **Why fallback to site1?** When no `server_name` matches, nginx uses the first `server {}` block defined on that port. Our C++ server does the same — `Router::matchServerConfig()` falls back to index 0 if no `server_name` matches the `Host:` header.

---

## Step 8 — Autoindex

Create files for nginx to list:
```bash
mkdir -p www/site1/browse
echo "<h1>file one</h1>" > www/site1/browse/file1.html
echo "<h1>file two</h1>" > www/site1/browse/file2.html
```

Test:
```bash
curl -s http://localhost:8080/browse/
```

Result:
```html
<html>
<head><title>Index of /browse/</title></head>
<body>
<h1>Index of /browse/</h1><hr><pre><a href="../">../</a>
<a href="file1.html">file1.html</a>   25-May-2026 16:29   18
<a href="file2.html">file2.html</a>   25-May-2026 16:29   18
</pre><hr></body>
</html>
```

> **How it works:** `autoindex on` in the `/browse/` location block tells nginx to generate an HTML directory listing when no `index.html` exists. Our C++ `Executor` does the same — it calls `buildAutoindex()` which generates the exact same style of HTML listing.

---

## Step 9 — Body size limit + redirect

**Test 1 — body too large (413):**

> ⚠️ Don't pass 20 MB inline — zsh hits "argument list too long". Write to a file first.

```bash
python3 -c "print('x'*20000000)" > /tmp/bigfile.txt
curl -s -o /dev/null -w "%{http_code}" -X POST \
  --data-binary @/tmp/bigfile.txt \
  http://localhost:8080/upload/
# Expected: 413
```

| Part | What it does |
|---|---|
| `> /tmp/bigfile.txt` | Writes 20 MB to a temp file instead of passing inline |
| `@/tmp/bigfile.txt` | `@` tells curl to read the body from a file instead of a string |

**Test 2 — redirect:**
```bash
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/old/
# Expected: 301

curl -Ls -o /dev/null -w "%{http_code}" http://localhost:8080/old/
# Expected: 200 (curl follows the redirect to /)
```

| Flag | What it does |
|---|---|
| `-L` | Follows redirects automatically |

---

## Why nginx returns 403 and we return 405

**nginx thinks:** "You are not allowed to be here." → `403 Forbidden`
**Our server thinks:** "You used the wrong method, here are the ones you can use." → `405 Method Not Allowed` + `Allow: GET`

nginx uses `limit_except` — an **access control** directive:
```nginx
location / {
    limit_except GET { deny all; }  # treated as a firewall rule → 403
}
```

Our server uses `methods` — a **protocol** guard:
```nginx
location / {
    methods GET;  # checks HTTP method validity → 405 + Allow header
}
```

RFC 7231 §6.5.5 says:
> *"The server MUST generate an Allow header field containing the list of methods supported by the target resource."*

→ Our server is **more correct** than nginx. nginx reuses its access control system instead of implementing proper method validation.

> **Simple:** nginx says "no entry", our server says "wrong door, use this one instead."
> **Technical:** nginx's `limit_except` triggers a 403 access control response; our `methods` guard triggers a 405 with an `Allow` header as required by RFC 7231 §6.5.5.

---

## Step 10 — Compare with your C++ server

Both servers want port 8080 — stop nginx first, then start the C++ server:

```bash
# Stop nginx
docker stop nginx-sandbox

# Build and run your C++ server
cd /Users/eelgaro/Desktop/CODE/Webserv/server
make
./webserv config/eval_default.conf
```

Run the same tests against your server:
```bash
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/nope.html
curl -s -o /dev/null -w "%{http_code}" -X DELETE http://localhost:8080/
curl -v http://localhost:8080/old/ 2>&1 | grep "< HTTP"
```

Expected results vs nginx:

| Test | nginx | Your server | Same? |
|---|---|---|---|
| `GET /` | 200 | 200 | ✓ |
| `GET /nope.html` | 404 | 404 | ✓ |
| `DELETE /` | 403 | 405 | ✗ intentional |
| `GET /old/` | 301 | 301 | ✓ |

> The only expected difference is Test 3 — nginx returns 403, your server returns 405 + `Allow: GET` header (RFC 7231 correct).

To restart nginx after:
```bash
docker start nginx-sandbox
```

---

## How nginx resolves a request — core logic

Given this config:
```nginx
http {
    server {
        listen 8080;
        root /Users/eelgaro/Desktop/site;
    }
}
```

nginx follows this decision tree on every request:

```
request comes in
      │
      ▼
build path = root + URI
      │
      ├── path doesn't exist           →  404 Not Found
      │
      ├── path is a file               →  200, serve it
      │
      └── path is a directory
                │
                ├── index.html exists  →  200, serve index.html
                │
                ├── autoindex on       →  200, show directory listing
                │
                └── neither            →  403 Forbidden
```

**Why 403 and not 404 when index is missing?**
The directory EXISTS — nginx found it but has nothing to show (no index, no autoindex).
If the directory itself doesn't exist → 404.

**Example:**
```
root = /Users/eelgaro/Desktop/site
URI  = /

path = /Users/eelgaro/Desktop/site/

index.html exists   →  200
index.html missing  →  403   (dir found, nothing to serve)
wrong root path     →  404   (dir not found)
```

> **Simple:** nginx builds a file path from root + URI, serves a file directly, falls back to index.html for directories, and gives 403 if it finds a directory but has nothing to show.
> **Technical:** this is nginx's default static file resolution — `try_files` behavior with index fallback and autoindex guard.

---

## Sandbox complete ✓


