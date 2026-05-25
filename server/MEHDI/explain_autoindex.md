# generateAutoindex() — Full Explanation

For team presentation. Format: logic → abstraction → line by line → real example → eval questions.

---

## Table of Contents

- [Logic — What is the job of this function?](#logic--what-is-the-job-of-this-function)
- [Abstraction — The big picture](#abstraction--the-big-picture)
- [One Level Only — How Navigation Works](#one-level-only--how-navigation-works)
- [Line by Line](#line-by-line)
- [One Entry — Step by Step](#one-entry--step-by-step)
- [Real Example — Full Directory](#real-example--full-directory)
- [What the Output Looks Like](#what-the-output-looks-like)
- [CSS — What it Does](#css--what-it-does)
- [Function Prototypes — Full Reference](#function-prototypes--full-reference)
- [Key C Functions](#key-c-functions)
- [Eval Questions](#eval-questions)

---

## Logic — What is the job of this function?

When a browser does `GET /browse/` and there is no `index.html` in that directory,
instead of returning 404 the server generates an **HTML page listing all the files
in that directory** — like a file explorer in the browser.

This is what nginx calls `autoindex on`. The function's only job is:

> "Open a directory on disk → read every file/folder inside → build an HTML table
> showing name, date, and size → return that HTML as a string."

---

## Abstraction — The big picture

```
Input:  dir_path = "./www/browse_files"   (where to look on disk)
        uri      = "/browse/"             (what URL to show in links)

Output: one big HTML string ready to be sent as the response body
```

Three phases inside the function:

```
Phase 1 — Open the directory
  opendir() → give me a handle to scan the folder

Phase 2 — Build the HTML
  ostringstream html → acts like a string builder
  Header: DOCTYPE + <title> + CSS table style + <h1>
  Loop:   readdir() → for each entry → one <tr> row per file
  Footer: close the table and body tags

Phase 3 — Return
  closedir() → release the directory handle
  html.str() → return the assembled HTML string
```

---

## One Level Only — How Navigation Works

`generateAutoindex` only ever reads **one directory level** — it is not recursive.

`readdir()` gives you filenames directly inside `dir_path`. It does not go inside subdirectories.
If it finds a folder like `images/`, it appears as a **clickable link** in the HTML — nothing more.

**The recursion is done by the browser + the server together, one request at a time:**

```
Step 1 — browser requests /browse/
          → server calls generateAutoindex("./www/browse_files", "/browse/")
          → readdir sees: ../   images/   photo.jpg   notes.md
          → returns HTML with those 4 entries, images/ is a link

Step 2 — user clicks images/
          → browser makes a new GET request: GET /browse/images/ HTTP/1.1
          → server calls generateAutoindex("./www/browse_files/images/", "/browse/images/")
          → readdir sees: ../   cat.jpg   dog.png
          → returns a new HTML page listing those 3 entries

Step 3 — user clicks ../ (go up)
          → browser makes GET /browse/
          → back to step 1
```

**Each click = one new HTTP request = one new call to `generateAutoindex`.**

The function itself is stateless — it does not know what page you came from, how deep you are,
or what is inside the subdirectories. It just opens one directory, lists it, and returns.

**Why not make it recursive?**
- The HTTP model is request/response — one request, one response
- A recursive listing of a large directory tree would be huge and slow
- nginx works the same way — `autoindex on` is always one level per request
- Clicking a link is the user's way of "drilling down" — that is the interface

**What makes the link point to the right place:**

For an entry named `images/` found while listing `/browse/`:
```
href = uri + name
     = "/browse/" + "images/"
     = "/browse/images/"
```
When the browser follows that link, it sends `GET /browse/images/` — the server's router
matches `/browse/` location block (longest prefix), resolves `./www/browse_files/images/`,
finds it is a directory, no index file, autoindex on → calls `generateAutoindex` again.

---

## Line by Line

```cpp
string Executor::generateAutoindex(const string &dir_path, const string &uri)
{
```
Function takes two strings:
- `dir_path` — the actual path on disk to open (e.g. `./www/browse_files`)
- `uri` — the URL path the client requested (e.g. `/browse/`) — used in links and title

---

```cpp
    DIR *dir = opendir(dir_path.c_str());
    if (!dir)
        return "";
```

`opendir()` is a C POSIX function — opens a directory and returns a `DIR*` handle
(like `fopen()` but for directories). `c_str()` converts the C++ string to a C string.

If it returns `NULL` (directory does not exist or no permission) → return empty string.
The caller (Ayman's dispatch) will handle this gracefully.

---

```cpp
    std::ostringstream html;
```

`ostringstream` is a string builder — like `cout` but writes to memory instead of the
terminal. Every `html << "something"` appends to an internal buffer. At the end,
`html.str()` returns the full assembled string. Much faster than `string +=` in a loop.

---

```cpp
    html << "<!DOCTYPE html><html><head><title>Index of " << uri << "</title>"
         << "<style>table{width:100%;border-collapse:collapse;font-family:monospace;}"
         << "th,td{padding:8px;text-align:left;border-bottom:1px solid #ddd;}</style>"
         << "</head><body><h1>Index of " << uri << "</h1><hr>"
         << "<table><tr><th>File Name</th><th>Last Modified</th><th>Size</th></tr>";
```

Building the HTML header in one block:
- `<!DOCTYPE html>` → tells the browser this is HTML5
- `<title>Index of /browse/</title>` → tab title in browser
- `<style>` → inline CSS to make the table look clean (monospace font, borders)
- `<h1>Index of /browse/</h1>` → visible page heading
- `<hr>` → horizontal line separator
- `<table>` with three column headers: File Name, Last Modified, Size

`uri` is injected twice — once in the `<title>`, once in the `<h1>`.

---

```cpp
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
    {
```

`readdir()` reads one entry at a time from the open directory handle.
Returns a pointer to a `dirent` struct (directory entry). Returns `NULL` when done.

`dirent` struct contains two fields we use:
- `d_name` → the file or folder name as a C string
- `d_type` → the type: `DT_DIR` (directory), `DT_REG` (regular file), etc.

The `while` loop reads one entry per iteration until `NULL`.

**IMPORTANT — readdir order is NOT alphabetical.**
`readdir` returns entries in the order they exist on the filesystem (inode order on ext4).
Not alphabetical. Not by date. Not by size. Just whatever order the kernel gives them.
If asked at eval: "The order depends on the filesystem — we don't sort."

---

```cpp
        string name = entry->d_name;
        if (name == ".")
            continue;
```

`d_name` gives the entry name as a C string, stored in a C++ string.

Every directory always contains two special hidden entries:
- `.` → the directory itself (current dir)
- `..` → the parent directory

We skip `.` — no point showing a link to the current page.
We keep `..` so the user can navigate up. It gets special treatment in the date step.

---

```cpp
        string full_path = dir_path;
        if (full_path[full_path.size() - 1] != '/')
            full_path += "/";
        full_path += name;
```

Build the full filesystem path to this entry so we can call `stat()` on it.

**Why the slash check?**
`dir_path` might or might not end with `/`. We do not know. So we check the last character.
If it's not `/`, we add one, then append the name.

**Example:**
```
dir_path = "./www/browse_files"     (no trailing slash)
name     = "photo.jpg"

full_path = "./www/browse_files"    → check last char = 's' ≠ '/' → add "/"
full_path = "./www/browse_files/"   → append "photo.jpg"
full_path = "./www/browse_files/photo.jpg"   ← correct path to pass to stat()
```

If `dir_path` was `"./www/browse_files/"` (already has slash):
```
last char = '/' → skip, do not add another
full_path = "./www/browse_files/photo.jpg"   ← same correct result, no double slash
```

---

```cpp
        struct stat s;
        stat(full_path.c_str(), &s);
```

`stat()` is a C POSIX function — fills a `stat` struct with metadata about a file:
- `s.st_mtime` → last modification time (as a Unix timestamp — seconds since 1970)
- `s.st_size` → file size in bytes
- `s.st_mode` → file type and permissions

We need this to show the date and size columns in the table.

---

```cpp
        char date_buf[128] = "-";
        if (name != "..")
        {
            struct tm *tm_ptr = localtime(&s.st_mtime);
            strftime(date_buf, sizeof(date_buf), "%d-%b-%Y %H:%M", tm_ptr);
        }
```

Format the last-modified timestamp as a human-readable date.

- `date_buf` starts as `"-"` — the default if we skip formatting
- `if (name != "..")` — we do not show a date for the parent directory `..` link
- `localtime(&s.st_mtime)` → converts the Unix timestamp (a single number) to a `struct tm`
  (broken-down time: separate fields for year, month, day, hour, minute, second)
- `strftime(buf, size, format, tm)` → formats the broken-down time into a readable string

The format `"%d-%b-%Y %H:%M"` produces: `13-May-2026 19:30`

| Format code | Meaning | Example |
|---|---|---|
| `%d` | Day of month, zero-padded | `08` |
| `%b` | Abbreviated month name | `Jun` |
| `%Y` | 4-digit year | `2026` |
| `%H` | Hour (24h), zero-padded | `14` |
| `%M` | Minutes, zero-padded | `30` |

---

```cpp
        string size_str = "-";
        if (entry->d_type == DT_DIR)
            name += "/";
        else
            size_str = itoa98((size_t) s.st_size);
```

Two decisions:

1. **Is it a directory?** (`DT_DIR`) → append `/` to the name so `images` shows as `images/`
   — keeps size as `"-"` (directories don't have a meaningful byte size to display)

2. **Is it a file?** → convert `s.st_size` (bytes, a number) to a string using `itoa98()`
   (our C++98 replacement for `std::to_string`, which is C++11)

---

```cpp
        html << "<tr><td><a href=\"" << uri;
        if (!uri.empty() && uri[uri.size() - 1] != '/')
            html << "/";
        html << name << "\">" << name << "</a></td>"
             << "<td>" << date_buf << "</td>"
             << "<td>" << size_str << "</td></tr>";
```

Build one `<tr>` (table row) for this entry. Three columns:

**Column 1 — Filename as a link:**
```
href = uri + name
     = "/browse/" + "photo.jpg"
     = "/browse/photo.jpg"

<a href="/browse/photo.jpg">photo.jpg</a>
```
The `uri[size-1] != '/'` check avoids double slash: if `uri = "/browse"` and name = `photo.jpg`,
we add `/` between them → `/browse/photo.jpg`, not `/browsephoto.jpg`.

**Column 2 — Date:**
```
<td>13-May-2026 19:30</td>    ← or "-" for ".."
```

**Column 3 — Size:**
```
<td>204800</td>    ← file: size in bytes
<td>-</td>         ← directory: dash
```

---

```cpp
    }
    closedir(dir);
```

The loop is done — all entries processed. `closedir()` releases the directory handle.
Same pattern as `fclose()` for files — `DIR*` is a raw C pointer so we close manually.

---

```cpp
    html << "</table><hr></body></html>";
    return html.str();
}
```

Close the HTML tags properly. `html.str()` returns the entire accumulated HTML string.
This string becomes `response.body` in the Executor and gets sent to the client.

---

## One Entry — Step by Step

**Scenario:** Directory `./www/public/` contains `uploads/` (a directory). We are processing that entry.

1. `entry = readdir(dir)` → returns the "uploads" entry
2. `name = entry->d_name` → `name = "uploads"`
3. `name == "."` → false → do not skip
4. `full_path = "./www/public"` → last char is not `/` → append `/` → `"./www/public/"`
5. Append name → `full_path = "./www/public/uploads"`
6. `stat("./www/public/uploads", &s)` → fills `s` with metadata (mtime, size, type)
7. `date_buf = "-"` (default)
8. `name != ".."` → true → call `localtime(&s.st_mtime)` → `strftime(...)` → `date_buf = "09-Jun-2026 10:15"`
9. `size_str = "-"` (default)
10. `entry->d_type == DT_DIR` → true → `name += "/"` → `name = "uploads/"`
11. Since it's a directory → size stays `"-"`
12. Build href: `uri = "/public/"`, last char is `/` → no extra slash added → href = `"/public/uploads/"`
13. Append to html:
    ```html
    <tr>
      <td><a href="/public/uploads/">uploads/</a></td>
      <td>09-Jun-2026 10:15</td>
      <td>-</td>
    </tr>
    ```
14. Loop → next entry

---

**Same scenario but with a file:** Processing `image1.jpg` (a regular file, 204800 bytes).

1. `name = "image1.jpg"`
2. Not `.` → continue
3. `full_path = "./www/public/uploads/image1.jpg"`
4. `stat(...)` → fills `s` (mtime, size=204800)
5. `date_buf = "09-Jun-2026 11:22"` (formatted mtime)
6. `entry->d_type == DT_DIR` → false → do NOT append `/` to name
7. `size_str = itoa98(204800)` → `size_str = "204800"`
8. Build href: `href = "/public/uploads/image1.jpg"`
9. Append to html:
    ```html
    <tr>
      <td><a href="/public/uploads/image1.jpg">image1.jpg</a></td>
      <td>09-Jun-2026 11:22</td>
      <td>204800</td>
    </tr>
    ```

---

## Real Example — Full Directory

**Directory on disk:** `./www/browse_files/`
```
./www/browse_files/
├── .                     ← always present, skipped
├── ..                    ← always present, kept — no date shown
├── notes.md              ← file, 1024 bytes
├── images/               ← directory
└── report.pdf            ← file, 51200 bytes
```

**readdir gives them in filesystem order** — NOT alphabetical. Could come out in any order.

**Final HTML table body:**
```html
<tr><td><a href="/browse/../">../</a></td>      <td>-</td>                    <td>-</td></tr>
<tr><td><a href="/browse/notes.md">notes.md</a></td><td>13-May-2026 19:30</td><td>1024</td></tr>
<tr><td><a href="/browse/images/">images/</a></td>  <td>12-May-2026 10:15</td><td>-</td></tr>
<tr><td><a href="/browse/report.pdf">report.pdf</a></td><td>10-May-2026 08:00</td><td>51200</td></tr>
```

**Order might be different on your machine** — readdir is filesystem-dependent.

---

## What the Output Looks Like

```html
<!DOCTYPE html>
<html>
<head>
  <title>Index of /browse/</title>
  <style>
    table { width: 100%; border-collapse: collapse; font-family: monospace; }
    th, td { padding: 8px; text-align: left; border-bottom: 1px solid #ddd; }
  </style>
</head>
<body>
  <h1>Index of /browse/</h1>
  <hr>
  <table>
    <tr><th>File Name</th><th>Last Modified</th><th>Size</th></tr>
    <tr><td><a href="/browse/../">../</a></td><td>-</td><td>-</td></tr>
    <tr><td><a href="/browse/images/">images/</a></td><td>13-May-2026 19:30</td><td>-</td></tr>
    <tr><td><a href="/browse/photo.jpg">photo.jpg</a></td><td>12-May-2026 10:15</td><td>204800</td></tr>
  </table>
  <hr>
</body>
</html>
```

---

## CSS — What it Does

```css
table {
    width: 100%;             /* table takes full page width */
    border-collapse: collapse; /* removes double borders between cells */
    font-family: monospace;  /* terminal-style font — columns align cleanly */
}

th, td {
    padding: 8px;            /* space inside each cell */
    text-align: left;        /* all text left-aligned (not centered) */
    border-bottom: 1px solid #ddd;  /* thin grey line below each row */
}
```

`border-collapse: collapse` — without this, every cell has its own border and they double up.
`monospace` — makes file sizes and dates align vertically because every character is same width.

---

## Function Prototypes — Full Reference

Every external function used in `generateAutoindex`. For each one: header, prototype, parameters, return value, and a small example.

---

### `opendir`

```c
#include <dirent.h>

DIR *opendir(const char *name);
```

**Parameters:**
- `name` — path to the directory as a C string

**Returns:**
- `DIR*` — a pointer to a directory stream (opaque handle)
- `NULL` on failure (directory doesn't exist, no permission)

**What `DIR*` is:**
An opaque C struct managed by the OS — you never look inside it.
You just pass it to `readdir()` and `closedir()`.

**Example:**
```c
DIR *dir = opendir("./www/browse_files");
if (!dir)
    return "";   // failed — stop here
```

**Why `c_str()`?**
`opendir` takes `const char*` (C string). Our `dir_path` is a C++ `string`.
`c_str()` returns a pointer to the internal C string buffer.

---

### `readdir`

```c
#include <dirent.h>

struct dirent *readdir(DIR *dirp);
```

**Parameters:**
- `dirp` — the `DIR*` handle from `opendir()`

**Returns:**
- `struct dirent*` — pointer to the next directory entry
- `NULL` when there are no more entries (end of directory)

**`struct dirent` fields we use:**

```c
struct dirent {
    char          d_name[256];  // filename as C string  (e.g. "photo.jpg")
    unsigned char d_type;       // entry type constant
    // ... other fields we don't use
};
```

**`d_type` constants:**

| Constant | Value | Meaning |
|---|---|---|
| `DT_REG` | 8 | Regular file |
| `DT_DIR` | 4 | Directory |
| `DT_LNK` | 10 | Symbolic link |
| `DT_UNKNOWN` | 0 | Type unknown (some filesystems) |

**Example:**
```c
struct dirent *entry;
while ((entry = readdir(dir)) != NULL)
{
    // entry->d_name  = "photo.jpg"
    // entry->d_type  = DT_REG
}
```

**IMPORTANT — order:**
`readdir` returns entries in filesystem order (inode order on ext4).
NOT alphabetical. NOT by date. The order is whatever the kernel gives.

---

### `closedir`

```c
#include <dirent.h>

int closedir(DIR *dirp);
```

**Parameters:**
- `dirp` — the `DIR*` handle to close

**Returns:**
- `0` on success
- `-1` on error

**Usage:**
Call after the `while` loop is done. Releases the directory handle.
Same pattern as `fclose()` for files — must always be called to avoid resource leak.

```c
closedir(dir);
```

We do not check the return value here — by the time we close, all data is already read.

---

### `stat`

```c
#include <sys/stat.h>

int stat(const char *pathname, struct stat *statbuf);
```

**Parameters:**
- `pathname` — path to the file or directory as a C string
- `statbuf` — pointer to a `struct stat` to fill with the metadata

**Returns:**
- `0` on success
- `-1` on error (file doesn't exist, no permission)

**`struct stat` fields we use:**

```c
struct stat {
    off_t  st_size;   // total size in bytes (only meaningful for regular files)
    time_t st_mtime;  // time of last modification (Unix timestamp — seconds since 1970-01-01)
    // ... many other fields (st_mode, st_uid, st_nlink, etc.) we don't use
};
```

**`time_t`** is just a `long` — the number of seconds since January 1, 1970 (Unix epoch).

**Example:**
```c
struct stat s;
stat("./www/browse_files/photo.jpg", &s);

// s.st_size  = 204800  (200 KB)
// s.st_mtime = 1715612100  (Unix timestamp → "13-May-2026 19:30" in local time)
```

**Why `c_str()` again:**
`stat` takes `const char*` — same reason as `opendir`.

---

### `localtime`

```c
#include <ctime>

struct tm *localtime(const time_t *timep);
```

**Parameters:**
- `timep` — pointer to a `time_t` (Unix timestamp) — we pass `&s.st_mtime`

**Returns:**
- `struct tm*` — pointer to a statically allocated broken-down time struct
  (the same static buffer is reused on every call — do not store the pointer)

**`struct tm` fields:**

```c
struct tm {
    int tm_sec;   // seconds [0-60]
    int tm_min;   // minutes [0-59]
    int tm_hour;  // hours [0-23]
    int tm_mday;  // day of month [1-31]
    int tm_mon;   // months since January [0-11]  ← 0 = January, 11 = December
    int tm_year;  // years since 1900  ← add 1900 to get real year
    int tm_wday;  // day of week [0-6]  0 = Sunday
    int tm_yday;  // day of year [0-365]
    int tm_isdst; // daylight saving flag
};
```

**We don't use `struct tm` directly** — we pass it straight to `strftime`.

**Example:**
```c
time_t mtime = s.st_mtime;            // e.g. 1715612100
struct tm *tm_ptr = localtime(&mtime);
// tm_ptr->tm_mday = 13
// tm_ptr->tm_mon  = 4  (May — zero-indexed, so 4 = May)
// tm_ptr->tm_year = 126 (years since 1900 → 2026)
```

---

### `strftime`

```c
#include <ctime>

size_t strftime(char *s, size_t max, const char *format, const struct tm *tm);
```

**Parameters:**
- `s` — output buffer (where the formatted string is written)
- `max` — maximum bytes to write including null terminator
- `format` — format string (like `printf` but for time)
- `tm` — pointer to the broken-down time struct (from `localtime`)

**Returns:**
- Number of bytes written (not counting null terminator)
- `0` if the output was truncated (buffer too small)

**Format codes we use:**

| Code | Meaning | Example output |
|---|---|---|
| `%d` | Day of month, zero-padded | `08` |
| `%b` | Abbreviated month name | `Jun` |
| `%Y` | Full 4-digit year | `2026` |
| `%H` | Hour in 24h format, zero-padded | `14` |
| `%M` | Minutes, zero-padded | `30` |

**Our format:** `"%d-%b-%Y %H:%M"` → produces `"08-Jun-2026 14:30"`

**Example:**
```c
char date_buf[128] = "-";
struct tm *tm_ptr = localtime(&s.st_mtime);
strftime(date_buf, sizeof(date_buf), "%d-%b-%Y %H:%M", tm_ptr);
// date_buf = "13-May-2026 19:30"
```

**Why `sizeof(date_buf)` and not `128`?**
`sizeof` gives the compile-time size of the array — same as `128` here, but using
`sizeof` is the safe habit: if the array size changes, `sizeof` stays correct automatically.

---

### `std::ostringstream`

```cpp
#include <sstream>

std::ostringstream html;
html << "some text" << variable << "more text";
std::string result = html.str();
```

**Not a function — a class.** Acts like `cout` but writes to an in-memory string buffer.

**Methods we use:**

| Method | What it does |
|---|---|
| `<<` operator | Appends any value (string, int, char, etc.) to the buffer |
| `.str()` | Returns the full accumulated buffer as a `std::string` |
| `.str("")` | Clears the buffer (reset) |

**Why use it instead of `string +=`?**

```cpp
// BAD — string += copies the whole string each time
string html = "";
html += "<table>";
html += "<tr>";       // copies the whole string to resize
html += "<td>data</td>";  // copies again...

// GOOD — ostringstream appends to internal buffer, no repeated copies
std::ostringstream html;
html << "<table>";
html << "<tr>";
html << "<td>data</td>";
string result = html.str();  // one copy at the end
```

---

### `itoa98` (our own)

```cpp
// defined in include/utils.hpp
template <typename T>
string itoa98(T value)
{
    std::ostringstream oss;
    oss << value;
    return oss.str();
}
```

**What it does:** Converts any numeric type to a `std::string`.
Replacement for `std::to_string` which is C++11 — not available in C++98.

**How we use it:**
```cpp
size_t file_size = (size_t)s.st_size;   // e.g. 204800
string size_str = itoa98(file_size);    // "204800"
```

The cast `(size_t)` is there because `s.st_size` is `off_t` (signed).
We cast to `size_t` (unsigned) to avoid showing negative sizes.

---

## Key C Functions

| Function | Header | What it does |
|---|---|---|
| `opendir(path)` | `<dirent.h>` | Open a directory, returns `DIR*` handle or NULL |
| `readdir(dir)` | `<dirent.h>` | Read next entry, returns `dirent*` or NULL when done |
| `closedir(dir)` | `<dirent.h>` | Release the directory handle |
| `stat(path, &s)` | `<sys/stat.h>` | Get file metadata — mtime, size, type |
| `localtime(&t)` | `<ctime>` | Convert Unix timestamp → broken-down `struct tm` |
| `strftime(buf, sz, fmt, tm)` | `<ctime>` | Format `struct tm` into a human-readable string |

**What `struct dirent` contains:**

| Field | Type | What it holds |
|---|---|---|
| `d_name` | `char[]` | Filename as a C string |
| `d_type` | `unsigned char` | `DT_DIR` = directory, `DT_REG` = file, `DT_LNK` = symlink |

**What `struct stat` contains (fields we use):**

| Field | Type | What it holds |
|---|---|---|
| `st_mtime` | `time_t` | Last modification time (Unix timestamp) |
| `st_size` | `off_t` | File size in bytes |

---

## Eval Questions

**Q: What does autoindex do and when is it triggered?**
> When a GET request hits a directory URI, there is no index file, and `autoindex on` is set in the location block → the Executor calls `generateAutoindex()` → returns an HTML directory listing as the response body.

**Q: Why do you skip `.` but keep `..`?**
> `.` is the current directory — linking to it would loop the user back to the same page. `..` is the parent directory — we keep it so the user can navigate up. We show it as `../` with no date (the `if (name != "..")` guard skips the date formatting for it).

**Q: What order are the entries shown in?**
> `readdir()` returns entries in the order they are stored on the filesystem — this is inode order on ext4. It is NOT alphabetical. We do not sort — the subject does not require it.

**Q: What happens if `dir_path` doesn't end with `/`?**
> We check the last character of `full_path`. If it is not `/`, we append one before appending the entry name. This prevents the double-slash problem (`path//file`) and the concatenation problem (`pathfile`).

**Q: How is the file size shown?**
> We use `s.st_size` from the `stat()` call — it gives the size in bytes as an integer. We convert it to a string with `itoa98()` (our C++98 `std::to_string` replacement). Directories show `-` instead of a size.

**Q: What does `border-collapse: collapse` do in the CSS?**
> Without it, each cell has its own 1px border and adjacent cells create a 2px double border. `collapse` merges adjacent borders into one — cleaner look.

**Q: What is `ostringstream` and why use it here?**
> It is a string builder that works like `cout` but writes to memory. Every `<<` appends to an internal buffer. We use it because building a large HTML string by repeated `+=` copies the whole string each time — `ostringstream` is more efficient. At the end, `.str()` returns the result.

**Q: Why `d_type == DT_DIR` and not `stat` to check if it's a directory?**
> `d_type` is faster — it comes from the directory entry itself, no extra syscall. `stat()` is already called for mtime and size, but `d_type` check for directory vs file happens before that and is enough for deciding whether to append `/` to the name and whether to show size.

**Q: What if `stat()` fails on an entry?**
> We do not check the return value of `stat()`. If it fails (e.g. a broken symlink), the `s` struct is uninitialized — we might show garbage for the date or size. A production server would check this. For 42 eval purposes the subject doesn't require it.

**Q: Does autoindex show nested directories recursively?**
> No — and intentionally. `readdir()` only reads one level. Subdirectories appear as clickable links. When the user clicks one, the browser sends a new GET request for that URI — the server calls `generateAutoindex` again for that subdirectory. Each page = one request = one level. This is exactly how nginx behaves with `autoindex on`.

**Q: How does clicking a folder link work end to end?**
> The href is built as `uri + name` — so `images/` inside `/browse/` becomes `/browse/images/`. The browser follows the link → sends `GET /browse/images/`. The router matches `/browse/` (longest prefix), resolves the path to `./www/browse_files/images/`, detects it's a directory, no index file, autoindex on → calls `generateAutoindex("./www/browse_files/images/", "/browse/images/")` → new listing page.

**Q: Is `generateAutoindex` stateless?**
> Yes. It takes `dir_path` and `uri`, reads that one directory, returns a string. It has no memory of previous calls, no knowledge of depth, no awareness of parent directories. The `..` link is just an entry readdir returns — the function doesn't create it or reason about it.
