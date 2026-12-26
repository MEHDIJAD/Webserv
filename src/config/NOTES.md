# Webserv Development Notes

## Variables & Concepts

### 1. `max_body_size`
*   **What it represents:** The "Security Guard" of the server's memory. It defines the maximum number of bytes (e.g., `10485760` for `10m`) the server is willing to accept in an HTTP request body.
*   **Source:** Parsed from the `client_max_body_size` directive in the configuration file (`ServerConfig`).
*   **Usage in `HttpParser`:**
    *   **Optimization Check:** During header parsing, if `Content-Length` exceeds `max_body_size`, the parser stops immediately and sets `error_code = 413` (Payload Too Large).
    *   **Chunked Decoding:** For chunked requests (where `Content-Length` is unknown), the parser monitors the total decoded size and triggers `413` if it exceeds the limit.
*   **Why it matters:** Prevents Denial of Service (DoS) attacks where a malicious user tries to crash the server by sending an excessively large file that exhausts the RAM.

### 2. `server_name` (The Virtual Host Key)

**What it represents:** 
It's the **domain name** (like `site1.local` or `google.com`) associated with a specific `server {}` block in your config file.

**Where you will use it:**
You will use it during the **Virtual Hosting** stage (Phase 3). 
*   **The Problem:** Imagine you have two server blocks in your config, both listening on port 8080.
    *   Block A: `server_name site1.com;`
    *   Block B: `server_name site2.com;`
*   **The Solution:** When a request comes in on port 8080, Ayman's code doesn't know which block to use. You (Mehdi) must parse the `Host` header from the request (e.g., `Host: site2.com`).
*   **The Logic:** You compare the `Host` header from the `HttpRequest` to the `server_name` in each `ServerConfig`. If they match, you've found the right "Virtual Host."

**Why it matters:**
This allows a single web server running on one machine (one IP/port) to host hundreds of different websites. Without it, you would need a different IP address for every single site.

## Data Structures Reference

### ServerConfig Struct
| Field | Type | Description | Default / Example |
| :--- | :--- | :--- | :--- |
| `host` | `std::string` | The IP address the server binds to. | `"0.0.0.0"` (all interfaces) |
| `port` | `int` | The network port to listen on. | `8080` |
| `server_name` | `std::string` | Domain name used for Virtual Hosting. | `"site1.local"` |
| `error_pages` | `std::map<int, std::string>` | Custom HTML paths for specific HTTP errors. | `{404: "./www/404.html"}` |
| `max_body_size` | `size_t` | Max bytes allowed in a request body (POST/PUT). | `1048576` (1MB) |
| `locations` | `std::vector<LocationBlock>` | Routing rules, **sorted longest-prefix FIRST**. | `[loc1, loc2, ...]` |

### 3. `prefix` (The Routing Key)

**What it represents:**
In your `LocationBlock`, the `prefix` is the **URI string** that tells the server: *"If a request URL starts with this string, use these rules."*

**The Algorithm: Longest-Prefix Match**
This is the heart of Nginx-style routing. When a request comes in, the server compares the request URI against all available `prefix` strings.

**Example:**
Imagine your config has these three locations:
1. `location /` (prefix: `/`)
2. `location /images/` (prefix: `/images/`)
3. `location /images/icons/` (prefix: `/images/icons/`)

If a user requests `GET /images/icons/star.png`:
*   All three prefixes match the start of the URI.
*   **The winner:** `/images/icons/` because it is the **longest** matching string. It is the most specific.

**Why it matters:**
This allows you to have general rules for your whole site (in `/`) but very specific rules for certain folders (like different permissions or CGI for `/cgi-bin/`).

### 4. `methods` (The Permission Guard)
*   **What it represents:** A list of allowed HTTP methods (e.g., `GET`, `POST`, `DELETE`).
*   **Usage:** Used to enforce **405 Method Not Allowed** if a client uses an unauthorized method.

### 5. `root` vs `index` (The File Resolvers)
*   **`root`:** The base directory on disk for this location.
*   **`index`:** The default file to serve if a directory is requested (e.g., `index.html`).

### 6. `autoindex` (The Directory Browser)
*   **What it represents:** A boolean flag (`on`/`off`).
*   **Usage:** If `on`, the server generates a directory listing if the `index` file is missing.

