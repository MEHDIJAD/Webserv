# Socket Sandbox — Progress Log

## Lesson 1 — What is a socket?

A socket is a **file descriptor** — a number the OS gives you that points to a network endpoint inside the kernel.

```c++
open("file.txt")  →  fd 3  (talks to disk)
socket()          →  fd 4  (talks to network)
```

* Everything in Unix is a file. A socket is just a file that sends and receives bytes over a network instead of reading/writing to disk.

### Why a number and not a pointer?

The OS gives you a number because it keeps the actual socket object **inside the kernel** — you never touch it directly. The number is just a ticket: "I have permission to use socket #4." This way the kernel controls all network resources and your program can't corrupt them.

```
Your program          Kernel
────────────          ──────────────────────────────────────
fd = 4    ────────►   [socket object: IP, port, buffers, state]
```

You pass `fd = 4` to every syscall (`bind`, `listen`, `recv`, `send`) and the kernel looks up the real object internally.

### Connection to webserv

In `Server::setupSockets()` the very first call is `socket()` — it returns an fd that is then given to `epoll` to watch for incoming connections.

---

## Lesson 1.5 — IP and Port of client vs server

A connection is always a **4-tuple**:
```
client IP : client port  →  server IP : server port
127.0.0.1 : 54321        →  127.0.0.1 : 8080
```

| Side | IP | Port |
|---|---|---|
| Server | `127.0.0.1` (fixed, you chose it) | `8080` (fixed, you set in `bind()`) |
| Client | `127.0.0.1` (same machine on loopback) | `54321` (random, OS picked it) |

The kernel uses this 4-tuple to route each response back to the right client — every connection has a unique combination of these 4 values.

### Why does the client get a random port?

The client never calls `bind()`. When it calls `connect()`, the OS picks any free port automatically. The client doesn't need a known port — only the server does, because the **client has to know where to knock**.

### Why above 1024?

Ports 0–1023 are **reserved for the OS and system services**:
- Port 80 → HTTP
- Port 443 → HTTPS
- Port 22 → SSH
- Port 21 → FTP

On Unix, only `root` can bind to ports below 1024. This prevents a normal user program from sitting on port 80 and intercepting web traffic meant for the real HTTP server. Ports 1024–65535 are free for anyone — so the OS picks client ports from that range.

### Are ALL ports 0–1023 reserved?

**YES** — all 1024 are reserved (called **well-known ports**, assigned by IANA). But not all are actively used — many exist on paper only.

The ones that matter in practice:

| Port | Service |
|---|---|
| 20/21 | FTP |
| 22 | SSH |
| 25 | SMTP (email) |
| 53 | DNS |
| 80 | HTTP |
| 443 | HTTPS |

The rest are assigned but rarely used (port 7 = Echo, port 1 = TCP Port Service Multiplexer — nobody uses these anymore).

**The rule:** below 1024 = need `root` to bind. Above 1024 = free for anyone. That's why webserv uses port 8080.

### Connection to webserv

When `epoll` reports a new connection, `accept()` returns a new fd that contains exactly this 4-tuple — that's how the server knows who it's talking to. Each client fd in `_clients` map represents one unique 4-tuple.

---

## Note — Why is it called the Socket API?

API = Application Programming Interface — a defined contract between your program and the OS kernel. The socket API is the set of syscalls (`socket`, `bind`, `listen`, `accept`, `connect`, `recv`, `send`, `close`) that let userspace programs talk to the kernel's networking stack without knowing anything about TCP/IP internals.

```
Your code          Socket API          Kernel
──────────         ──────────          ─────────────────────
"I want a          socket()      →     creates socket object
 TCP socket"                           returns fd=4

"Listen on         bind()        →     claims port 3000
 port 3000"        listen()      →     marks fd as server

"Wait for          accept()      →     TCP handshake
 a client"                             returns new fd=5

"Send data"        send()        →     TCP transmission
```

The word **socket** comes from the physical analogy — a wall socket you plug into. Your program plugs into the network the same way.

The same API exists in C, Python, Go, Java — different languages, same syscalls in the same order. That's why it's called an *interface* — the contract never changes even if the language does.

---

## Note — Why the simple server handles only one client

The basic server calls `accept()` once then gets stuck in the recv/send loop — it never goes back to accept a second client.

```
accept()        ← called ONCE, gets client #1
  └─ while True:
       recv()   ← stuck here waiting for client #1
       send()
       recv()   ← client #2 is knocking... but we're in here
       send()
```

Client #2 sits in the backlog queue (`listen(1)`) waiting. If the queue fills up, the OS drops new connections.

To handle multiple clients you have 3 options:

| Approach | How | Used by |
|---|---|---|
| **Thread per client** | spawn a new thread after each `accept()` | simple servers |
| **Process per client** | `fork()` after each `accept()` | old Apache model |
| **epoll (non-blocking)** | loop back to `accept()` without blocking | nginx, **webserv** |

webserv uses the third — `epollLoop()` loops forever, calling `acceptClient()` every time a listen fd fires, so it never gets stuck on one client.

---

## Lesson 2 — socket() syscall

### Prototype

```c
#include <sys/socket.h>

int socket(int domain, int type, int protocol);
```

