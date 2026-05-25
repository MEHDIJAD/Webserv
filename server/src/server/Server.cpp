#include "Server.hpp"
#include <stdexcept>
#include "../cgi/CGI.hpp"
#include "../executor/Executor.hpp"
#include "../parser/HttpParser.hpp"
#include "../response/ResponseBuilder.hpp"
#include "../router/Router.hpp"

static bool g_running = true;

static void signalHandler(int signum)
{
    if (signum == SIGINT)
    {
        cout << "\nSIGINT received, shutting down server...\n";
        g_running = false;
    }
}

static void logRequest(const string &method, const string &uri, int code)
{
    const char *color = BOLD_GREEN;  // 2xx
    if (code >= 300 && code < 400)
        color = BOLD_BLUE;
    else if (code >= 400 && code < 500)
        color = BOLD_YELLOW;
    else if (code >= 500)
        color = BOLD_RED;

    cout << color << code << RESET_COLOR << " " << method
        << " " << uri << endl;
}

Server::Server(const vector<ServerConfig> &configs)
    : _epfd(-1)
    , _configs(configs)
{
}

Server::~Server()
{
    for (map<int, ClientData>::iterator it = _clients.begin();
         it != _clients.end();
         ++it)
        close(it->first);

    for (size_t i = 0; i < _listen_fds.size(); i++)
        close(_listen_fds[i]);

    if (_epfd != -1)
        close(_epfd);
}

void Server::run()
{
    setupSockets();
    epollLoop();
}

void Server::setupSockets()
{
    _epfd = epoll_create(1024);
    if (_epfd == -1)
        throw std::runtime_error("epoll_create failed");

    map<int, int> bound_ports;

    for (size_t i = 0; i < _configs.size(); i++)
    {
        int port = _configs[i].port;

        if (bound_ports.count(port))
        {
            cout << BOLD_YELLOW << "[Server] Port " << port
                 << " already bound — sharing socket for "
                 << _configs[i].server_name << RESET_COLOR << "\n";
            continue;
        }

        int fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd == -1)
            throw std::runtime_error("socket() failed");

        int opt = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

        struct sockaddr_in addr;
        std::memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_port   = htons(port);

        struct addrinfo  hints;
        struct addrinfo *res;
        std::memset(&hints, 0, sizeof(hints));
        hints.ai_family   = AF_INET;
        hints.ai_socktype = SOCK_STREAM;

        if (getaddrinfo(_configs[i].host.c_str(), NULL, &hints, &res) != 0)
            throw std::runtime_error("getaddrinfo failed for IP: "
                                     + _configs[i].host);

        addr.sin_addr = ((struct sockaddr_in *) res->ai_addr)->sin_addr;
        freeaddrinfo(res);

        if (bind(fd, (struct sockaddr *) &addr, sizeof(addr)) == -1)
            throw std::runtime_error("bind() failed on port " + itoa98(port));
        if (listen(fd, SOMAXCONN) == -1)
            throw std::runtime_error("listen() failed");

        struct epoll_event ev;
        std::memset(&ev, 0, sizeof(ev));
        ev.events  = EPOLLIN;
        ev.data.fd = fd;
        epoll_ctl(_epfd, EPOLL_CTL_ADD, fd, &ev);

        _listen_fds.push_back(fd);
        bound_ports[port]     = fd;
        _fd_to_server_idx[fd] = (int) i;

        cout << BOLD_GREEN << "[Server] Listening on " << _configs[i].host
             << ":" << port << RESET_COLOR << "\n";
    }
}