### 7. `cgi_ext` & `cgi_binary` (Dynamic Content)
*   **`cgi_ext`:** The extension (e.g., `.php`) that triggers CGI.
*   **`cgi_binary`:** The path to the executable (e.g., `/usr/bin/php-cgi`) that runs the script.

### 8. `upload_store` (The Destination)
*   **What it represents:** The directory where uploaded files are saved.

### 9. `redirect_url` & `redirect_code` (Traffic Controller)
*   **What it represents:** Used for `return` directives.
*   **Usage:** Sends a **301/302** redirect to the browser.

## Data Structures Reference (Summary)

### ServerConfig Struct
| Field | Type | Description |
| :--- | :--- | :--- |
| `host` | `std::string` | IP to bind to (`"0.0.0.0"`). |
| `port` | `int` | Network port (`8080`). |
| `server_name` | `std::string` | Virtual Host domain name. |
| `error_pages` | `std::map<int, string>` | Map of status code to HTML path. |
| `max_body_size` | `size_t` | Max bytes for POST bodies. |
| `locations` | `std::vector<Loc>` | Sorted routing rules. |

### LocationBlock Struct
| Field | Type | Description |
| :--- | :--- | :--- |
| `prefix` | `std::string` | The URI match key (e.g., `"/images/"`). |
| `methods` | `std::vector<string>` | Allowed methods (GET, POST, DELETE). |
| `root` | `std::string` | Root directory on disk. |
| `autoindex` | `bool` | Directory listing toggle. |
| `index` | `std::string` | Default file for directories. |
| `upload_store` | `std::string` | Upload destination path. |
| `cgi_ext` | `std::string` | Extension for CGI (e.g., `.php`). |
| `cgi_binary` | `std::string` | Path to CGI interpreter. |
| `redirect_url` | `std::string` | Redirect destination URL. |
| `redirect_code` | `int` | Redirect status code (301/302). |

## Class Reference: `ConfigParser`

| Method | Access | Purpose |
| :--- | :--- | :--- |
| `parse(path)` | **Public** | The main entry point. Opens the file and returns all `ServerConfig`s. |
| `parseServerBlock(...)` | Private | Parses directives inside `server { ... }`. |
| `parseLocationBlock(...)` | Private | Parses directives inside `location { ... }`. |
| `parseBodySize(str)` | Private | Converts `"10m"`/`"1k"` strings into raw bytes (`size_t`). |
| `validateConfigs(...)` | Private | Final safety check for duplicate ports or missing directives. |

## Key Logic Blocks Explained

### 1. `if (line.empty() || line[0] == '#') continue;` (The Trash Filter)
*   **Purpose:** To skip over lines that contain no data for the server.
*   **`line.empty()`:** Ignores blank lines used for spacing in the `.conf` file.
*   **`line[0] == '#'`:** Ignores **comments** (human notes).
*   **`continue;`:** Immediately jumps to the next iteration of the loop, preventing the parser from trying to process the line.
*   **Why it matters:** Ensures the parser doesn't crash or throw "unknown directive" errors when it sees spaces or human notes.

### 2. `trim` (The "Search and Slice" Logic)
*   **Purpose:** To strip leading and trailing whitespace so the parser sees only the relevant content.
*   **How it works:**
    1.  **Define Whitespace:** It looks for ` ` (space), `\t` (tab), `\r` (carriage return), and `\n` (newline).
    2.  **Find Start:** It scans from left-to-right to find the first character that is *not* whitespace.
    3.  **Find End:** It scans from right-to-left to find the last character that is *not* whitespace.
    4.  **Slice:** It returns a `substr` (substring) of exactly what is between those two points.
*   **Why it matters:** It makes your parser "Input-Independent," meaning it handles any level of indentation or trailing spaces without failing.

### 3. `std::stringstream` (The Word-Splitter)
*   **Purpose:** To easily extract individual words (tokens) from a single line of text.
*   **The `>>` Operator:** This operator automatically skips any amount of whitespace (spaces or tabs) and grabs the next "word" until it hits more whitespace.
*   **Example:** For a line like `  listen    8080; `, the first `ss >> key` gets `"listen"` and the second `ss >> val` gets `"8080;"`.
*   **Why it matters:** It makes parsing very robust because it doesn't care about the number of spaces or tabs the user put in the config file.