| Argument | What it means | Value we use |
|---|---|---|
| `domain` | Address family — what kind of address will we use? | `AF_INET` = IPv4 |
| `type` | Communication style — stream or datagram? | `SOCK_STREAM` = TCP |
| `protocol` | Which protocol inside that type (usually only one) | `0` = let kernel pick |

### Return value

| Value | Meaning |
|---|---|
| `>= 0` | Success — the new socket fd (e.g. `4`) |
| `-1` | Failure — check `errno` (`EMFILE` = out of fds, `EACCES` = permission denied) |

The returned number is just a file descriptor — the same kind you get from `open()`. The kernel created a socket object internally and gave you a ticket to it.

### What `AF_INET` + `SOCK_STREAM` + `0` actually means

```
AF_INET      → use the IPv4 address family
SOCK_STREAM  → I want a reliable, ordered, connection-based byte stream
0            → the only protocol that fits AF_INET + SOCK_STREAM is TCP
               so the kernel picks it automatically
```

If you passed `SOCK_DGRAM` instead, the kernel would pick UDP — unreliable, no connection, no ordering. The `protocol=0` shortcut means "you know what fits, pick it".

### After socket() — what state is the socket in?

```
socket()  →  socket exists in kernel but is:
               - not bound to any address
               - not listening
               - not connected
               basically a blank endpoint — just an fd
```

The socket needs `bind()` before it's useful as a server.

### In webserv — Server.cpp:80

```cpp
// src/server/Server.cpp — setupSockets(), line 80
int fd = socket(AF_INET, SOCK_STREAM, 0);
if (fd == -1)
    throw std::runtime_error("socket() failed");

// Immediately after: allow port reuse (avoids "Address already in use" on restart)
int opt = 1;
setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
```

This runs once **per port** in the config. If two virtual hosts share port 8080, `socket()` is called only once for that port — the `bound_ports` check on line 72 skips duplicates.

The resulting `fd` then goes to `bind()` → `listen()` → `epoll_ctl(ADD)` so the epoll loop can watch it for incoming connections.

### SO_REUSEADDR — why it's there

Without it, after you `Ctrl+C` webserv, the port stays in `TIME_WAIT` state for ~60 seconds. The next `socket()+bind()` would fail with `EADDRINUSE`. `SO_REUSEADDR` tells the kernel: "let me reuse this address even if it's in TIME_WAIT" — so you can restart webserv immediately.

### Observing socket() live — ft_socket.cpp

```cpp
#include <iostream>
#include <sys/socket.h>
#include <unistd.h>

int main(void)
{
    std::cout << "PID: " << getpid() << std::endl;

    // stdin=0  stdout=1  stderr=2 are already open
    // socket() gives the next free fd number → 3
    int fd = socket(AF_INET, SOCK_STREAM, 0);

    std::cout << "socket fd = " << fd << std::endl;
    std::cout << "Press ENTER to close and exit..." << std::endl;

    std::cin.get();   // pause here so we can inspect with lsof

    close(fd);
    return 0;
}
```

**Compile and run:**
```bash
cd Socket
g++ ft_socket.cpp -o ft_socket
./ft_socket
# PID: 12345
# socket fd = 3
# Press ENTER...
```

**While it's paused — open a second terminal:**
```bash
lsof -n -P -p 12345             # list all open fds, raw numbers
lsof -n -P -p 12345 | grep IPv4 # filter to just the socket
```

**What lsof shows:**
```
ft_socket  12345  0u  CHR   /dev/ttys001   ← stdin
ft_socket  12345  1u  CHR   /dev/ttys001   ← stdout
ft_socket  12345  2u  CHR   /dev/ttys001   ← stderr
ft_socket  12345  3u  IPv4  TCP            ← YOUR SOCKET ← fd=3
```

Hit ENTER → `close(fd)` fires → run `lsof -p <PID>` again → fd=3 is gone.

**Why fd=3?** The OS fd table is just an array. Slots 0, 1, 2 are pre-filled. `socket()` scans for the first free slot — always finds 3 in a fresh process.

---

## Lesson 3 — bind() syscall

### Prototype

```c
#include <sys/socket.h>

int bind(int sockfd, const struct sockaddr *addr, socklen_t addrlen);
```

| Argument | What it means | Value we use |
|---|---|---|
| `sockfd` | The fd from `socket()` | `fd` (e.g. `3`) |
| `addr` | Pointer to the address to claim (IP + port) | cast `sockaddr_in *` → `sockaddr *` |
| `addrlen` | Size of the address struct | `sizeof(struct sockaddr_in)` |

### Return value

| Value | Meaning |
|---|---|
| `0` | Success — port is now claimed |
| `-1` | Failure — `EADDRINUSE` = port taken, `EACCES` = need root (port < 1024) |

### The address struct — sockaddr_in

Before calling `bind()` you must fill a `sockaddr_in` struct that describes which IP and port you want:

```c
struct sockaddr_in addr;
memset(&addr, 0, sizeof(addr));        // zero it — no garbage
addr.sin_family      = AF_INET;        // IPv4
addr.sin_port        = htons(9090);    // port in network byte order
addr.sin_addr.s_addr = INADDR_ANY;     // 0.0.0.0 — accept on all interfaces
```

**Why `htons()`?** Network bytes go big-endian (most significant byte first). Your CPU (x86) is little-endian. `htons()` = "host to network short" — swaps the bytes so port 9090 is encoded correctly on the wire.

