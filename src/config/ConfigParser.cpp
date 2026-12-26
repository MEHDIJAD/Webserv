#include "ConfigParser.hpp"


void ConfigParser::fatalError(const string& msg) {
	cerr << RED << "[ERROR] " << msg << RESET_COLOR << endl;
	exit(1);
}

void ConfigParser::tokenize(const string& path, vector<string>& tokens)
{
	ifstream file(path.c_str());
	if (!file.is_open())
		fatalError("cannot open config file: '" + path + "'");

	string content;
	string line;
	while (getline(file, line))
	{
		size_t comment = line.find('#');
		if (comment != string::npos)
			line = line.substr(0, comment);
		for (size_t i = 0; i < line.size(); ++i)
		{
			char c = line[i];
			if (c == '{' || c == '}' || c == ';')
				content += ' ', content += c, content += ' ';
			else
				content += c;
		}
		content += ' ';
	}
	std::istringstream ss(content);
	string word;
	while (ss >> word)
		tokens.push_back(word);
}

string ConfigParser::consume(const vector<string>& tokens, size_t& pos, const string& context)
{
	if (pos >= tokens.size())
		fatalError("unexpected end of file while parsing: " + context);
	return tokens[pos++];
}

void ConfigParser::expectSemicolon(const vector<string>& tokens, size_t& pos)
{
	string got = (pos < tokens.size()) ? tokens[pos] : "EOF";
	if (pos >= tokens.size() || tokens[pos] != ";")
		fatalError("expected ';', got: '" + got + "'");
	++pos;
}

void ConfigParser::skipUnknown(const vector<string>& tokens, size_t& pos, const string& key)
{
	cerr << BOLD_YELLOW << "[WARN] Unknown directive: '"
			<< key << "' — skipping" << RESET_COLOR << endl;
	while (pos < tokens.size() && tokens[pos] != ";")
		++pos;
	if (pos < tokens.size())
		++pos;
}

vector<ServerConfig> ConfigParser::parse(const string& path)
{
	vector<string> tokens;
	tokenize(path, tokens);

	vector<ServerConfig> configs;
	size_t pos = 0;

	while (pos < tokens.size())
	{
		string token = consume(tokens, pos, "top-level");
		if (token == "server")
		{
			string brace = consume(tokens, pos, "server opening brace");
			if (brace != "{")
				fatalError("expected '{' after 'server', got: '" + brace + "'");
			ServerConfig server;
			parseServer(tokens, pos, server);
			configs.push_back(server);
		}
		else
			fatalError("unexpected token at top level: '" + token + "'");
	}

	validateConfigs(configs);

	for (size_t i = 0; i < configs.size(); ++i)
		std::sort(configs[i].locations.begin(), configs[i].locations.end(), LocationSorter());

	return configs;
}

