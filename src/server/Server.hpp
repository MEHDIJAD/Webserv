#ifndef SERVER_HPP
#define SERVER_HPP

#include "../../include/WebservContracts.hpp"

class Server
{
public:
    Server(const vector<ServerConfig> &configs);
    ~Server();
    void run();

private:
    int                  _epfd;
    vector<ServerConfig> _configs;
    vector<int>          _listen_fds;
    map<int, ClientData> _clients;
    map<int, int>        _fd_to_server_idx;
    map<int, int> _cgi_fd_to_client;

    void setupSockets();
    void epollLoop();
    void acceptClient(int listen_fd);
    void readClient(int fd);
    void writeClient(int fd);
    void closeClient(int fd);
    void dispatch(ClientData &client);
    void handleCgiRead(int pipe_fd);
    void checkCgiTimeouts();
};
#endif