**Why the cast to `sockaddr *`?** `bind()` predates C++ and uses a generic `sockaddr *`. You fill the IPv4-specific `sockaddr_in`, then cast it. The kernel reads `sin_family` first to know which concrete type it is.

**`INADDR_ANY` vs a specific IP:**
```
INADDR_ANY  → 0.0.0.0 → accept on ALL interfaces (loopback + ethernet + wifi)
"127.0.0.1" → loopback only — only local connections accepted
```

### After bind() — what changed?

```
Before bind():  fd=3 → blank socket (no address)
After bind():   fd=3 → socket bound to 0.0.0.0:9090
                        OS now knows: "port 9090 belongs to fd=3"
                        no other process can bind 9090 (EADDRINUSE)
```

The socket is still NOT listening — that's `listen()`'s job.

### In webserv — Server.cpp:87–106

```cpp
struct sockaddr_in addr;
std::memset(&addr, 0, sizeof(addr));
addr.sin_family = AF_INET;
addr.sin_port   = htons(port);              // port from config file
// host resolved via getaddrinfo() — supports "localhost", "0.0.0.0", real IPs
addr.sin_addr = ((struct sockaddr_in *) res->ai_addr)->sin_addr;

if (bind(fd, (struct sockaddr *) &addr, sizeof(addr)) == -1)
    throw std::runtime_error("bind() failed on port " + itoa98(port));
```

webserv uses `getaddrinfo()` to resolve the `host` field from the config (e.g. `"localhost"` → `127.0.0.1`) instead of hardcoding `INADDR_ANY`.

### Observing bind() live — ft_bind.cpp

```cpp
#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <cstring>
#include <unistd.h>

int main(void)
{
    std::cout << "PID: " << getpid() << std::endl;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    std::cout << "socket fd = " << fd << std::endl;

    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(9090);
    addr.sin_addr.s_addr = INADDR_ANY;

    int result = bind(fd, (struct sockaddr *)&addr, sizeof(addr));
    if (result == -1) { std::cerr << "bind() failed\n"; return 1; }

    std::cout << "bind() success — fd " << fd << " owns port 9090" << std::endl;
    std::cout << "Press ENTER to close and exit..." << std::endl;

    std::cin.get();
    close(fd);
    return 0;
}
```

**Compile and run:**
```bash
cd Socket
g++ ft_bind.cpp -o ft_bind
./ft_bind
# PID: 12345
# socket fd = 3
# bind() success — fd 3 owns port 9090
# Press ENTER...
```

**While it's paused — open a second terminal:**
```bash
lsof -n -P -p 12345 | grep IPv4   # -n = no hostname, -P = raw port numbers (not service names)

# try to steal the port — it will fail:
# run ./ft_bind again in another terminal → bind() failed: EADDRINUSE
```

**What lsof shows after bind():**
```
ft_bind  12345  3u  IPv4  TCP *:9090 (CLOSED)
                                ↑
                  port is claimed but not yet in LISTEN state
```

> Note: without `-P`, macOS translates port 9090 → `websm` (a service name alias). Always use `-n -P` to see the raw number.

Hit ENTER → `close(fd)` → port 9090 is free again immediately.

---

## Lesson 4 — listen() syscall

### Prototype

```c
#include <sys/socket.h>

int listen(int sockfd, int backlog);
```

| Argument | What it means | Value we use |
|---|---|---|
| `sockfd` | The bound fd from `bind()` | `fd` (e.g. `3`) |
| `backlog` | Max number of pending connections the kernel will queue | `5`, or `SOMAXCONN` (128 on macOS) |

### Return value

| Value | Meaning |
|---|---|
| `0` | Success — socket is now in LISTEN state |
| `-1` | Failure — `EADDRINUSE`, `ENOTSOCK`, or `EOPNOTSUPP` |

### What listen() actually does

`listen()` flips a flag inside the kernel socket object: **"this fd is a server — accept incoming connections."**

```
After bind():    fd=3 → bound to *:9090, state = CLOSED
After listen():  fd=3 → bound to *:9090, state = LISTEN
                         kernel now accepts TCP SYN packets
                         and queues them in the backlog
```

The server process is **not blocked yet** — `listen()` returns immediately. Blocking only happens at `accept()`.

### The backlog queue — what it is

When a client calls `connect()`, the kernel does the TCP 3-way handshake on your behalf. The completed connection sits in a queue until your code calls `accept()` to pick it up.

```
Client 1 connects → [queue: conn1]
Client 2 connects → [queue: conn1, conn2]
Client 3 connects → [queue: conn1, conn2, conn3]  ← backlog=3, queue full
Client 4 connects → DROPPED (SYN ignored or RST sent)

Your code calls accept() → pops conn1 → queue has room again
```

**backlog is NOT the max number of simultaneous clients.** It is only the max number of connections waiting to be `accept()`ed. Once accepted, the connection lives outside the queue forever.

### SOMAXCONN

`SOMAXCONN` is a constant defined by the OS — the maximum backlog the kernel will honor. On macOS it is `128`. Passing a larger number is silently clamped to `SOMAXCONN`.

webserv uses `SOMAXCONN` directly:
```cpp
listen(fd, SOMAXCONN)   // = listen(fd, 128)
```

For a learning sandbox, `5` is fine.

### In webserv — Server.cpp:107

```cpp
if (listen(fd, SOMAXCONN) == -1)
    throw std::runtime_error("listen() failed");
```

