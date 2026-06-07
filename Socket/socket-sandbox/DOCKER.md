# Docker — Linux Sandbox for epoll

epoll is Linux-only — it does not exist on macOS. Use this Docker setup to compile and run any `.cpp` file that uses `epoll` inside a real Ubuntu 22.04 container.

---

## Setup (once)

```bash
cd Socket
bash docker_run.sh build
```

---

## Commands

```bash
# compile + run a file inside Linux
bash docker_run.sh run <file.cpp>

# open a bash shell inside the container
bash docker_run.sh shell

# rebuild the image
bash docker_run.sh build
```

---

## Examples

```bash
bash docker_run.sh run epoll.cpp
bash docker_run.sh run ft_epoll.cpp
bash docker_run.sh run ft_epoll_create.cpp
```

---

## How it works

- Base image: `ubuntu:22.04` — same as the 42 eval machine
- `Socket/` folder is **mounted** into the container at `/sandbox`
- Any file you edit on your Mac is instantly available inside
- Container is destroyed after each run (`--rm`) — no state kept
- Port `9090` is forwarded so `nc localhost 9090` works from your Mac

---

## File structure

```
Socket/
├── Dockerfile          ← defines the Ubuntu image
├── docker_run.sh       ← helper script (build / run / shell)
└── *.cpp               ← your sandbox files (mounted into container)
```
