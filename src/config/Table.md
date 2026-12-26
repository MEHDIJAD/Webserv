# Configuration Directives Reference

This table lists all valid directives that your **Config Parser** must handle, separated by where they are allowed to appear.

## 1. Server Block Directives
These define the general behavior of the virtual host.

| Directive | Type | Description |
| :--- | :--- | :--- |
| `listen` | Host/Port | The IP and Port the server binds to (e.g., `8080` or `127.0.0.1:8080`). |
| `server_name` | String | The domain name used for virtual hosting (e.g., `example.com`). |
| `error_page` | Map | Custom HTML files for specific error codes (e.g., `404 /404.html`). |
| `client_max_body_size` | Size | Limits the size of the incoming request body (e.g., `10M`). |
| `location` | Block | Starts a route-specific configuration block. |

---

## 2. Location Block Directives
These define how specific URLs (routes) are handled.

| Directive | Type | Description |
| :--- | :--- | :--- |
| `root` | Path | The filesystem directory where files are stored for this route. |
| `methods` | List | The allowed HTTP methods (e.g., `GET POST DELETE`). |
| `index` | String | The default file to serve if a directory is requested (e.g., `index.html`). |
| `autoindex` | Boolean | Enables or disables directory listing (`on` or `off`). |
| `upload_store` | Path | The directory where files uploaded via POST are saved. |
| `return` | Redirect | Handles HTTP redirection (e.g., `301 /new-path`). |
| `cgi_ext` | String | The file extension to trigger CGI (e.g., `.php`). |
| `cgi_binary` | Path | The path to the CGI executable (e.g., `/usr/bin/php-cgi`). |