One line. After this the fd is ready to be handed to `epoll_ctl(ADD, EPOLLIN)` — when a new connection arrives, `epoll_wait()` wakes up and `acceptClient()` calls `accept()` to pop it off the queue.

### Observing listen() live — ft_listen.cpp

```cpp
#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <cstring>
#include <unistd.h>

int main(void)
{
    std::cout << "PID: " << getpid() << std::endl;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(9090);
    addr.sin_addr.s_addr = INADDR_ANY;
    bind(fd, (struct sockaddr *)&addr, sizeof(addr));

    listen(fd, 5);   // ← the key call
    std::cout << "socket is now LISTENING on port 9090" << std::endl;
    std::cout << "Press ENTER to close and exit..." << std::endl;

    std::cin.get();
    close(fd);
    return 0;
}
```

**Compile and run:**
```bash
cd Socket
g++ ft_listen.cpp -o ft_listen
./ft_listen
# PID: 12345
# socket is now LISTENING on port 9090
# Press ENTER...
```

**While it's paused — open a second terminal:**
```bash
# lsof now shows LISTEN instead of CLOSED
lsof -n -P -p 12345 | grep IPv4

# netstat also shows it
netstat -an | grep 9090

# try connecting — it will actually connect (kernel accepts it into the backlog)
nc localhost 9090
```

**What lsof shows after listen():**
```
ft_listen  12345  3u  IPv4  TCP *:9090 (LISTEN)
                                         ↑
                              state changed from CLOSED → LISTEN
```

**What netstat shows:**
```
tcp4   0   0  *.9090   *.*   LISTEN
```

`nc localhost 9090` will connect (TCP handshake completes in the kernel) but nothing is printed — because `accept()` hasn't been called yet to hand you the connection.

---

## Lesson 5 — accept() syscall

### Prototype

```c
#include <sys/socket.h>

int accept(int sockfd, struct sockaddr *addr, socklen_t *addrlen);
```

| Argument | What it means | Value we use |
|---|---|---|
| `sockfd` | The listening server fd | `server_fd` |
| `addr` | Pointer to a struct the kernel will fill with the **client's** IP + port | `&client_addr` (or `NULL` if you don't care) |
| `addrlen` | Pointer to the size of `addr` — kernel writes actual size back here | `&client_len` |

### Return value

| Value | Meaning |
|---|---|
| `>= 0` | A **brand new fd** dedicated to this one client |
| `-1` | Error — or `EAGAIN`/`EWOULDBLOCK` if non-blocking and no client waiting |

### What accept() actually does

```
Before accept():  server_fd = LISTEN, backlog queue = [conn1, conn2]
                  your code is blocked — frozen at this line

Client connects → kernel completes TCP handshake → pushes conn into queue
                  kernel wakes your process up

accept() returns: pops conn1 from queue → creates a NEW fd (e.g. fd=4)
                  fd=4 is a dedicated pipe to client #1
                  server_fd (fd=3) stays LISTEN — ready for the next client
```

**The critical point:** `accept()` returns TWO things:
1. A **new fd** — the dedicated connection to this client (you send/recv on this)
2. The **client's address** — IP and random port the OS assigned them

`server_fd` is never used for data — only for accepting more clients. Every client gets its own fresh fd.

### Two fds after accept()

```
fd=3  server_fd    → still LISTEN on *:9090  (never closes until server shuts down)
fd=4  client_fd    → connected to 127.0.0.1:54321  (this is what you recv/send on)
```

If a second client connects and you call `accept()` again, you get `fd=5`. Each client gets its own fd — that's how the server talks to many clients at once.

### In webserv — Server.cpp:181

```cpp
void Server::acceptClient(int lfd)
{
    int client_fd = accept(lfd, NULL, NULL);  // NULL = don't need client address
    if (client_fd == -1)
        return;

    fcntl(client_fd, F_SETFL, O_NONBLOCK);   // CRITICAL: make it non-blocking immediately

    ClientData client;
    client.fd    = client_fd;
    client.state = READING_HEADERS;
    _clients[client_fd] = client;            // store in the clients map

    // add client_fd to epoll — watch for data
    epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd, &ev);
}
```

webserv passes `NULL` for the address — it doesn't need the client IP for routing. The `fcntl(O_NONBLOCK)` immediately after is mandatory (grade-0 rule): every accepted fd must be non-blocking before any `recv()`/`send()`.

### Observing accept() live — ft_accept.cpp

```cpp
// Blocks at accept() until you run: nc localhost 9090
int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);

std::cout << "client fd   = " << client_fd << std::endl;
std::cout << "client IP   = " << inet_ntoa(client_addr.sin_addr) << std::endl;
std::cout << "client port = " << ntohs(client_addr.sin_port) << std::endl;
```

**Compile and run:**
```bash
cd Socket
g++ ft_accept.cpp -o ft_accept
./ft_accept
# Listening on port 9090... (run: nc localhost 9090)
# ← BLOCKED HERE
```

**In a second terminal:**
```bash
nc localhost 9090
```

**First terminal unblocks and prints:**
```
Client connected!
  client fd   = 4
  client IP   = 127.0.0.1
  client port = 54321      ← random port the OS assigned the client
  server_fd   = 3          ← still open, ready for more
```

