#ifndef CONST_HPP
#define CONST_HPP

#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#define vector           std::vector
#define string           std::string
#define map              std::map
#define cout             std::cout
#define cerr             std::cerr
#define ostringStream    std::ostringstream
#define endl             std::endl
#define ofstream         std::ofstream
#define ifstream         std::ifstream
#define ios              std::ios
#define getline          std::getline

#define CRLF          "\r\n"
#define HTTP_VERSION  "HTTP/1.1"
#define SERVER_BANNER "webserv/1.0"

#define STATUS_200 "200 OK"
#define STATUS_201 "201 Created"
#define STATUS_204 "204 No Content"
#define STATUS_301 "301 Moved Permanently"
#define STATUS_302 "302 Found"
#define STATUS_400 "400 Bad Request"
#define STATUS_401 "401 Unauthorized"
#define STATUS_403 "403 Forbidden"
#define STATUS_404 "404 Not Found"
#define STATUS_405 "405 Method Not Allowed"
#define STATUS_411 "411 Length Required"
#define STATUS_413 "413 Content Too Large"
#define STATUS_500 "500 Internal Server Error"
#define STATUS_501 "501 Not Implemented"
#define STATUS_502 "502 Bad Gateway"
#define STATUS_504 "504 Gateway Timeout"
#define STATUS_505 "505 HTTP Version Not Supported"

#define BUFFER_SIZE      4096
#define CGI_TIMEOUT_SEC  5
#define MAX_EPOLL_EVENTS 1024

#define CGI_TEMP_DIR "/tmp/"

#define RESET_COLOR "\033[0m"
#define RED         "\033[31m"
#define BOLD_RED    "\033[1;31m"
#define BOLD_GREEN  "\033[1;32m"
#define BOLD_YELLOW "\033[1;33m"
#define BOLD_BLUE   "\033[1;34m"

#endif
