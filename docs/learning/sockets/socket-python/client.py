import socket

# ─────────────────────────────────────────────────────────────
# STEP 1 — socket()
# Same as the server: ask the OS for a network endpoint fd
# socket(AF_INET, SOCK_STREAM, 0) — IPv4 TCP socket
# The client does NOT call bind() — the OS will automatically
# assign a random free port above 1024 when connect() is called
# That random port becomes the client side of the 4-tuple:
#   127.0.0.1 : <random>  →  127.0.0.1 : 3000
# ─────────────────────────────────────────────────────────────
client_socket = socket.socket()

# ─────────────────────────────────────────────────────────────
# STEP 2 — connect()
# Tell the kernel: "initiate a TCP connection to this server"
# The kernel sends a SYN packet → server replies SYN-ACK → client ACK
# That is the TCP 3-way handshake — all done inside connect()
# After connect() returns: the connection is established
# The server's accept() unblocks at the same moment
# ─────────────────────────────────────────────────────────────
client_socket.connect(('localhost', 3000))

# ─────────────────────────────────────────────────────────────
# STEP 3 — send() / recv() loop
# input() — read a line from the user (blocks until Enter)
# .encode() — convert string → bytes (the network only speaks bytes)
# send() — push bytes into kernel's TCP send buffer
#   kernel handles delivery, retransmission, ordering
# recv(1024) — block until the server sends a response
# .decode() — convert the raw bytes back to a readable string
# ─────────────────────────────────────────────────────────────
while True:
    msg = input("You: ")
    client_socket.send(msg.encode())
    response = client_socket.recv(1024).decode()
    print("Server:", response)

# Note: no close() here — the loop runs forever (Ctrl+C to exit)
# In production you would catch KeyboardInterrupt and call
# client_socket.close() to send a clean TCP FIN to the server
