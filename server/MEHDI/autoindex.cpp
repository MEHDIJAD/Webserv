// standalone autoindex demo
// compile: g++ -Wall -Wextra -std=c++98 autoindex.cpp -o autoindex
// run:     ./autoindex [dir_path] [uri]
// output:  autoindex_output.html  (open in browser)

#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <sys/stat.h>

// --- itoa98: C++98 replacement for std::to_string ---
template <typename T>
std::string itoa98(T value)
{
    std::ostringstream oss;
    oss << value;
    return oss.str();
}

// --- generateAutoindex: exact copy from Executor.cpp ---
std::string generateAutoindex(const std::string &dir_path, const std::string &uri)
{
    // Phase 1 — open directory
    DIR *dir = opendir(dir_path.c_str());
    if (!dir)
    {
        std::cerr << "[ERROR] opendir failed: " << dir_path << "\n";
        return "";
    }

    // Phase 2 — build HTML
    std::ostringstream html;

    // --- header ---
    html << "<!DOCTYPE html><html><head><title>Index of " << uri << "</title>"
         << "<style>"
         << "body { font-family: monospace; background: #1e1e2e; color: #cdd6f4; margin: 40px; }"
         << "h1 { color: #89b4fa; border-bottom: 1px solid #313244; padding-bottom: 10px; }"
         << "table { width: 100%; border-collapse: collapse; }"
         << "th { text-align: left; padding: 8px 12px; color: #a6e3a1;"
         << "     border-bottom: 2px solid #313244; }"
         << "td { padding: 8px 12px; border-bottom: 1px solid #313244; }"
         << "a { color: #89dceb; text-decoration: none; }"
         << "a:hover { color: #cba6f7; text-decoration: underline; }"
         << "tr:hover td { background: #313244; }"
         << ".dir { color: #fab387; }"
         << ".size { color: #a6e3a1; text-align: right; }"
         << ".date { color: #6c7086; }"
         << "</style>"
         << "</head>"
         << "<body>"
         << "<h1>Index of " << uri << "</h1>"
         << "<table>"
         << "<tr>"
         << "<th>Name</th>"
         << "<th>Last Modified</th>"
         << "<th class=\"size\">Size</th>"
         << "</tr>";

    // --- loop: one row per entry ---
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
    {
        std::string name = entry->d_name;

        // skip "." (current dir) — keep ".." (parent)
        if (name == ".")
            continue;

        // build full filesystem path for stat()
        std::string full_path = dir_path;
        if (full_path[full_path.size() - 1] != '/')
            full_path += "/";
        full_path += name;

        // get file metadata
        struct stat s;
        stat(full_path.c_str(), &s);

        // format the modification date
        char date_buf[128] = "-";
        if (name != "..")
        {
            struct tm *tm_ptr = localtime(&s.st_mtime);
            strftime(date_buf, sizeof(date_buf), "%d-%b-%Y %H:%M", tm_ptr);
        }

        // size string: "-" for dirs, bytes for files
        std::string size_str = "-";
        std::string row_class = "";

        if (entry->d_type == DT_DIR)
        {
            name += "/";
            row_class = " class=\"dir\"";
        }
        else
        {
            size_str = itoa98((size_t)s.st_size) + " B";
        }

        // build href: uri + name
        std::string href = uri;
        if (!href.empty() && href[href.size() - 1] != '/')
            href += "/";
        href += name;

        html << "<tr>"
             << "<td><a href=\"" << href << "\"" << row_class << ">" << name << "</a></td>"
             << "<td class=\"date\">" << date_buf << "</td>"
             << "<td class=\"size\">" << size_str << "</td>"
             << "</tr>";
    }

    // Phase 3 — close and return
    closedir(dir);
    html << "</table>"
         << "<hr style=\"border-color:#313244;margin-top:20px;\">"
         << "<p style=\"color:#6c7086;font-size:12px;\">webserv/1.0</p>"
         << "</body></html>";

    return html.str();
}

// --- main ---
int main(int argc, char **argv)
{
    // default: scan the MEHDI directory itself
    std::string dir_path = ".";
    std::string uri      = "/";

    if (argc >= 2)
        dir_path = argv[1];
    if (argc >= 3)
        uri = argv[2];

    std::cout << "[INFO] scanning: " << dir_path << "\n";
    std::cout << "[INFO] uri:      " << uri << "\n";

    std::string html = generateAutoindex(dir_path, uri);

    if (html.empty())
    {
        std::cerr << "[ERROR] generateAutoindex returned empty string\n";
        return 1;
    }

    // write to output file
    std::string out_path = "autoindex_output.html";
    std::ofstream out(out_path.c_str());
    if (!out.is_open())
    {
        std::cerr << "[ERROR] cannot open output file: " << out_path << "\n";
        return 1;
    }
    out << html;
    out.close();

    std::cout << "[OK]   written to: " << out_path << "\n";
    std::cout << "[TIP]  open with:  open " << out_path << "\n";

    return 0;
}
