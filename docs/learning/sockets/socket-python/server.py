import socket

# ─────────────────────────────────────────────────────────────
# STEP 1 — socket()
# Ask the OS: "give me a network endpoint I can use"
# Returns a file descriptor (just a number, e.g. fd=4)
# Under the hood: socket(AF_INET, SOCK_STREAM, 0)
#   AF_INET   = use IPv4
#   SOCK_STREAM = use TCP (reliable, ordered, connection-based)
# The socket exists in the kernel — we just hold the fd ticket
# ─────────────────────────────────────────────────────────────
server_socket = socket.socket()

# ─────────────────────────────────────────────────────────────
# STEP 2 — bind()
# Claim a specific address and port on this machine
# "I want to own port 3000 on localhost (127.0.0.1)"
# Without this the OS would assign a random port — useless for
# a server because clients need to know WHERE to knock
# bind() fails if another process already owns that port
# ─────────────────────────────────────────────────────────────
server_socket.bind(('localhost', 3000))

# ─────────────────────────────────────────────────────────────
# STEP 3 — listen()
# Tell the kernel: "start accepting connection requests on this socket"
# The argument (1) is the backlog — how many pending connections
# the kernel will queue while we are busy (before dropping new ones)
# After this call the socket is in LISTEN state
# The server is not blocked yet — it just flips a flag in the kernel
# ─────────────────────────────────────────────────────────────
server_socket.listen(1)

print("Server is listening on port 3000...")

# ─────────────────────────────────────────────────────────────
# STEP 4 — accept()
# THIS is where the server actually blocks and waits
# The kernel wakes us up when a client calls connect()
# accept() pops one connection off the backlog queue and returns:
#   conn — a BRAND NEW socket fd dedicated to this one client
#   addr — the client's (IP, port) 4-tuple
# The original server_socket stays open to accept MORE clients
# conn and server_socket are two different fds
# ─────────────────────────────────────────────────────────────
conn, addr = server_socket.accept()
print(f"Connected with {addr}")

# ─────────────────────────────────────────────────────────────
# STEP 5 — recv() / send() loop
# Now we have a dedicated connection fd (conn)
# recv(1024) — ask kernel: "give me up to 1024 bytes the client sent"
#   blocks until data arrives (or connection closes)
#   returns b"" (empty bytes) when client disconnected → break
# .decode() — converts raw bytes → Python string (UTF-8)
# send() — push bytes into the kernel's send buffer
#   kernel handles the actual TCP transmission
# .encode() — converts Python string → raw bytes for the wire
# ─────────────────────────────────────────────────────────────
while True:
    data = conn.recv(1024).decode()
    if not data:        # client closed the connection → recv returns ""
        break
    print("Client:", data)
    conn.send(f"Received: {data}".encode())

# ─────────────────────────────────────────────────────────────
# STEP 6 — close()
# Release the fd back to the OS
# Sends a FIN packet to the client (TCP teardown)
# Without this: fd leak — the OS keeps the socket open forever
# ─────────────────────────────────────────────────────────────
conn.close()