void ConfigParser::parseServer(const vector<string>& tokens, size_t& pos, ServerConfig& server)
{
	string default_root;
	string default_index;
	ServerSeenFlags seen;

	while (pos < tokens.size() && tokens[pos] != "}")
	{
		string key = consume(tokens, pos, "server directive");

		if (key == "listen")
		{
			if (seen.listen) fatalError("duplicate 'listen' in server block");
			seen.listen = true;
			if (pos >= tokens.size() || tokens[pos] == ";" ||
				tokens[pos] == "{" || tokens[pos] == "}") {
					fatalError("'listen' requires a value (port or host:port)");
				}
			string val = consume(tokens, pos, "listen value");
			size_t colon = val.find(':');
			if (colon != string::npos)
			{
				string host = val.substr(0, colon);
				server.host = host;
				string port = val.substr(colon + 1);
				if (!isalldigits(port))
					fatalError("listen: port must be a number, got: '" + port + "'");
				server.port = stoi98(port);
			}
			else
			{
				server.host = "0.0.0.0";
				if (!isalldigits(val))
					fatalError("listen: port must be a number, got: '" + val + "'");
				server.port = stoi98(val);
			}
			expectSemicolon(tokens, pos);
		}
		else if (key == "server_name")
		{
			if (seen.server_name) fatalError("duplicate 'server_name' in server block");
			seen.server_name = true;
			if (pos < tokens.size() && tokens[pos] != ";")
				server.server_name = consume(tokens, pos, "server_name value");
			expectSemicolon(tokens, pos);
		}
		else if (key == "client_max_body_size")
		{
			if (seen.max_body_size) fatalError("duplicate 'client_max_body_size' in server block");
			seen.max_body_size = true;
			string val = consume(tokens, pos, "client_max_body_size value");
			server.max_body_size = parseBodySize(val);
			expectSemicolon(tokens, pos);
		}
		else if (key == "error_page")
		{
			vector<string> args;
			while (pos < tokens.size() && tokens[pos] != ";"){
				args.push_back(consume(tokens, pos, "error_page args"));
			}
			if (args.size() >= 2)
			{
				string path = args.back();
				for (size_t i = 0; i < args.size() - 1; ++i) {
					string code_str = args[i];
					if (!isalldigits(code_str))
						fatalError("error_page: code must be a number, got: '" + code_str + "'");
					int error_code = stoi98(code_str);
					if (error_code < 400 || error_code > 599)
						fatalError("error_page: code must be 400-599, got: '" + itoa98(error_code) + "'");
					if (server.error_pages.count(error_code))
						fatalError("duplicate error_page code: " + itoa98(error_code));
					server.error_pages[error_code] = path;
				}
			}
			else
				fatalError("error_page: requires [error_code] [/path/to/page]");
			expectSemicolon(tokens, pos);
		}
		else if (key == "root")
		{
			if (seen.root) fatalError("duplicate 'root' in server block");
			seen.root = true;
			default_root = consume(tokens, pos, "root value");
			expectSemicolon(tokens, pos);
		}
		else if (key == "index")
		{
			if (seen.index) fatalError("duplicate 'index' in server block");
			seen.index = true;
			default_index = consume(tokens, pos, "index value");
			expectSemicolon(tokens, pos);
		}
		else if (key == "location")
		{
			string prefix = consume(tokens, pos, "location prefix");
			if (prefix.empty() || prefix[0] != '/')
				fatalError("location: prefix must start with '/', got: '" + prefix + "'");
			string brace = consume(tokens, pos, "location opening brace");
			if (brace != "{")
				fatalError("expected '{' after location prefix '" + prefix + "', got: '" + brace + "'");
			LocationBlock loc;
			loc.prefix = prefix;
			parseLocation(tokens, pos, loc);
			for (size_t i = 0; i < server.locations.size(); ++i)
				if (server.locations[i].prefix == loc.prefix)
					fatalError("duplicate location: '" + loc.prefix + "'");
			server.locations.push_back(loc);
		}
		else
			skipUnknown(tokens, pos, key);
	}

	if (pos < tokens.size() && tokens[pos] == "}")
		++pos;
	else
		fatalError("missing '}' to close server block");

	for (size_t i = 0; i < server.locations.size(); ++i)
	{
		if (server.locations[i].root.empty() && !default_root.empty())
			server.locations[i].root = default_root;
		if (server.locations[i].index.empty() && !default_index.empty())
			server.locations[i].index = default_index;
	}
	for (size_t i = 0; i < server.locations.size(); ++i)
		if (server.locations[i].root.empty())
			fatalError("location '" + server.locations[i].prefix + "' has no root directive");
}

