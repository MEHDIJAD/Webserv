# HTTP Request Parser Development Notes

## Prerequisite Reading Order
Before coding the parser, review these files to understand the data structures, interfaces, and utility tools available:

### 1. `include/WebservContracts.hpp`
*   **Role:** Defines the "Iron Contract" (shared data structures).
*   **Focus:** The `HttpRequest` struct. These are the fields you must populate.
*   **Key Fields:** `method`, `uri`, `headers` (must be lowercase), `body`, `is_complete`.

### 2. `src/parser/HttpParser.hpp`
*   **Role:** The class blueprint.
*   **Focus:** The `parse()` method signature and recommended private helpers (`parseRequestLine`, `parseHeaders`, `parseBody`, `unchunkBody`).

### 3. `include/const.hpp`
*   **Role:** Project-wide constants.
*   **Focus:** `CRLF` (`\r\n`), `CRLF2` (`\r\n\r\n`), and HTTP status codes (e.g., `STATUS_411`, `STATUS_413`).

### 4. `include/utils.hpp`
*   **Role:** C++98 helper functions.
*   **Focus:** `trim()`, `toLower()`, `stoi98()`, and `stoul98()`.

## Testing Fixtures
Example HTTP requests are available in this directory for local testing:
*   `GET.http`
*   `POST.http`
*   `DELETE.http`

## Key Variable Breakdown

### 1. `headers` (`std::map<string, string>`)
*   **What it is:** A dictionary (associative container) that stores HTTP header keys and values.
*   **Why map?** It allows for instant lookup (e.g., `headers["host"]`) without looping through a vector of strings.
*   **The Lowercase Rule (Iron Contract):** You MUST convert all keys to lowercase before storing them. This ensures consistency because HTTP headers are case-insensitive.
*   **Usage:** 
    *   **Parser:** To find `Content-Length` or `Transfer-Encoding`.
    *   **Router:** To handle Virtual Hosting (`Host` header).
    *   **CGI:** To generate environment variables for scripts.

### 2. Status Lights (`is_complete`, `error_code`, `server_idx`)
*   **`is_complete` (bool):** 
    *   **Purpose:** Signals that the request is fully parsed and ready for the Router.
    *   **Logic:** Set to `true` for GET/DELETE after headers, and for POST after the full body arrives.
*   **`error_code` (int):** 
    *   **Purpose:** Emergency brake for invalid requests.
    *   **Common Codes:** `400` (Syntax error), `411` (Missing length for POST), `413` (Body too large).
    *   **Impact:** If not `0`, the server skips routing and builds an error response immediately.
*   **`server_idx` (int):** 
    *   **Purpose:** Links the request to a specific `ServerConfig` block.
    *   **Logic:** Determined by matching the `Host` header against `server_name` entries in the config vector.

### 3. `server_idx` (The Coordinate Concept)
*   **The Problem:** A single server can host multiple websites (Virtual Hosting). Each website (e.g., `site1.com` vs `site2.com`) has different rules for body size, allowed methods, and root directories.
*   **The Solution:** The Parser acts as a "GPS." It reads the `Host` header from the request, finds the matching server block in the configuration list, and saves that position as the `server_idx`.
*   **Example:**
    *   If `Host: site2.com` matches the 2nd server in the config vector, the Parser sets `request.server_idx = 1`.
*   **Why it's a "Lifesaver":** It tells the Router and Executor exactly which rulebook to use without them having to re-search the configuration. It is the "Anchor" that links a raw request to its specific configuration.

### 4. `recv_buffer` (The Waiting Room)
*   **What it is:** A `std::string` inside the `ClientData` struct that stores raw bytes arriving from the network.
*   **The Workflow:**
    1.  **Ayman** appends new bytes to this buffer using `recv()`.
    2.  **Mehdi** reads from this buffer to fill the `HttpRequest`.
    3.  **Crucial:** Once data is successfully parsed, it should be removed from the `recv_buffer` to clear space for new data.