**While paused — inspect both fds:**
```bash
lsof -n -P -p <PID> | grep IPv4
# fd=3  TCP *:9090 (LISTEN)       ← server still listening
# fd=4  TCP 127.0.0.1:9090->127.0.0.1:54321 (ESTABLISHED)  ← client connection
```

---

## Lesson 6 — recv() and send()

### Prototypes

```c
#include <sys/socket.h>

ssize_t recv(int sockfd, void *buf, size_t len, int flags);
ssize_t send(int sockfd, const void *buf, size_t len, int flags);
```

| Argument | What it means |
|---|---|
| `sockfd` | The **client fd** from `accept()` — never the server fd |
| `buf` | Buffer to read into / write from |
| `len` | Max bytes to read / bytes to send |
| `flags` | Extra options — always `0` for basic use |

### Return values

| Return | recv() meaning | send() meaning |
|---|---|---|
| `> 0` | n bytes received into buf | n bytes handed to kernel TCP buffer |
| `0` | Client disconnected (sent TCP FIN) | — |
| `-1` | Error | Connection broken |

**Never check `errno` after recv/send — always check the return value for both `0` and `-1`.** (webserv grade-0 rule)

### What recv() and send() actually do

```
recv():
  client sent bytes → kernel TCP recv buffer → recv() copies into your buf
  does NOT guarantee you get the full message in one call
  call it in a loop, appending to recv_buffer, until you have a complete request

send():
  your buf → kernel TCP send buffer → kernel delivers to client
  does NOT guarantee all bytes are sent in one call
  check bytes_sent < total and call send() again for the remainder
```

### The recv/send loop

```cpp
char buf[1024];
while (true)
{
    ssize_t n = recv(client_fd, buf, sizeof(buf) - 1, 0);
    if (n == 0)  break;   // client disconnected
    if (n == -1) break;   // error

    // process buf[0..n-1]
    send(client_fd, response, response_len, 0);
}
```

### In webserv — Server.cpp:207 and 251

```cpp
// readClient() — recv
ssize_t n = recv(fd, buf, BUFFER_SIZE, 0);
if (n == 0 || n == -1)   // both checked — grade-0 rule
{
    closeClient(fd);
    return;
}
client.recv_buffer.append(buf, n);   // accumulate — request may arrive in chunks

// writeClient() — send
ssize_t sent = send(fd, ptr, remain, 0);
if (sent == 0 || sent == -1)
{
    closeClient(fd);
    return;
}
client.bytes_sent += (size_t)sent;   // track — send() may not send everything at once
```

webserv never calls `recv()` or `send()` in a loop — it does **one call per `epoll_wait()` event** and stores progress in `recv_buffer` / `bytes_sent`. The next epoll event continues where it left off. This is how non-blocking I/O works.

### Observing recv/send live — ft_recv_send.cpp

**Compile and run:**
```bash
cd Socket
g++ ft_recv_send.cpp -o ft_recv_send
./ft_recv_send
# Waiting for client...
```

**In a second terminal:**
```bash
nc localhost 9090
# type anything and press ENTER — the server echoes it back
```

**Output in Terminal 1:**
```
Client connected — fd=4  127.0.0.1:54321
recv() got 6 bytes: hello
send() sent 12 bytes
```

**Key things to observe:**
- `recv()` returns the number of bytes — not a string, raw bytes
- `send()` returns how many bytes were actually sent (may be less than you asked)
- When you Ctrl+C `nc`, `recv()` returns `0` → loop breaks

---

## Lesson 7 — close() syscall

### Prototype

```c
#include <unistd.h>

int close(int fd);
```

| Argument | What it means |
|---|---|
| `fd` | Any file descriptor — socket, file, pipe |

### Return value

| Value | Meaning |
|---|---|
| `0` | Success — fd released |
| `-1` | Error — fd was already closed or invalid |

### What close() actually does

```
close(client_fd):
  1. decrements the kernel reference count on the socket object
  2. if count hits 0: sends TCP FIN packet to the remote side
     → client's recv() returns 0 (clean disconnect)
  3. removes fd from the process's fd table — slot is free for reuse

close(server_fd):
  1. same as above
  2. port 9090 is released — another process can bind it now
```

**TCP FIN vs TCP RST:**
- `close()` → sends FIN — "I'm done sending, but you can still send"
- Process crashes / killed → kernel sends RST — "connection aborted"

### fd reuse after close()

```
open fds before close:  [0=stdin, 1=stdout, 2=stderr, 3=server, 4=client]
after close(client_fd): [0=stdin, 1=stdout, 2=stderr, 3=server, 4=FREE]
next accept():          [0=stdin, 1=stdout, 2=stderr, 3=server, 4=new client]
                                                                 ↑
                                              OS reuses slot 4 for the next client
```

This is why you must never use a fd after closing it — the number may now refer to a completely different socket.

### What happens if you forget close()

**fd leak** — the kernel keeps the socket object alive forever (until process exits). In a long-running server like webserv, every leaked fd eats a slot from the process's fd limit (`ulimit -n`, usually 1024). Hit the limit → every `accept()` returns `-1` (EMFILE).

### In webserv — three places close() is called

```cpp
// 1 — closeClient(): when a client disconnects or errors
epoll_ctl(_epfd, EPOLL_CTL_DEL, fd, NULL);  // remove from epoll first
close(fd);                                   // then release the fd
_clients.erase(fd);                         // then remove from map

// 2 — ~Server() destructor: clean shutdown
for (each client fd)   close(it->first);
for (each listen fd)   close(_listen_fds[i]);
close(_epfd);                               // close the epoll fd too

// 3 — CGI pipe fds: after reading CGI output
close(c.cgi_stdout_fd);
```