void Server::epollLoop()
{
    signal(SIGINT, signalHandler);

    struct epoll_event events[MAX_EPOLL_EVENTS];
    while (g_running)
    {
        int n = epoll_wait(_epfd, events, MAX_EPOLL_EVENTS, 1000);
        if (n == -1)
        {
            if (!g_running)
                break;
            continue;
        }

        for (int i = 0; i < n; i++)
        {
            int fd = events[i].data.fd;

            if (_cgi_fd_to_client.count(fd))
            {
                handleCgiRead(fd);
                continue;
            }

            bool is_listen = false;
            for (size_t j = 0; j < _listen_fds.size(); j++)
            {
                if (_listen_fds[j] == fd)
                {
                    acceptClient(fd);
                    is_listen = true;
                    break;
                }
            }
            if (is_listen)
                continue;

            if (events[i].events & (EPOLLERR | EPOLLHUP))
            {
                closeClient(fd);
                continue;
            }

            if (events[i].events & EPOLLIN)
                readClient(fd);
            else if (events[i].events & EPOLLOUT)
                writeClient(fd);
        }
        checkCgiTimeouts();
    }
    cout << BOLD_YELLOW << "[Server] Shutdown complete." << RESET_COLOR << "\n";
}

void Server::acceptClient(int lfd)
{
    int client_fd = accept(lfd, NULL, NULL);
    if (client_fd == -1)
        return;

    fcntl(client_fd, F_SETFL, O_NONBLOCK);

    ClientData client;
    client.fd    = client_fd;
    client.state = READING_HEADERS;
    if (_fd_to_server_idx.count(lfd))
        client.server_idx = _fd_to_server_idx[lfd];
    else
        client.server_idx = 0;

    _clients[client_fd] = client;

    struct epoll_event ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.events  = EPOLLIN;
    ev.data.fd = client_fd;
    epoll_ctl(_epfd, EPOLL_CTL_ADD, client_fd, &ev);
}

void Server::readClient(int fd)
{
    char    buf[BUFFER_SIZE];
    ssize_t n = recv(fd, buf, BUFFER_SIZE, 0);
    if (n == 0 || n == -1)
    {
        closeClient(fd);
        return;
    }

    if (!_clients.count(fd))
        return;

    ClientData &client = _clients[fd];

    if (client.state == EXECUTING_CGI)
        return;

    client.recv_buffer.append(buf, n);

    ServerConfig &cfg = _configs[client.server_idx];
    HttpParser    parser;
    parser.parse(client.recv_buffer, cfg.max_body_size, client.request);

    if (!client.request.is_complete && client.request.error_code == 0)
        return;

    dispatch(client);

    if (client.state == EXECUTING_CGI)
        return;

    struct epoll_event ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.events  = EPOLLOUT;
    ev.data.fd = fd;
    epoll_ctl(_epfd, EPOLL_CTL_MOD, fd, &ev);
}

void Server::writeClient(int fd)
{
    if (!_clients.count(fd))
        return;

    ClientData &client = _clients[fd];
    const char *ptr    = client.send_buffer.c_str() + client.bytes_sent;
    size_t      remain = client.send_buffer.size() - client.bytes_sent;
    ssize_t sent = send(fd, ptr, remain, 0);
    if (sent == 0 || sent == -1)
    {
        closeClient(fd);
        return;
    }
    client.bytes_sent += (size_t) sent;

    if (client.bytes_sent < client.send_buffer.size())
        return;

    bool                                keep_alive = true;
    map<string, string>::const_iterator it =
        client.request.headers.find("connection");
    if (it != client.request.headers.end() && it->second == "close")
        keep_alive = false;

    if (keep_alive)
    {
        client.recv_buffer.clear();
        client.send_buffer.clear();
        client.bytes_sent = 0;
        client.state      = READING_HEADERS;
        client.request    = HttpRequest();
        client.response   = HttpResponse();

        struct epoll_event ev;
        std::memset(&ev, 0, sizeof(ev));
        ev.events  = EPOLLIN;
        ev.data.fd = fd;
        epoll_ctl(_epfd, EPOLL_CTL_MOD, fd, &ev);
    }
    else
        closeClient(fd);
}