### 5. `ClientState` (The State Machine Chapters)
*   **Purpose:** To track the progress of a request in a non-blocking environment.
*   **READING_HEADERS:** The initial state. The parser is looking for the `\r\n\r\n` boundary.
*   **READING_BODY:** The second state. The parser is collecting bytes based on `Content-Length` or de-chunking.
*   **Transitions:** The Parser informs the Server when to "flip the chapter" (e.g., from headers to body) once specific milestones are met.

## The Big Picture (The Restaurant Analogy)
To understand the data flow, imagine the server as a busy restaurant:

1.  **Ayman (The Waiter):** Receives raw noise (network bytes) and writes it into a notebook (**`recv_buffer`**). He doesn't understand what it means.
2.  **Mehdi (The Order-Taker):** You look at the `recv_buffer` and fill out the official **`HttpRequest`** form. You extract the `method`, `uri`, and `headers`.
3.  **The "Iron Contract":** Once the form is fully filled, you set **`is_complete = true`**.
4.  **Youssef (The Chef):** He sees the `true` flag, takes your form, and uses the **`uri`** and **`server_idx`** to find the correct file on disk to prepare the response.

### Data Path Visualization
| Component | Action | Role |
| :--- | :--- | :--- |
| **Ayman** | `recv()` | Appends raw bytes to **`recv_buffer`**. |
| **Mehdi** | **`HttpParser`** | **Moves data from `recv_buffer` into `HttpRequest`.** |
| **Youssef** | `Router` | Reads **`HttpRequest`** to decide what to serve. |
| **Ayman** | `send()` | Delivers the final response to the client. |

> **Key Takeaway:** You (the Parser) are the "Translator." You turn a messy raw string into an organized C++ object.

## Networking Realities

### 1. `recv_buffer` Ownership
*   **One Buffer Per Client:** The `recv_buffer` belongs to only one client. Ayman maintains a map of `ClientData` structs, one for every connected socket.
*   **No Data Mixing:** When `parse()` is called, you are only looking at the data for the current client. You don't need to worry about other users' data leaking into this string.

### 2. Error 411: Length Required
*   **The Protocol Rule:** For `POST` requests, the client MUST define the end of the body via `Content-Length` or `Transfer-Encoding: chunked`.
*   **The Problem:** Without these, the server doesn't know if the transmission is finished or just slow.
*   **The Logic:** If a `POST` arrives without either header, set `error_code = 411` and `is_complete = true` immediately. Do not wait for data that has no defined end.

## String Reading Tools (C++98)
To process the `recv_buffer`, you have three primary strategies:

1.  **The "Slice and Dice" (Best for Headers):**
    *   Use `.find()` to locate a boundary (like `\r\n`) and then `.substr()` to cut it out.
    *   **Logic:** Everything from index 0 to that `\r\n` is your target (e.g., Request Line or a single Header).
2.  **The "Word Splitter" (Best for the First Line):**
    *   Once a line is sliced out, put it into a `std::stringstream`.
    *   **Logic:** Use `ss >> method >> uri >> version;` to extract the three components of the first line instantly.
3.  **The "Byte Scanner" (Best for the Body):**
    *   Treat the string like a character array using `buffer[i]`.
    *   **Logic:** Once you know the `Content-Length`, you can grab exactly that many bytes starting from the index immediately following the `\r\n\r\n` marker.
When Ayman calls recv(fd, buf, size, 0), the computer just grabs whatever is currently
  waiting on the wire and hands it to him. It doesn't know the difference between a header and
  a body.

  So, your recv_buffer string will look like this (all mixed together):
  "POST /upload HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nhello"

  Two things you must remember:

   1. It is a Stream: The first line, the headers, and the body all arrive in that same string.
      You have to find the "Borders" yourself.
   2. It might be Partial: Because the network is unpredictable, recv_buffer might contain
      "POST /upload HT" and nothing else. Your code must be able to say: "I don't see the full
      line yet, I'll stop and wait for Ayman to call me again when more bytes arrive."