void ConfigParser::parseLocation(const vector<string>& tokens, size_t& pos, LocationBlock& loc)
{
	LocationSeenFlags seen;

	while (pos < tokens.size() && tokens[pos] != "}")
	{
		string key = consume(tokens, pos, "location directive");

		if (key == "root")
		{
			if (seen.root) fatalError("duplicate 'root' in location '" + loc.prefix + "'");
			seen.root = true;
			loc.root = consume(tokens, pos, "root value");
			expectSemicolon(tokens, pos);
		}
		else if (key == "index")
		{
			if (seen.index) fatalError("duplicate 'index' in location '" + loc.prefix + "'");
			seen.index = true;
			loc.index = consume(tokens, pos, "index value");
			expectSemicolon(tokens, pos);
		}
		else if (key == "autoindex")
		{
			if (seen.autoindex) fatalError("duplicate 'autoindex' in location '" + loc.prefix + "'");
			seen.autoindex = true;
			string val = consume(tokens, pos, "autoindex value");
			if (val != "on" && val != "off")
				fatalError("autoindex: must be 'on' or 'off', got: '" + val + "'");
			loc.autoindex = (val == "on");
			expectSemicolon(tokens, pos);
		}
		else if (key == "methods")
		{
			while (pos < tokens.size() && tokens[pos] != ";") {
				string method = consume(tokens, pos, "method value");
				if (!isValidMethod(method))
					fatalError("methods: '" + method + "' is not allowed — use GET, POST, DELETE");
				loc.methods.push_back(method);
			}
			expectSemicolon(tokens, pos);
		}
		else if (key == "cgi_ext")
		{
			if (seen.cgi_ext) fatalError("duplicate 'cgi_ext' in location '" + loc.prefix + "'");
			seen.cgi_ext = true;
			loc.cgi_ext = consume(tokens, pos, "cgi_ext value");
			expectSemicolon(tokens, pos);
		}
		else if (key == "cgi_binary")
		{
			if (seen.cgi_binary) fatalError("duplicate 'cgi_binary' in location '" + loc.prefix + "'");
			seen.cgi_binary = true;
			loc.cgi_binary = consume(tokens, pos, "cgi_binary value");
			expectSemicolon(tokens, pos);
		}
		else if (key == "upload_store")
		{
			if (seen.upload_store) fatalError("duplicate 'upload_store' in location '" + loc.prefix + "'");
			seen.upload_store = true;
			loc.upload_store = consume(tokens, pos, "upload_store value");
			expectSemicolon(tokens, pos);
		}
		else if (key == "return")
		{
			if (seen.redirect) fatalError("duplicate 'return' in location '" + loc.prefix + "'");
			seen.redirect = true;
			string code = consume(tokens, pos, "return code");
			if (!isalldigits(code))
				fatalError("return: redirect code must be a number, got: '" + code + "'");
			loc.redirect_code = stoi98(code);
			if (loc.redirect_code != 301 && loc.redirect_code != 302)
				fatalError("return: code must be 301 (Moved Permanently) or 302 (Found), got: '" + code + "'");
			loc.redirect_url = consume(tokens, pos, "return url");
			if (loc.redirect_url.empty() || loc.redirect_url == ";") {
				fatalError("return: URL cannot be empty");
			}
			expectSemicolon(tokens, pos);
		}
		else
			skipUnknown(tokens, pos, key);
	}

	if (pos < tokens.size() && tokens[pos] == "}")
		++pos;
	else
		fatalError("missing '}' to close location block");
}

size_t ConfigParser::parseBodySize(const string& value)
{
	if (value.empty()) {return 1048576;}

	char   unit = value[value.size() - 1];
	bool   hasUnit = (unit == 'M' || unit == 'm' || unit == 'K' || unit == 'k');
	string num = hasUnit ? value.substr(0, value.size() - 1) : value;

	if (!isalldigits(num))
		fatalError("client_max_body_size: invalid number in '" + value + "'");
	if (!hasUnit && !isdigit(unit))
		fatalError("client_max_body_size: invalid unit in '" + value + "' — use M, K, or plain bytes");

	size_t multiplier = 1;
	if (unit == 'M' || unit == 'm') multiplier = 1024 * 1024;
	else if (unit == 'K' || unit == 'k') multiplier = 1024;

	return stoul98(num) * multiplier;
}

void ConfigParser::validateConfigs(const vector<ServerConfig>& configs)
{
	for (size_t i = 0; i < configs.size(); ++i)
	{
		if (configs[i].port <= 0 || configs[i].port > 65535)
			fatalError("invalid port " + itoa98(configs[i].port) + " in server '" + configs[i].server_name + "'");
		for (size_t j = i + 1; j < configs.size(); ++j)
		{
			if (configs[i].port == configs[j].port &&
				configs[i].server_name == configs[j].server_name)
				fatalError("duplicate server: port " + itoa98(configs[i].port) +
				" with server_name '" + configs[i].server_name + "'");
		}
	}
}