### 3. `parseBodySize` (The Unit Converter)
*   **Purpose:** Converts human-readable size strings (like `"10M"`, `"500K"`) into raw bytes (`size_t`).
*   **Logic:**
    *   **Suffix Detection:** Checks the last character for 'M' (Megabytes) or 'K' (Kilobytes).
    *   **Multiplication:** Multiplies the numeric part by 1,048,576 for 'M' or 1,024 for 'K'.
    *   **Raw Bytes:** If no suffix is found (just digits), it returns the number as-is.
    *   **Default:** Returns 1MB (1,048,576 bytes) if the input is empty.
*   **Why it matters:** Ensures `client_max_body_size` is stored as a precise byte count, making it easy to compare against the `Content-Length` of incoming requests.

### 4. The "Brace Hunter" (Multi-line & Security Hunter)
*   **Purpose:** To handle configuration files where the opening brace `{` is on a different line than the `server` or `location` keyword.
*   **How it works (The 3-Step Hunt):**
    1.  **Check Same Line:** First, it uses `stringstream` to see if `{` exists immediately after the keyword.
    2.  **Hunt Next Lines:** If missing, it enters a `while(getline)` loop to search subsequent lines, skipping empty lines and comments.
    3.  **Strict Enforcement:** If it finds a different word (like `root` or `listen`) before finding `{`, it triggers a syntax error (`exit(1)`).
*   **Why it matters:** It makes the parser "Bulletproof" against different formatting styles and ensures that `parseServerBlock` or `parseLocationBlock` only start when the scope is officially opened.
*   **Implemented in:** `parse()` (for servers) and `parseServerBlock()` (for locations).

### 5. `methods` (The Multi-Method Loop)
*   **Purpose:** To allow a single location to support multiple HTTP methods (e.g., `GET POST DELETE`).
*   **How it works:** It uses a `while (ss >> m)` loop to extract every word after the `methods` keyword until the end of the line.
*   **Logic:**
    ```cpp
    while (ss >> m) {
        // Strip semicolon if present
        loc.methods.push_back(m);
    }
    ```
*   **Why it matters:** Real-world locations often need to both "serve" files (GET) and "receive" uploads (POST). Restricting a block to one method would make the server too rigid and break the requirements of the 42 evaluation.

### 6. `return` (The Redirection Logic)
*   **Purpose:** To tell the browser to jump to a different URL instead of serving a file from the current location.
*   **How it works:** It parses two values: an HTTP status code (usually 301 or 302) and a destination URL string.
*   **Logic:**
    ```cpp
    ss >> loc.redirect_code >> loc.redirect_url;
    ```
*   **Why it matters:** Essential for website maintenance and URL management. If Youssef's Router sees these values are set (not 0), it ignores the `root` and `index` and immediately sends a redirection response to the client.

### 7. `validateConfigs` (The Safety Inspector)
*   **Purpose:** To perform a final logical audit on all parsed server blocks before the program starts.
*   **Key Checks:**
    1.  **Duplicate Detection:** Checks if two server blocks are trying to use the same `port` with the same `server_name`. This prevents "Address already in use" errors during networking setup.
    2.  **Required Fields:** Ensures mandatory settings (like a valid port > 0) are present in every server block.
*   **Why it matters:** It provides "Fail-Fast" behavior. Instead of the server crashing or behaving weirdly hours later, it catches human errors immediately at startup and gives a clear error message.
### 8. The "Iron Contract" Sort
*   **Purpose:** To sort all location blocks within a server by the length of their prefix, longest string first.
*   **The "Logic Machine" (Functor):** In C++98, we use a `struct` with an `operator()` to create a comparison rule.
    | Code Part | What it really means |
    | :--- | :--- |
    | `struct LocationSorter` | Building a "Comparison Machine." |
    | `bool operator()` | The "Start Button" that compares two items (A and B). |
    | `a.size() > b.size()` | The Rule: "Longer string wins and goes first." |
    | `LocationSorter()` | Handing an active machine to the algorithm. |

*   **Breaking down the Syntax:**
    `std::sort(configs[i].locations.begin(), configs[i].locations.end(), LocationSorter());`
    1.  **`configs[i]`**: Target the specific server block we are currently loop-processing.
    2.  **`.locations`**: Access the list of routing rules inside that server.
    3.  **`.begin() / .end()`**: "Bookmarks" that tell the algorithm exactly where the list starts and ends on the shelf.
    4.  **`LocationSorter()`**: The custom brain that decides the new order.