The pattern is always: **epoll_ctl(DEL) → close() → erase from map**. Never close an fd that is still registered in epoll — the kernel keeps a dangling watch on it.

### Observing close() live — ft_close.cpp

```bash
cd Socket
g++ ft_close.cpp -o ft_close
./ft_close
# → connect with nc localhost 9090
# → press ENTER 3 times watching lsof each time
```

**In a second terminal — run after each ENTER:**
```bash
lsof -n -P -p <PID> | grep IPv4
```

| Moment | lsof shows |
|---|---|
| Before any close() | `fd=3 LISTEN` + `fd=4 ESTABLISHED` |
| After `close(client_fd)` | `fd=3 LISTEN` only — fd=4 gone |
| After `close(server_fd)` | nothing — all IPv4 fds gone |

On the `nc` side: when you `close(client_fd)`, `nc` prints nothing and exits — it received TCP FIN (recv returned 0).

---

## Lesson 8 — epoll

### The problem epoll solves

All previous lessons had one fatal flaw: the server handles only one client. After `accept()` it enters the `recv/send` loop and gets stuck — nobody else can connect.

epoll solves this by inverting the model:

```
Old model (blocking):     you go to each fd and ask "do you have data?"
epoll model (event-driven): you register all fds, OS tells YOU which ones are ready
```

### Three syscalls

```c
#include <sys/epoll.h>

int epoll_create(int size);                                      // create the watch list
int epoll_ctl(int epfd, int op, int fd, struct epoll_event *ev); // add/modify/remove a fd
int epoll_wait(int epfd, struct epoll_event *events, int maxevents, int timeout); // block until ready
```

### epoll_create()

```c
int epfd = epoll_create(1024);
```

Creates a new epoll instance in the kernel — an internal table that holds the list of fds you want to watch. Returns an fd (`epfd`) that represents that table. The `1024` argument is a hint (ignored by modern kernels).

### epoll_ctl() — three operations

```c
epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev);   // start watching fd
epoll_ctl(epfd, EPOLL_CTL_MOD, fd, &ev);   // change what events to watch
epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);  // stop watching fd
```

| Argument | What it means |
|---|---|
| `epfd` | the watch list (from `epoll_create`) |
| `op` | what to do — `ADD` / `MOD` / `DEL` |
| `fd` | which fd you're talking about |
| `&ev` | what event to watch for |

The `epoll_event` struct tells epoll what to watch for:
```c
struct epoll_event ev;
ev.events  = EPOLLIN;   // wake me up when fd has data to read
ev.data.fd = fd;        // which fd this event belongs to
```

| Event flag | Meaning |
|---|---|
| `EPOLLIN` | fd has data ready to read (recv/accept) |
| `EPOLLOUT` | fd is ready to write (send) |
| `EPOLLERR` | error on fd |
| `EPOLLHUP` | connection closed by peer |

### epoll_wait() — the event loop

```c
int n = epoll_wait(epfd, events, MAX_EVENTS, timeout_ms);
```

Blocks until at least one watched fd is ready. Returns `n` = number of ready fds. `events[]` is filled with the ready ones. `timeout=-1` = block forever.

```
epoll_wait() blocks...
                         client #1 connects → kernel wakes us up → n=1
process events[0]        → accept() → add new fd to epoll
epoll_wait() blocks...
                         client #2 sends data → n=1
process events[0]        → recv() → send()
epoll_wait() blocks...
                         client #1 AND client #3 ready → n=2
process events[0]        → recv() client #1
process events[1]        → recv() client #3
```

One thread, many clients — never blocked on one.

### In webserv — setupSockets() and epollLoop()

```cpp
// setupSockets() — once at startup
_epfd = epoll_create(1024);
// for each port in config:
epoll_ctl(_epfd, EPOLL_CTL_ADD, listen_fd, &ev);   // watch for new connections

// epollLoop() — runs forever
int n = epoll_wait(_epfd, events, MAX_EPOLL_EVENTS, 1000);
for (int i = 0; i < n; i++)
{
    int fd = events[i].data.fd;
    if (fd is a listen_fd)   acceptClient(fd);   // new connection
    if (EPOLLIN)             readClient(fd);     // client sent data
    if (EPOLLOUT)            writeClient(fd);    // ready to send response
}
```

**The grade-0 rule:** exactly ONE `epoll_wait()` in the entire codebase. A second one would create a second event loop — instant zero at eval.

### Observing epoll live — ft_epoll.cpp

```bash
cd Socket
g++ ft_epoll.cpp -o ft_epoll
./ft_epoll
```

**Open 3 nc terminals at the same time:**
```bash
nc localhost 9090   # terminal 2
nc localhost 9090   # terminal 3
nc localhost 9090   # terminal 4
```

All three connect. Type in any of them — only that fd wakes up `epoll_wait()`. The others stay silent. That's event-driven I/O.

### epoll vs the old approaches

| Approach | How | Problem |
|---|---|---|
| Blocking loop | `recv()` on each fd in a loop | wastes CPU polling silent fds |
| Thread per client | one thread per `accept()` | 1000 clients = 1000 threads = memory/scheduling overhead |
| **epoll** | register all fds, OS notifies | O(1) — only wakes for ready fds, one thread handles all |

