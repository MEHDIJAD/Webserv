/** @file HttpParser.cpp @author Mehdi */
#include "HttpParser.hpp"

void HttpParser::setError(HttpRequest &req, int code, const string &msg)
{
	cerr << BOLD_RED << "[HttpParser] " << msg << RESET_COLOR << endl;
	req.error_code = code;
	req.is_complete = true;
}

void HttpParser::parse(const string &raw_buffer, size_t max_body_size, HttpRequest &request)
{
	// RFC 7230 §3 — HTTP message: headers terminated by CRLF CRLF (\r\n\r\n)
	size_t header_end = raw_buffer.find("\r\n\r\n");
	if (header_end == string::npos)
		return;
	if (request.method.empty()) {
		string header_block = raw_buffer.substr(0, header_end + 2);
		size_t request_line_end = header_block.find("\r\n");
		parseRequestLine(header_block.substr(0, request_line_end), request);
		if (request.error_code) {return;}
		parseHeaders(header_block.substr(request_line_end + 2), request);
		if (request.error_code) {return;}
	}
	parseBody(raw_buffer, header_end + 4, max_body_size, request);
}

void HttpParser::parseRequestLine(const string &line, HttpRequest &req)
{
	if (line.empty() || line.find_first_not_of(' ') == string::npos) {
		setError(req, 400, STATUS_400 ": (Empty/Spaces)");
		return;
	}

	size_t space_count = 0;
	for (size_t i = 0; i < line.length(); ++i) {
		if (line[i] == ' ') space_count++;
		// RFC 7230 §3.5 — obs-fold (tab continuation) is forbidden in request-line
		if (line[i] == '\t') {
			setError(req, 400, STATUS_400 ": Tabs not allowed");
			return;
		}
	}

	// RFC 7230 §3.1.1 — request-line = method SP request-target SP HTTP-version CRLF
	// exactly one SP between each token; no extra whitespace allowed
	if (space_count != 2 || line[0] == ' ' || line[line.length() - 1] == ' ' || line.find("  ") != string::npos) {
		setError(req, 400, STATUS_400 ": Invalid spacing");
		return;
	}

	std::stringstream ss(line);
	string method, full_uri, version;

	if (!(ss >> method >> full_uri >> version)) {
		setError(req, 400, STATUS_400 ": Malformed request line");
		return;
	}

	string extra;
	if (ss >> extra) {
		setError(req, 400, STATUS_400 ": Too many tokens in request line");
		return;
	}

	// RFC 7231 §6.6.2 — 501 Not Implemented: server does not support this method
	if (method != "GET" && method != "POST" && method != "DELETE")
	{
		setError(req, 501, STATUS_501 ": " + method);
		return;
	}

	// RFC 7230 §3.1.1 — server MUST respond 414 if request-target is too long
	if (full_uri.length() > 8192) {
		setError(req, 414, "414 URI Too Long");
		return;
	}

	// RFC 7230 §5.3.1 — origin-form: absolute-path must begin with "/"
	if (full_uri[0] != '/') {
		setError(req, 400, STATUS_400 ": URI must start with '/'");
		return;
	}

	// RFC 7230 §2.6 — server MUST respond 505 for unsupported HTTP-version
	if (version != "HTTP/1.1") {
		setError(req, 505, STATUS_505 ": " + version);
		return;
	}

	req.method = method;
	req.version = version;

	// RFC 3986 §3.4 — query component delimited by "?" in URI
	size_t q = full_uri.find('?');
	if (q != string::npos) {
		req.query_string = full_uri.substr(q + 1);
		req.uri          = full_uri.substr(0, q);
	} else {
		req.uri = full_uri;
	}
}

static bool valid_key(const string& key) {
	if (key.empty())
		return false;
	const string allowed_symbols = "!#$%&'*+-.^_`|~";
	for (size_t i = 0; i < key.length(); i++) {
		char c = key[i];
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))
			continue;
		if (allowed_symbols.find(c) != string::npos)
			continue;
		return false;
	}
	return true;
}

