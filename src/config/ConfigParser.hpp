#ifndef CONFIG_PARSER_HPP
#define CONFIG_PARSER_HPP

#include "../../include/WebservContracts.hpp"

class ConfigParser
{
public:
	vector<ServerConfig> parse(const string& path);

private:
	void   tokenize(const string& path, vector<string>& tokens);
	string consume(const vector<string>& tokens, size_t& pos, const string& context);
	void   expectSemicolon(const vector<string>& tokens, size_t& pos);
	void   skipUnknown(const vector<string>& tokens, size_t& pos, const string& key);

	void parseServer(const vector<string>& tokens, size_t& pos, ServerConfig& server);
	void parseLocation(const vector<string>& tokens, size_t& pos, LocationBlock& loc);

	struct ServerSeenFlags {
		bool listen, server_name, max_body_size, root, index;
		ServerSeenFlags() : listen(false), server_name(false),
			max_body_size(false), root(false), index(false) {}
	};

	struct LocationSeenFlags {
		bool root, index, autoindex, cgi_ext, cgi_binary, upload_store, redirect;
		LocationSeenFlags() : root(false), index(false), autoindex(false),
			cgi_ext(false), cgi_binary(false), upload_store(false), redirect(false) {}
	};

	void fatalError(const string& msg);
	size_t parseBodySize(const string& value);
	void validateConfigs(const vector<ServerConfig>& configs);
};

#endif