---

## Lesson 9 — epoll_create()

### Prototype

```c
#include <sys/epoll.h>

int epoll_create(int size);
```

| Argument | What it means | Value we use |
|---|---|---|
| `size` | Hint for how many fds you plan to watch — **ignored by modern kernels**, just pass > 0 | `1024` |

### Return value

| Value | Meaning |
|---|---|
| `>= 0` | Success — the epoll fd (`epfd`) |
| `-1` | Failure — `EMFILE` (out of fds) or `ENOMEM` (no memory) |

### What epoll_create() actually does

```
epoll_create(1024):
  kernel allocates an internal event table (a red-black tree + ready list)
  returns epfd — a fd that is your handle to that table

epfd is just a normal fd:
  it shows up in lsof
  it must be closed with close(epfd) when you're done
  losing it = leak (watch table stays in kernel forever)
```

The `epfd` is the only thing you need to pass to every subsequent `epoll_ctl()` and `epoll_wait()` call — it identifies which watch table you're talking about.

### epoll_create vs epoll_create1

```c
int epfd = epoll_create(1024);   // old — size ignored, just > 0
int epfd = epoll_create1(0);     // new — cleaner, same result, flags=0
```

Both do the same thing on modern kernels. webserv uses `epoll_create(1024)` — the original form, compatible with older Linux.

### In webserv — Server.cpp:62

```cpp
_epfd = epoll_create(1024);
if (_epfd == -1)
    throw std::runtime_error("epoll_create failed");
```

Called once at startup inside `setupSockets()`. The `_epfd` is stored as a member variable and used in every `epoll_ctl()` and `epoll_wait()` call for the lifetime of the server. Closed in `~Server()`.

### Observing epoll_create() live — ft_epoll_create.cpp

**Compile and run inside Linux container (epoll is Linux-only):**
```bash
bash docker_run.sh run ft_epoll_create.cpp
```

**While paused — in another terminal:**
```bash
lsof -n -P -p <PID>
```

**What lsof shows:**
```
ft_epoll  3u  0000  (epoll)    ← epfd — the watch table fd
```

Hit ENTER → `close(epfd)` → run lsof again → epfd is gone.

**Why run in Docker?** `epoll_create()` is Linux-only — it doesn't exist on macOS. The Docker container gives you a real Ubuntu 22.04 Linux kernel.

---

## Lesson 10 — epoll_ctl()

### Prototype

```c
#include <sys/epoll.h>

int epoll_ctl(int epfd, int op, int fd, struct epoll_event *ev);
```

| Argument | What it means | Value we use |
|---|---|---|
| `epfd` | The watch list fd from `epoll_create()` | `epfd` |
| `op` | Operation — what to do | `EPOLL_CTL_ADD` / `MOD` / `DEL` |
| `fd` | Which fd you're talking about | `server_fd` or `client_fd` |
| `ev` | Pointer to event struct describing what to watch | `&ev` (or `NULL` for DEL) |

### Return value

| Value | Meaning |
|---|---|
| `0` | Success |
| `-1` | Error — `EBADF` (bad fd), `EEXIST` (already added), `ENOENT` (not in list for MOD/DEL) |

### Three operations

```c
epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev);   // start watching fd
epoll_ctl(epfd, EPOLL_CTL_MOD, fd, &ev);   // change what events to watch
epoll_ctl(epfd, EPOLL_CTL_DEL, fd, NULL);  // stop watching fd — no event needed
```

### The epoll_event struct

```c
struct epoll_event {
    uint32_t     events;   // what to watch for (bitmask of flags)
    epoll_data_t data;     // user data — what to give back when event fires
};
```

`data` is a union — the most useful field is `data.fd`:

```c
struct epoll_event ev;
ev.events  = EPOLLIN;    // watch for incoming data
ev.data.fd = server_fd;  // when it fires, give me back this fd
```

| Event flag | When it fires |
|---|---|
| `EPOLLIN` | fd has data to read — new connection (server) or message (client) |
| `EPOLLOUT` | fd is ready to write — safe to call send() |
| `EPOLLERR` | error on fd — always monitored even if not set |
| `EPOLLHUP` | peer closed the connection |
| `EPOLLET` | edge-triggered mode (advanced — webserv uses level-triggered) |

### Level-triggered vs edge-triggered

**Level-triggered (default):** epoll keeps waking you up as long as the fd is still ready.
**Edge-triggered (`EPOLLET`):** epoll wakes you up only ONCE when the state changes.

webserv uses level-triggered — simpler, no risk of missing data.

### In webserv — three places epoll_ctl is called

```cpp
// 1 — at startup: register each listen fd
epoll_ctl(_epfd, EPOLL_CTL_ADD, listen_fd, &ev);   // EPOLLIN — new connections

// 2 — after accept(): register new client fd
epoll_ctl(_epfd, EPOLL_CTL_ADD, client_fd, &ev);   // EPOLLIN — client data

// 3 — when closing a client: remove before close()
epoll_ctl(_epfd, EPOLL_CTL_DEL, fd, NULL);
close(fd);                                          // ALWAYS: DEL first, then close
```

**The pattern is always: `epoll_ctl(DEL)` → `close()` → erase from map.**
Never close an fd that is still registered — the kernel keeps a dangling watch.

