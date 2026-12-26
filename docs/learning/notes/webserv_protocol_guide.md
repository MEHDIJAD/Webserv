# Webserv Protocol Guide & Core Documentation

## Which HTTP Version are we building?

We are building a hybrid that is primarily **HTTP/1.1** with backward compatibility for HTTP/1.0.

The 42 subject states: *"The HTTP 1.0 is suggested as a reference point, but not enforced."* However, building a pure HTTP/1.0 server in 2026 is a bad idea for your career. We will build an **HTTP/1.1** server for exactly three reasons:

1.  **Persistent Connections (Keep-Alive):** In HTTP/1.0, the server closes the TCP socket after *every single request*. In HTTP/1.1, the connection stays open (`Connection: keep-alive`), allowing the browser to fetch the HTML, CSS, and JS over the same socket. **Learning to manage long-lived states across a single socket using `epoll` is the entire point of the project.**
2.  **Chunked Transfer Encoding:** HTTP/1.1 introduced `Transfer-Encoding: chunked`. This is how you upload or download massive files (like gigabyte-sized videos) without loading the entire file into RAM first. **This is a mandatory requirement for the `webserv` evaluation.** You cannot pass without it.
3.  **Virtual Hosting (`Host` header):** HTTP/1.1 made the `Host` header mandatory. Without the `Host` header, an Nginx-style server cannot host multiple website domains on the same IP address/port. **Because the subject requires Nginx-style `server_name` routing, HTTP/1.1 is structurally required.**

---

## 📚 The Top 7 "Holy Grail" Documents We Will Follow

To build this accurately, we cannot guess how HTTP works. We must read the actual engineering blueprints that created the internet: The RFCs (Request for Comments) published by the IETF, alongside the foundational documentation for Linux network programming.

Whenever we get stuck, these are the **Top 7 Core Documents** we will deeply search:

### 1. [RFC 9112: HTTP/1.1 Message Syntax and Routing](https://www.rfc-editor.org/rfc/rfc9112.html)
*(Obsoletes the older RFC 7230 and RFC 2616)*
*   **What it does:** The absolute Bible of how an HTTP message is structured as bytes on the wire.
*   **Why we need it:** This tells us exactly how to parse the Request Line (`GET /index.html HTTP/1.1\r\n`), how to parse Headers, and how to identify when the headers end and the body begins (the double `\r\n\r\n`).
*   **Deep Search Target:** We will use this specifically to perfectly implement the **Chunked Transfer Decoder** required for large file uploads.

### 2. [RFC 9110: HTTP Semantics](https://www.rfc-editor.org/rfc/rfc9110.html)
*(Obsoletes the older RFC 7231)*
*   **What it does:** The dictionary of what HTTP actually *means*. It defines the Methods (GET, POST, DELETE) and the exact rules for Status Codes (200 OK, 404 Not Found, 502 Bad Gateway).
*   **Why we need it:** When a user sends a POST request without a `Content-Length`, what should we do? Look at RFC 9110. It tells us we must instantly return a `411 Length Required`. When a user requests a method we don't support, we return `405 Method Not Allowed`.
*   **Deep Search Target:** We will use this to build our **HTTP Router and Error Generator** to ensure our server responds exactly like a real production server.

### 3. [RFC 3875: The Common Gateway Interface (CGI) Version 1.1](https://www.rfc-editor.org/rfc/rfc3875.html)
*   **What it does:** The blueprint for how a Web Server talks to an external script (like Python or PHP).
*   **Why we need it:** The hardest engineering part of the project is the CGI execution. This RFC explicitly lists the exact **META-VARIABLES** (Environment Variables) the web server must dynamically create before it calls `fork()` and `execve()`.
*   **Deep Search Target:** We will use this to know exactly how to map HTTP Headers like `Content-Type` into CGI variables like `CONTENT_TYPE` and `HTTP_CONTENT_TYPE`, and how the `stdin`/`stdout` pipes must behave so the PHP interpreter doesn't freeze.

### 4. [RFC 3986: URI Generic Syntax](https://www.rfc-editor.org/rfc/rfc3986.html)
*   **What it does:** Defines exactly how URLs (Uniform Resource Identifiers) are structured.
*   **Why we need it:** When a browser requests `GET /path/to/file%20name?query=1 HTTP/1.1`, you must accurately separate the path from the query parameters, and decode the `%20` back into a space. This RFC defines the reserved characters and decoding rules.
*   **Deep Search Target:** We will use this to build a secure **URI Decoder** that strips queries and fragments (`#`) before passing paths to `open()`.

### 5. [NGINX Official Documentation (Core & HTTP Modules)](https://nginx.org/en/docs/)
*   **What it does:** The actual user manual for NGINX, the software our project mimics.
*   **Why we need it:** The 42 subject explicitly states: *"If you have a question about a specific behaviour, you can compare your program’s behaviour with NGINX’s."*
*   **Deep Search Target:** When writing our Configuration Parser (Module 1), we will look at how NGINX handles `server_name`, `error_page`, and `client_max_body_size` directives to ensure our own C++ structures mirror reality.

### 6. [Beej's Guide to Network Programming](https://beej.us/guide/bgnet/)
*   **What it does:** The gold standard, absolute authority for POSIX Socket Programming in C/C++.
*   **Why we need it:** To understand the exact difference between `bind()`, `listen()`, and `accept()`, and how to properly initialize the `sockaddr_in` structures.
*   **Deep Search Target:** We will use Beej's guide to build the **Socket Orchestrator (Module 2)** correctly, ensuring we support `SO_REUSEADDR` to prevent the dreaded "Address already in use" errors during server restarts.

### 7. [The Linux `epoll(7)` (or `poll(2)`) man page](https://man7.org/linux/man-pages/man7/epoll.7.html)
*   **What it does:** The low-level Linux manual for event-driven I/O multiplexing.
*   **Why we need it:** Since we are strictly forbidden from blocking I/O, `epoll` (or `poll` on MacOS) is the heart of our entire State Machine. We must know the difference between Level-Triggered and Edge-Triggered behavior (`EPOLLET`).
*   **Deep Search Target:** We will read this to construct our **Main Event Loop**, specifically researching how to handle `EPOLLIN` (ready to read from socket), `EPOLLOUT` (ready to send to socket), and `EPOLLRDHUP`/`EPOLLERR` (when a client randomly disconnects).

---

### 💡 How We Will Use Them in Code Gear-1:
During **Phase 4 (HTTP Request Parser)** and **Phase 5 (HTTP Response Builder)**, I will actively quote these RFCs in the code comments to justify why we are parsing the bytes in a specific way. This ensures your server is 100% compliant and will not crash during the evaluation.
