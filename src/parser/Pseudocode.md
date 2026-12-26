# HttpParser::parse Logic (Pseudocode)

1- Check if the request metadata is already processed (e.g., by verifying if `request.method` is empty). If it is empty, create a variable `size_t pos` and use `raw_buffer.find("\r\n\r\n")` to check if the header section is complete. If the sequence is not found (`pos == std::string::npos`), return immediately to wait for more data. If the boundary is found, extract the header section using `raw_buffer.substr(0, pos)` and pass it to the header-processing helper functions.