---

## Lesson 11 — epoll_wait()

### Prototype

```c
#include <sys/epoll.h>

int epoll_wait(int epfd, struct epoll_event *events, int maxevents, int timeout);
```

| Argument | What it means | Value we use |
|---|---|---|
| `epfd` | The watch list fd | `epfd` |
| `events` | Array the kernel fills with ready fds | `events[10]` |
| `maxevents` | Max number of events to return at once | `10` |
| `timeout` | How long to wait in ms — `-1` = forever, `0` = return immediately | `-1` |

### Return value

| Value | Meaning |
|---|---|
| `> 0` | n fds are ready — `events[0..n-1]` are filled |
| `0` | Timeout expired — nothing ready |
| `-1` | Error — or interrupted by signal (`EINTR`) |

### What epoll_wait() actually does

```
epoll_wait() blocks the process.
Kernel watches all registered fds.
When ANY one is ready:
  kernel fills events[] with the ready ones
  epoll_wait() returns n = number of ready fds
  your loop processes events[0] through events[n-1]
epoll_wait() blocks again.
```

### The event loop pattern

```cpp
struct epoll_event events[10];

while (true)
{
    int n = epoll_wait(epfd, events, 10, -1);

    for (int i = 0; i < n; i++)
    {
        int ready_fd = events[i].data.fd;

        if (ready_fd == server_fd)
            // new client connecting → accept()
        else
            // existing client sent data → recv()
    }
}
```

### The grade-0 rule

**Exactly ONE `epoll_wait()` in the entire codebase.**

A second `epoll_wait()` creates a parallel event loop — two loops racing to handle the same events. Instant zero at eval.

In webserv: the only `epoll_wait()` lives in `Server::epollLoop()`.

### In webserv — epollLoop()

```cpp
int n = epoll_wait(_epfd, events, MAX_EPOLL_EVENTS, 1000);  // 1000ms timeout

for (int i = 0; i < n; i++)
{
    int fd = events[i].data.fd;

    if (_listen_fds.count(fd))
        acceptClient(fd);                        // new connection
    else if (events[i].events & EPOLLIN)
        readClient(fd);                          // client sent data
    else if (events[i].events & EPOLLOUT)
        writeClient(fd);                         // ready to send response
}
```

webserv uses `1000` ms timeout (not `-1`) so the loop can do periodic cleanup even when no events arrive.

---

## Lesson 12 — fcntl(O_NONBLOCK)

### Prototype

```c
#include <fcntl.h>

int fcntl(int fd, int cmd, ...);
```

For non-blocking:
```c
fcntl(fd, F_SETFL, O_NONBLOCK);
```

### Return value

| Value | Meaning |
|---|---|
| `>= 0` | Success |
| `-1` | Error |

### What O_NONBLOCK does

By default, `recv()` **blocks** — if no data is available, your process freezes until data arrives.

With `O_NONBLOCK`:
```
recv() with no data → returns -1 immediately (errno = EAGAIN)
                      instead of blocking forever
```

Without it, epoll is broken:
```
epoll_wait() says "fd=5 is ready"
you call recv(fd=5) → blocks anyway (race condition: data was read between epoll waking and your recv)
server is frozen — all other clients starved
```

### The grade-0 rule

`fcntl(client_fd, F_SETFL, O_NONBLOCK)` must be called **immediately after `accept()`** — before any `recv()` or `epoll_ctl()` on that fd.

### In webserv — acceptClient()

```cpp
int client_fd = accept(lfd, NULL, NULL);
fcntl(client_fd, F_SETFL, O_NONBLOCK);   // ← immediately, no exceptions
epoll_ctl(_epfd, EPOLL_CTL_ADD, client_fd, &ev);
```

---

## Today's Session — epoll.cpp recap

You built a complete epoll server from scratch. Here is the full picture of what each line does:

```
epoll_create(1024)              → create the watch list (empty)
socket()                        → create the server socket (blank)
bind()                          → claim port 9090
listen()                        → start accepting connections

epoll_event ev                  → sticky note: watch server_fd for EPOLLIN
epoll_ctl(ADD, server_fd)       → hand the note to epoll

epoll_wait() loop:
  n = how many fds are ready right now
  for each ready fd:
    if fd == server_fd:
      accept()                  → get new client fd
      epoll_ctl(ADD, client_fd) → add client to the watch list too
    else:
      recv()                    → read what client sent
      if 0 or -1 → close()     → client disconnected or error
      else → print it
```

### The two-path rule

Every fd that enters the server exits through one of two paths:

| Path | Trigger | Action |
|---|---|---|
| New client | `server_fd` fires | `accept()` → `epoll_ctl(ADD, client_fd)` |
| Client data / disconnect | `client_fd` fires | `recv()` → `close()` if 0 or -1 |

### What your epoll.cpp is missing vs webserv

| Feature | epoll.cpp | webserv |
|---|---|---|
| `fcntl(O_NONBLOCK)` after accept | ❌ | ✅ |
| `epoll_ctl(DEL)` before close | ❌ | ✅ |
| Error checks on accept/recv | ❌ | ✅ |
| HTTP response | ❌ just prints | ✅ full HTTP/1.1 |
| Multiple ports | ❌ one port | ✅ from config file |

These are the exact gaps between a learning sandbox and a production server.

---