void Server::closeClient(int fd)
{
    if (_clients.count(fd))
    {
        ClientData &c = _clients[fd];

        if (c.cgi_pid != 0)
        {
            kill(c.cgi_pid, SIGKILL);
            waitpid(c.cgi_pid, NULL, 0);
            c.cgi_pid = 0;
        }
        if (c.cgi_stdout_fd != -1)
        {
            _cgi_fd_to_client.erase(c.cgi_stdout_fd);
            epoll_ctl(_epfd, EPOLL_CTL_DEL, c.cgi_stdout_fd, NULL);
            close(c.cgi_stdout_fd);
            c.cgi_stdout_fd = -1;
        }
        if (!c.cgi_in_path.empty())
        {
            unlink(c.cgi_in_path.c_str());
            c.cgi_in_path.clear();
        }
    }
    epoll_ctl(_epfd, EPOLL_CTL_DEL, fd, NULL);
    close(fd);
    _clients.erase(fd);
}

void Server::dispatch(ClientData &client)
{
    Router          router;
    Executor        exec;
    ResponseBuilder builder;

    int matched =
        router.matchServerConfig(client.request, _configs, client.server_idx);
    if (matched >= 0 && matched < (int) _configs.size())
        client.server_idx = matched;

    ServerConfig &cfg = _configs[client.server_idx];

    HttpResponse response;
    bool         cgi_async = false;

    if (client.request.error_code != 0)
        response = builder.buildError(client.request.error_code, cfg);
    else
    {
        RouterDirective d = router.route(client.request, cfg);

        switch (d.type)
        {
            case SERVE_STATIC:
                response = exec.serveStatic(d, cfg);
                break;

            case SERVE_AUTOINDEX:
            {
                string html =
                    exec.generateAutoindex(d.resolved_path, client.request.uri);
                response.status_code             = 200;
                response.status_text             = STATUS_200;
                response.body                    = html;
                response.headers["Content-Type"] = "text/html";
                break;
            }

            case UPLOAD_FILE:
                response = exec.uploadFile(d, client.request, cfg);
                break;

            case DELETE_FILE:
                response = exec.deleteFile(d, cfg);
                break;

            case RUN_CGI:
                exec.runCgi(d, client.request, client, cfg);

                if (client.state == EXECUTING_CGI)
                {
                    struct epoll_event cgi_ev;
                    std::memset(&cgi_ev, 0, sizeof(cgi_ev));
                    cgi_ev.events  = EPOLLIN;
                    cgi_ev.data.fd = client.cgi_stdout_fd;
                    epoll_ctl(_epfd,
                              EPOLL_CTL_ADD,
                              client.cgi_stdout_fd,
                              &cgi_ev);
                    _cgi_fd_to_client[client.cgi_stdout_fd] = client.fd;
                    cgi_async                               = true;
                }
                else
                    response = client.response;
                break;

            case REDIRECT:
                response = builder.buildRedirect(d.error_code, d.location_url);
                break;

            case DIRECTIVE_ERROR:
            default:
            {
                int error_code = 500;
                if (d.error_code != 0)
                    error_code = d.error_code;
                response = builder.buildError(error_code, cfg);
                if (error_code == 405 && !d.allow_str.empty())
                    response.headers["Allow"] = d.allow_str;
                break;
            }
        }
    }
    if (cgi_async)
        return;

    string                              conn = "keep-alive";
    map<string, string>::const_iterator it =
        client.request.headers.find("connection");
    if (it != client.request.headers.end() && it->second == "close")
        conn = "close";
    if (response.status_code >= 400)
        conn = "close";
    response.headers["Connection"] = conn;

    logRequest(client.request.method.empty() ? "?" : client.request.method,
               client.request.uri.empty() ? "?" : client.request.uri,
               response.status_code);

    client.send_buffer = builder.assemble(response);
    client.bytes_sent  = 0;
    client.state       = WRITING_RESPONSE;
}

