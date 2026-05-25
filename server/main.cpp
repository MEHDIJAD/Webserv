/**
 * @file main.cpp
 * @brief Webserv Entry Point
 *
 * Startup sequence:
 *   Phase 0: Parse config → vector<ServerConfig> (Mehdi)
 *   Phase 1: Start epoll event loop (Ayman)
 */

#include "include/WebservContracts.hpp"
#include "src/config/ConfigParser.hpp"
#include "src/server/Server.hpp"

int main(int argc, char **argv)
{
    string config_path = "config/eval_default.conf";
    if (argc == 2)
        config_path = argv[1];
    else if (argc > 2)
    {
        cerr << RED << "Usage: ./webserv [config_file]" << RESET_COLOR << endl;
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);

    cout << BOLD_GREEN << "[WEBSERV] " << SERVER_BANNER << " — "
         << config_path << RESET_COLOR << endl;

    ConfigParser          parser;
    vector<ServerConfig>  configs = parser.parse(config_path);
    if (configs.empty())
    {
        cerr << RED << "[ERROR] No server blocks in config" << RESET_COLOR << endl;
        return 1;
    }

    try
    {
        Server server(configs);
        server.run();
    }
    catch (const std::exception &e)
    {
        cerr << RED << "[ERROR] " << e.what() << RESET_COLOR << endl;
        return 1;
    }

    return 0;
}
