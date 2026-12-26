#include <iostream>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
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

/**
 * @note Blocks execution at each stage boundary.
 *       std::cin.get() waits for a single Enter keypress —
 *       gives you time to run lsof in another terminal before
 *       the program advances to the next syscall.
 */
static void pause_stage(const char *label)
{
	std::cout << "\n" << YELLOW << ">>> " << label << RESET << std::endl;
	std::cout << DIM << "    Run lsof in the other terminal, then press ENTER here..." << RESET << std::endl;
	std::cin.get();
}

int main(void)
{
	std::cout << BOLD << CYAN
			<< "==============================\n"
			<< "  Socket Sandbox — All Stages\n"
			<< "==============================" << RESET << std::endl;
	std::cout << WHITE << "PID = " << BOLD << getpid() << RESET << std::endl;
	std::cout << DIM << "In another terminal run: " << RESET
			<< GREEN << "bash watch_socket.sh " << getpid() << RESET << std::endl;

	std::cout << "\n" << BOLD << CYAN << "── STAGE 1: socket() ──" << RESET << std::endl;
	int server_fd = socket(AF_INET, SOCK_STREAM, 0);
	std::cout << "server_fd = " << GREEN << server_fd << RESET
			<< "  (blank socket, no port yet)" << std::endl;
	pause_stage("STAGE 1 done — socket created, no address bound");

	std::cout << "\n" << BOLD << CYAN << "── STAGE 2: bind() ──" << RESET << std::endl;
	struct sockaddr_in addr;
	std::memset(&addr, 0, sizeof(addr));
	addr.sin_family      = AF_INET;
	addr.sin_port        = htons(9090);
	addr.sin_addr.s_addr = INADDR_ANY;
	bind(server_fd, (struct sockaddr *)&addr, sizeof(addr));
	std::cout << "server_fd " << GREEN << server_fd << RESET
			<< " bound to " << GREEN << "*:9090" << RESET << std::endl;
	pause_stage("STAGE 2 done — port claimed, state = CLOSED");

	std::cout << "\n" << BOLD << CYAN << "── STAGE 3: listen() ──" << RESET << std::endl;
	listen(server_fd, 5);
	std::cout << "server_fd " << GREEN << server_fd << RESET
			<< " is now in " << BOLD << GREEN << "LISTEN" << RESET << " state" << std::endl;
	pause_stage("STAGE 3 done — state = LISTEN");

	std::cout << "\n" << BOLD << CYAN << "── STAGE 4: accept() ──" << RESET << std::endl;
	std::cout << RED << "Blocking..." << RESET
			<< " connect a client with:  "
			<< YELLOW << "nc localhost 9090" << RESET << std::endl;

	struct sockaddr_in client_addr;
	socklen_t client_len = sizeof(client_addr);
	int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &client_len);

	std::cout << BOLD << GREEN << "Client connected!" << RESET << std::endl;
	std::cout << "  client_fd   = " << GREEN << client_fd << RESET
			<< "  (new fd just for this client)" << std::endl;
	std::cout << "  client IP   = " << GREEN << inet_ntoa(client_addr.sin_addr) << RESET << std::endl;
	std::cout << "  client port = " << GREEN << ntohs(client_addr.sin_port) << RESET << std::endl;
	std::cout << "  server_fd   = " << GREEN << server_fd << RESET
			<< "  (still LISTEN, ready for more)" << std::endl;
	pause_stage("STAGE 4 done — two fds: server LISTEN + client ESTABLISHED");

	std::cout << "\n" << BOLD << CYAN << "── STAGE 5: recv() / send() ──" << RESET << std::endl;
	std::cout << DIM << "Type messages in the nc terminal. Ctrl+C nc to disconnect." << RESET << std::endl;

	char buf[1024];
	while (true)
	{
		std::memset(buf, 0, sizeof(buf));

		ssize_t n = recv(client_fd, buf, sizeof(buf) - 1, 0);

		if (n == 0) {
			std::cout << YELLOW << "Client disconnected (recv returned 0 — TCP FIN)" << RESET << std::endl;
			break;
		}
		if (n == -1) {
			std::cout << RED << "recv() error" << RESET << std::endl;
			break;
		}

		std::cout << CYAN << "recv() " << n << " bytes: " << RESET
		<< GREEN << buf << RESET;

		std::string reply = "echo: ";
		reply += buf;
		ssize_t sent = send(client_fd, reply.c_str(), reply.size(), 0);
		std::cout << CYAN << "send() " << sent << " bytes sent back" << RESET << std::endl;
	}

	std::cout << "\n" << BOLD << CYAN << "── STAGE 6: close() ──" << RESET << std::endl;
	close(client_fd);
	std::cout << GREEN << "close(client_fd=" << client_fd << ") — TCP FIN sent, fd released" << RESET << std::endl;
	close(server_fd);
	std::cout << GREEN << "close(server_fd=" << server_fd << ") — port 9090 released" << RESET << std::endl;

	std::cout << "\n" << DIM << "All fds closed. Done." << RESET << std::endl;
	return 0;
}