void Server::handleCgiRead(int pipe_fd)
{
    if (!_cgi_fd_to_client.count(pipe_fd))
    {
        epoll_ctl(_epfd, EPOLL_CTL_DEL, pipe_fd, NULL);
        close(pipe_fd);
        return;
    }

    int client_fd = _cgi_fd_to_client[pipe_fd];
    if (!_clients.count(client_fd))
    {
        _cgi_fd_to_client.erase(pipe_fd);
        epoll_ctl(_epfd, EPOLL_CTL_DEL, pipe_fd, NULL);
        close(pipe_fd);
        return;
    }
    ClientData &client = _clients[client_fd];

    char    buf[BUFFER_SIZE];
    ssize_t n = read(pipe_fd, buf, sizeof(buf) - 1);

    if (n > 0)
    {
        client.recv_buffer.append(buf, n);
        return;
    }

    _cgi_fd_to_client.erase(pipe_fd);
    epoll_ctl(_epfd, EPOLL_CTL_DEL, pipe_fd, NULL);
    close(pipe_fd);
    client.cgi_stdout_fd = -1;

    int status = 0;
    if (client.cgi_pid != 0)
    {
        waitpid(client.cgi_pid, &status, 0);
        client.cgi_pid = 0;
    }

    if (!client.cgi_in_path.empty())
    {
        unlink(client.cgi_in_path.c_str());
        client.cgi_in_path.clear();
    }

    ResponseBuilder builder;
    bool cgi_error = (n < 0)
                     || (WIFEXITED(status) && WEXITSTATUS(status) != 0)
                     || WIFSIGNALED(status);

    if (cgi_error)
        client.response = builder.buildError(502, _configs[client.server_idx]);
    else
        client.response = CGI::parseCgiOutput(client.recv_buffer);

    client.recv_buffer.clear();

    string                              conn = "keep-alive";
    map<string, string>::const_iterator it =
        client.request.headers.find("connection");
    if (it != client.request.headers.end() && it->second == "close")
        conn = "close";
    if (client.response.status_code >= 400)
        conn = "close";
    client.response.headers["Connection"] = conn;

    logRequest(client.request.method.empty() ? "?" : client.request.method,
               client.request.uri.empty() ? "?" : client.request.uri,
               client.response.status_code);

    client.send_buffer = builder.assemble(client.response);
    client.bytes_sent  = 0;
    client.state       = WRITING_RESPONSE;

    struct epoll_event ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.events  = EPOLLOUT;
    ev.data.fd = client_fd;
    epoll_ctl(_epfd, EPOLL_CTL_MOD, client_fd, &ev);
}

void Server::checkCgiTimeouts()
{
    ResponseBuilder builder;

    for (map<int, ClientData>::iterator it = _clients.begin();
         it != _clients.end();
         ++it)
    {
        ClientData &c = it->second;
        if (c.cgi_pid == 0)
            continue;
        if (time(NULL) - c.cgi_start <= CGI_TIMEOUT_SEC)
            continue ;

        kill(c.cgi_pid, SIGKILL);
        waitpid(c.cgi_pid, NULL, 0);
        c.cgi_pid = 0;

        if (c.cgi_stdout_fd != -1)
        {
            _cgi_fd_to_client.erase(c.cgi_stdout_fd);
            epoll_ctl(_epfd, EPOLL_CTL_DEL, c.cgi_stdout_fd, NULL);
            close(c.cgi_stdout_fd);
            c.cgi_stdout_fd = -1;
        }

        if (!c.cgi_in_path.empty())
        {
            unlink(c.cgi_in_path.c_str());
            c.cgi_in_path.clear();
        }

        c.recv_buffer.clear();

        c.response = builder.buildError(504, _configs[c.server_idx]);
        c.response.headers["Connection"] = "close";

        c.send_buffer = builder.assemble(c.response);
        c.bytes_sent  = 0;
        c.state       = WRITING_RESPONSE;

        struct epoll_event ev;
        std::memset(&ev, 0, sizeof(ev));
        ev.events  = EPOLLOUT;
        ev.data.fd = it->first;
        epoll_ctl(_epfd, EPOLL_CTL_MOD, it->first, &ev);
    }
}
