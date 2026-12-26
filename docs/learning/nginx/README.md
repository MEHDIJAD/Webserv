# nginx Sandbox

Run real nginx with a config that mirrors `eval_default.conf` and compare it side by side with your C++ webserv.

---

## File Structure

```
nginx-sandbox/
├── nginx.conf          ← mirrors eval_default.conf
├── NOTES.md            ← step-by-step progress log
└── www/
    ├── site1/          ← served on port 8080 + Host: site1.local
    ├── site2/          ← served on Host: site2.local
    ├── upload/         ← POST/DELETE target (chmod 777)
    └── errors/         ← custom error pages (400 403 404 ...)
```

---

## macOS — Homebrew (native, simplest)

Run nginx directly on macOS without Docker. Uses `kqueue` instead of `epoll` — behavior is the same for our purposes.

### Install

```bash
brew install nginx
```

### Fix permissions (first time only)

```bash
sudo chown -R $(whoami) /usr/local/var/log/nginx/
sudo chown -R $(whoami) /usr/local/var/run/nginx/
```

### Start

```bash
nginx
```

> If you get `Address already in use` — nginx is already running. Either use it or stop it first: `nginx -s stop`

### Open in browser

Go to: **http://localhost:8080**

You should see the default nginx welcome page.

### Inspect headers in browser

1. Open **http://localhost:8080** in Chrome/Firefox
2. Right-click → **Inspect** → **Network** tab
3. Reload the page (`Cmd+R`)
4. Click the first request (the `/` GET)
5. Look at **Response Headers** — you will see:

```
Server: nginx/1.x.x
Content-Type: text/html
Connection: keep-alive
```

Compare this to your C++ server — it returns `Server: webserv/1.0` instead.

### nginx commands

```bash
nginx              # start
nginx -s reload    # reload config (no downtime)
nginx -s stop      # stop
nginx -t           # test config syntax
```

### Use your own config

```bash
nginx -c /absolute/path/to/nginx-sandbox/nginx.conf
```

> nginx on macOS requires **absolute paths** in `nginx.conf` — update `root` directives to full paths like `/Users/yourname/nginx-sandbox/www/site1`.

---

## macOS — Docker (Linux environment)

nginx uses `epoll` (Linux kernel API). On macOS use Docker to get a real Linux environment.

### Prerequisites

Install Docker Desktop → https://www.docker.com/products/docker-desktop/

```bash
docker --version        # verify Docker is running
docker pull nginx:alpine
```

### Start

```bash
cd nginx-sandbox/

docker run --name nginx-sandbox \
  -p 8080:8080 \
  -p 8081:8081 \
  -v "$(pwd)/nginx.conf:/etc/nginx/nginx.conf:ro" \
  -v "$(pwd)/www:/www:ro" \
  -d nginx:alpine
```

### Verify

```bash
docker ps   # nginx-sandbox should show status: Up
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/   # → 200
```

### Useful commands

```bash
docker exec -it nginx-sandbox sh          # enter container shell
docker exec nginx-sandbox nginx -s reload # reload config (no restart)
docker exec nginx-sandbox nginx -t        # test config syntax
docker logs nginx-sandbox                 # view nginx logs
docker stop nginx-sandbox                 # stop
docker start nginx-sandbox               # restart stopped container
docker rm -f nginx-sandbox               # stop + delete
```

### Config paths

Inside the container `www/` is mounted at `/www` — so `nginx.conf` uses `/www/site1`, `/www/site2` etc. (not Mac absolute paths).

---

## Linux — Native

```bash
sudo apt-get update && sudo apt-get install -y nginx
sudo systemctl stop nginx   # free port 80

sudo nginx -c /absolute/path/to/nginx-sandbox/nginx.conf
```

> Update `root` directives in `nginx.conf` to absolute paths (e.g. `/home/user/nginx-sandbox/www/site1`) — nginx requires absolute paths on Linux.

```bash
sudo nginx -t -c /absolute/path/to/nginx-sandbox/nginx.conf   # test syntax
sudo nginx -s reload                                           # reload config
sudo nginx -s stop                                             # stop
```

---

## Tests

Run against nginx, then stop nginx and run against your C++ server — results should match except Test 3.

```bash
# 1. GET /          → 200
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/

# 2. 404
curl -s -o /dev/null -w "%{http_code}" http://localhost:8080/nope.html

# 3. Wrong method   → nginx: 403  |  your server: 405
curl -s -o /dev/null -w "%{http_code}" -X DELETE http://localhost:8080/

# 4. Redirect       → 301
curl -v http://localhost:8080/old/ 2>&1 | grep "< HTTP"

# 5. Autoindex
curl -s http://localhost:8080/browse/

# 6. Virtual hosting
curl -s -H "Host: site1.local" http://localhost:8081/   # → Site 1
curl -s -H "Host: site2.local" http://localhost:8081/   # → Site 2

# 7. Body too large → 413
python3 -c "print('x'*20000000)" > /tmp/bigfile.txt
curl -s -o /dev/null -w "%{http_code}" -X POST \
  --data-binary @/tmp/bigfile.txt http://localhost:8080/upload/
```

---

## Key Difference: 403 vs 405

| | nginx | Your server |
|---|---|---|
| Wrong method | `403 Forbidden` | `405 Method Not Allowed` + `Allow: GET` |
| Why | `limit_except` is an access control rule | `methods` is a protocol guard (RFC 7231 §6.5.5) |

Your server is more RFC-correct than nginx.