void HttpParser::parseHeaders(const string &raw, HttpRequest &req)
{
	size_t pos = 0;

	while (pos < raw.length()) {
		size_t next_crlf = raw.find("\r\n", pos);
		if (next_crlf == string::npos)
			break;
		string line = raw.substr(pos, next_crlf - pos);
		if (line.empty()) {return;}

		size_t colon = line.find(":");
		if (colon == string::npos) {
			setError(req, 400, STATUS_400 ": Missing colon in header");
			return;
		}
		string key = toLowerStr(line.substr(0, colon));
		if (key.empty()) {
			setError(req, 400, STATUS_400 ": Empty header key");
			return;
		}
		// RFC 7230 §3.2.4 — no whitespace allowed between header field-name and colon
		if (colon > 0 && isspace(line[colon - 1])) {
			setError(req, 400, STATUS_400 ": Space before colon in header '" + key + "'");
			return;
		}
		// RFC 7230 §3.2 — header field-name is a "token": 1*tchar (alphanumeric + symbols)
		if (!valid_key(key)) {
			setError(req, 400, STATUS_400 ": Illegal character in header key '" + key + "'");
			return;
		}
		// RFC 7230 §5.4 — MUST respond 400 if more than one Host header field present
		if (key == "host" && req.headers.count("host") > 0) {
			setError(req, 400, STATUS_400 ": Duplicate Host header");
			return;
		}
		// RFC 7230 §3.3.2 — MUST reject message with multiple Content-Length values
		if (key == "content-length" && req.headers.count("content-length") > 0) {
			setError(req, 400, STATUS_400 ": Duplicate Content-Length header");
			return;
		}
		req.headers[key] = trim(line.substr(colon + 1));
		pos = next_crlf + 2;
	}

	// RFC 7230 §5.4 — client MUST send Host in all HTTP/1.1 requests; server MUST respond 400 if absent
	if (req.headers.count("host") == 0) {
		setError(req, 400, STATUS_400 ": Missing mandatory 'Host' header");
		return;
	}
}

void HttpParser::parseBody(const string &buf, size_t body_start, size_t max_body_size, HttpRequest &req)
{
	// RFC 7230 §3.3 — GET and DELETE MUST NOT have a message body
	if (req.method == "GET" || req.method == "DELETE") {
		req.is_complete = true;
		return;
	}
	else if (req.method == "POST") {
		// RFC 7230 §3.3.3 — Transfer-Encoding overrides Content-Length when both present
		if ((req.headers.find("transfer-encoding") != req.headers.end()) && req.headers["transfer-encoding"] == "chunked") {
			// RFC 7230 §4.1 — chunked body terminated by last-chunk: "0\r\n\r\n"
			if (buf.size() >= body_start + 5)
			{
				if (buf.compare(buf.size() - 5, 5, "0\r\n\r\n") == 0)
				{
					string chunked_body = buf.substr(body_start);
					unchunkBody(chunked_body, req, max_body_size);
				}
			}
			return;
		}
		else if (req.headers.find("content-length") != req.headers.end()) {
			if (!isalldigits(req.headers["content-length"])) {
				setError(req, 400, STATUS_400 ": Content-Length must be digits only");
				return;
			}
			size_t target_size = stoul98(req.headers["content-length"]);
			// RFC 7231 §6.5.11 — 413 Payload Too Large: body exceeds server's configured limit
			if (target_size > max_body_size) {
				setError(req, 413, STATUS_413);
				return;
			}
			size_t bytes_received = buf.length() - body_start;
			if (bytes_received >= target_size) {
				req.body = buf.substr(body_start, target_size);
				req.is_complete = true;
			}
			else {return;}
		}
		// RFC 7230 §3.3.2 — server MUST respond 411 if POST has no Content-Length and no Transfer-Encoding
		else {
			setError(req, 411, STATUS_411);
			return;
		}
	}
}

void HttpParser::unchunkBody(const string &chunked, HttpRequest &req, size_t max_body_size)
{
	size_t pos = 0;
	size_t total_size = 0;
	req.body.clear();

	while (pos < chunked.length()) {

		// RFC 7230 §4.1 — chunk = chunk-size CRLF chunk-data CRLF
		size_t crlf_pos = chunked.find("\r\n", pos);
		if (crlf_pos == string::npos)
			break;

		string hex_str = chunked.substr(pos, crlf_pos - pos);

		// RFC 7230 §4.1 — chunk-size = 1*HEXDIG
		if (hex_str.empty() || hex_str.find_first_not_of("0123456789abcdefABCDEF") != string::npos) {
			setError(req, 400, STATUS_400 ": Malformed hex size in chunked body");
			return;
		}

		size_t chunk_size = hex2size(hex_str);

		// RFC 7230 §4.1 — last-chunk: chunk-size of 0 signals end of chunked body
		if (chunk_size == 0) {
			req.is_complete = true;
			return;
		}

		// RFC 7231 §6.5.11 — 413 Payload Too Large: enforced per-chunk for chunked bodies
		if (total_size + chunk_size > max_body_size) {
			setError(req, 413, STATUS_413);
			return;
		}

		size_t data_start = crlf_pos + 2;
		if (chunked.length() < data_start + chunk_size + 2)
			break;

		req.body.append(chunked.substr(data_start, chunk_size));
		total_size += chunk_size;
		pos = data_start + chunk_size + 2;
	}
}
