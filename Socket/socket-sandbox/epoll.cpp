#include <iostream>
#include <sys/socket.h>
#include <sys/epoll.h> 
#include <netinet/in.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <cstring>
#include <unistd.h>

#define RESET   "\033[0m"
#define BOLD    "\033[1m"
#define DIM     "\033[2m"
#define RED     "\033[31m"
#define GREEN   "\033[32m"
#define YELLOW  "\033[33m"
#define CYAN    "\033[36m"
#define WHITE   "\033[97m"

int main(void) {

    /*! EXP: built the watch list (epoll_create) 
    * But the watch list is empty >
    */
    int epfd = epoll_create(1024);

    /*! EXP:  built the server socket (socket → bind → listen).*/
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(9090);
    addr.sin_addr.s_addr = INADDR_ANY;
    bind(server_fd, (struct sockaddr *)&addr, sizeof(addr));
    listen(server_fd, 5);

    struct epoll_event ev;
    ev.events  = EPOLLIN;      // watch for: someone is trying to connect
    ev.data.fd = server_fd;    // which fd: the server

    /*! EXP: Into watch list epfd, ADD server_fd, watching for the event 
    described in ev."*/
    epoll_ctl(epfd, EPOLL_CTL_ADD, server_fd, &ev);

    struct epoll_event events[10];

    while(true) {
        // n = how many fds are ready right now.
        int n = epoll_wait(epfd, events, 10, -1);
        /*
        events — array where the kernel writes the ready fds
        - 10 — max events to return at once
        - -1 — wait forever (no timeout)
        */
        for (int i = 0; i < n; i++) {
            int ready_fd = events[i].data.fd;
            // ready_fd = the fd that woke up this iteration.
            if (ready_fd == server_fd) {
                // new client wants to connect
                int client_fd = accept(server_fd, NULL, NULL);
                struct epoll_event cev;
                cev.events  = EPOLLIN;
                cev.data.fd = client_fd;
                epoll_ctl(epfd, EPOLL_CTL_ADD, client_fd, &cev);
            }
            else {
                // existing client sent data
                char buf[1024];
                int bytes = recv(ready_fd, buf, sizeof(buf) - 1, 0);
                if (bytes == 0) {
                    close(ready_fd); 
                } else if (bytes == -1) {
                    close(ready_fd);
                } else {
                    buf[bytes] = '\0';
                    std::cout << "received: " << buf << std::endl;
                }
            }
        }   
    }
    return 0;
}