*   **How it works with YOUR code:**
...

    1.  **The "Duel":** `std::sort` picks two `LocationBlock` objects (A and B).
    2.  **The Custom Rule:** It calls your `LocationSorter` functor: `A.prefix.size() > B.prefix.size()`.
    3.  **The Swap:** If your rule returns **FALSE** (meaning B is longer than A), the computer swaps them.
    4.  **The Result:** Because we used **`>`**, the longest strings "float" to the top of the vector.
*   **Why it matters:** This is a crucial optimization for Youssef's Router. Since the blocks are sorted from most specific to least specific, the Router can simply perform a linear scan and stop at the very first match. This guarantees that a request for `/images/logo.png` matches the `/images/` block instead of the generic `/` block.

### 9. The Sorting Flow (Simple English)
1.  **The Manager (`for` loop):** Go through every server in the big list one by one.
2.  **The Target (`configs[i].locations`):** Open the specific server and look at its list of location rules.
3.  **The Boundaries (`.begin() / .end()`):** Mark the start and end of the list so we know where to stop.
4.  **The Organizer (`std::sort` + `LocationSorter`):** Re-arrange the list between those boundaries using the rule: **Longest text goes to the top.**
*   **The Goal:** To prevent "Generic" paths (like `/`) from matching a request that was meant for a "Specific" path (like `/images/`). By putting the long paths first, the Router always finds the best match first.

### 10. The Arguments of `std::sort`
The `std::sort` function in C++98 takes **exactly three arguments** to do its job: **The Where**, **The Until**, and **The How**.

#### Argument 1: `configs[i].locations.begin()` (The WHERE)
*   **Technical Term:** `First Iterator`
*   It points to the **very first element** in your list. It tells the algorithm where to start organizing.

#### Argument 2: `configs[i].locations.end()` (The UNTIL)
*   **Technical Term:** `Last Iterator`
*   It points to the "Finish Line"—the empty space immediately **after** the last element. It tells the algorithm where to stop.

#### Argument 3: `LocationSorter()` (The HOW)
*   **Technical Term:** `Comparator`
*   This is the "Custom Brain" or Logic Machine. Without this, `std::sort` would fail because it doesn't know how to compare two complex `LocationBlock` objects. This machine tells it: "Longer prefix wins."

#### Analogy: The Library
Imagine sorting a shelf of books by height:
1.  **begin:** Point to the **first book** on the left.
2.  **end:** Point to the **right wall** of the shelf.
3.  **Sorter:** Hand the librarian a **measuring tape** and say: "Taller books go on the left."

#### Summary Table
| Argument | Technical Term | Translation |
| :--- | :--- | :--- |
| **First** | `First Iterator` | Where do I start? |
| **Second** | `Last Iterator` | Where do I stop? |
| **Third** | `Comparator` | What is the rule? |

# Virtual Hosting & Port Sharing

This note explains how `webserv` handles multiple websites on the same port, based on the `en.subject.pdf` requirements.

## 1. The Core Concept
**Virtual Hosting** allows one physical server (your `webserv` program) to host multiple domains (e.g., `site1.com`, `site2.com`) using only **one IP and one Port**.

## 2. How it works in the Protocol
Even if multiple servers "listen" on port 8080, the HTTP/1.1 protocol requires a **`Host` Header**.

**Example Request:**
```http
GET /index.html HTTP/1.1
Host: site1.local:8080
```

## 3. The Server Logic
1.  **Ayman (Networking):** Binds to port `8080` once. He doesn't care about the website name yet.
2.  **Mehdi (Parser):** Reads the config and finds all `server_name` directives for that port.
3.  **Youssef (Router):** 
    *   Receives the request from Ayman.
    *   Reads the `Host` header.
    *   Matches `site1.local` against the `server_name` list from your parser.
    *   Selects the correct `ServerConfig` block.

## 4. Default Server Rule
If a request arrives on port 8080 but the `Host` header doesn't match any `server_name` in your config, the server must use the **first server block** defined for that port in the configuration file.

## 5. Why the Parser allows duplicate ports
Your parser should only throw an error if **BOTH** the Port and the `server_name` are identical. 
*   `listen 8080; server_name a.com;` + `listen 8080; server_name b.com;` = **VALID** (Virtual Hosting)
*   `listen 8080; server_name a.com;` + `listen 8080; server_name a.com;` = **INVALID** (Conflict)

