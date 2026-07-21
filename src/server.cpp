#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <vector>

#include "connection.h"
#include "logger.h"
#include "server_data.h"
#include "utils.h"

#define DEFAULT_PORT 6380
#define BACKLOG 128

static const IoMode IO_MODE = IoMode::NonBlocking;

static volatile sig_atomic_t keep_running = 1;

const uint64_t k_idle_timeout_msec = 5 * 1000; // 5 seconds

static void conn_register_timer(Conn *conn) {
	conn->last_active_ms = get_monotonic_msec();
	dlist_insert_before(&g_data.idle_list, &conn->idle_node);
}

static void conn_mark_active(Conn *conn) {
	conn->last_active_ms = get_monotonic_msec();
	dlist_detach(&conn->idle_node);
	dlist_insert_before(&g_data.idle_list, &conn->idle_node);
}

static void conn_destroy(Conn *conn) {
	if (conn == NULL) {
		return;
	}

	if (conn->fd >= 0) {
		if (static_cast<size_t>(conn->fd) < g_data.fd2conn.size()) {
			g_data.fd2conn[conn->fd] = NULL;
		}
		(void)close(conn->fd);
	}
	if (conn->idle_node.prev != NULL && conn->idle_node.next != NULL) {
		dlist_detach(&conn->idle_node);
	}
	delete conn;
}

static int32_t next_timer_ms() {
	if (dlist_empty(&g_data.idle_list)) {
		return -1; // no timers, no timeouts
	}

	uint64_t now_ms = get_monotonic_msec();
	Conn *conn = container_of(g_data.idle_list.next, Conn, idle_node);
	uint64_t next_ms = conn->last_active_ms + k_idle_timeout_msec;
	if (next_ms <= now_ms) {
		return 0; // missed?
	}
	return (int32_t)(next_ms - now_ms);
}

static void process_timers() {
	uint64_t now_ms = get_monotonic_msec();
	while (!dlist_empty(&g_data.idle_list)) {
		Conn *conn = container_of(g_data.idle_list.next, Conn, idle_node);
		uint64_t next_ms = conn->last_active_ms + k_idle_timeout_msec;
		if (next_ms > now_ms) {
			break; // not expired
		}

		fprintf(stderr, "removing idle connection: %d\n", conn->fd);
		conn_destroy(conn);
	}
}

static void handle_signal(int signal_number) {
	(void)signal_number;
	keep_running = 0;
}

static int parse_port(int argc, char **argv) {
	if (argc < 2) {
		return DEFAULT_PORT;
	}

	char *end = NULL;
	long port = strtol(argv[1], &end, 10);
	if (*argv[1] == '\0' || *end != '\0' || port < 1 || port > 65535) {
		fprintf(stderr, "Usage: %s [port]\n", argv[0]);
		exit(EXIT_FAILURE);
	}

	return (int)port;
}

static int create_server_socket(int port) {
	int server_fd = socket(AF_INET, SOCK_STREAM, 0);
	if (server_fd == -1) {
		log_errno(LogLevel::Error, "socket");
		exit(EXIT_FAILURE);
	}

	int reuse = 1;
	if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse,
				   sizeof(reuse)) == -1) {
		log_errno(LogLevel::Error, "setsockopt");
		close(server_fd);
		exit(EXIT_FAILURE);
	}

	struct sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_ANY);
	address.sin_port = htons((uint16_t)port);

	if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) == -1) {
		log_errno(LogLevel::Error, "bind");
		close(server_fd);
		exit(EXIT_FAILURE);
	}

	if (listen(server_fd, BACKLOG) == -1) {
		log_errno(LogLevel::Error, "listen");
		close(server_fd);
		exit(EXIT_FAILURE);
	}

	return server_fd;
}

static int set_nonblocking(int fd) {
	int flags = fcntl(fd, F_GETFL, 0);
	if (flags == -1) {
		return -1;
	}

	return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static Conn *connection_new(int client_fd, const char *client_ip,
							int client_port) {
	Conn *conn = new Conn();
	conn->fd = client_fd;
	conn->want_read = true;
	conn->want_write = false;
	conn->want_close = false;
	dlist_init(&conn->idle_node);
	conn_register_timer(conn);

	log_message(LogLevel::Info, "client connected: fd=%d peer=%s:%d", client_fd,
				client_ip, client_port);
	return conn;
}

static int accept_new_connection(int server_fd) {
	struct sockaddr_in client_address;
	socklen_t client_address_len = sizeof(client_address);

	int client_fd = accept(server_fd, (struct sockaddr *)&client_address,
						   &client_address_len);
	if (client_fd == -1) {
		if (errno == EINTR && !keep_running) {
			return -1;
		}
		log_errno(LogLevel::Error, "accept");
		return 0;
	}

	if (IO_MODE == IoMode::NonBlocking && set_nonblocking(client_fd) == -1) {
		log_errno(LogLevel::Error, "fcntl");
		close(client_fd);
		return 0;
	}

	char client_ip[INET_ADDRSTRLEN];
	const char *ip = inet_ntop(AF_INET, &client_address.sin_addr, client_ip,
							   sizeof(client_ip));
	if (ip == NULL) {
		strncpy(client_ip, "unknown", sizeof(client_ip));
		client_ip[sizeof(client_ip) - 1] = '\0';
	}

	if (static_cast<size_t>(client_fd) >= g_data.fd2conn.size()) {
		g_data.fd2conn.resize(client_fd + 1);
	}

	g_data.fd2conn[client_fd] =
		connection_new(client_fd, client_ip, ntohs(client_address.sin_port));
	return 0;
}

static struct pollfd initialize_pollfd(const Conn &conn) {
	return {conn.fd, 0, 0};
}

static void event_loop(int server_fd) {
	std::vector<struct pollfd> poll_args;

	while (keep_running) {
		poll_args.clear();

		// put the server socket in the first position of poll_args to detect
		// new incoming connections
		struct pollfd server_pfd;
		server_pfd.fd = server_fd;
		server_pfd.events = POLLIN;
		server_pfd.revents = 0;
		poll_args.push_back(server_pfd);

		for (Conn *conn : g_data.fd2conn) {
			if (conn == NULL) {
				continue;
			}

			struct pollfd pfd = initialize_pollfd(*conn);

			if (conn->want_read) {
				pfd.events |= POLLIN;
			}
			if (conn->want_write) {
				pfd.events |= POLLOUT;
			}

			poll_args.push_back(pfd);
		}

		int32_t timeout_ms = next_timer_ms();
		// poll_args内有server_fd和所有活跃连接的fd，poll会监视这些fd的事件
		int rv = poll(poll_args.data(), poll_args.size(), timeout_ms);
		if (rv == -1) {
			if (errno == EINTR) {
				continue;
			}
			log_errno(LogLevel::Error, "poll");
			break;
		}

		if (poll_args[0].revents & POLLIN) {
			if (accept_new_connection(server_fd) == -1) {
				break;
			}
		}

		for (size_t i = 1; i < poll_args.size(); ++i) {
			int fd = poll_args[i].fd;
			if (fd < 0 || static_cast<size_t>(fd) >= g_data.fd2conn.size()) {
				continue;
			}

			Conn *conn = g_data.fd2conn[fd];
			if (conn == NULL) {
				continue;
			}

			short ready = poll_args[i].revents;
			if (ready & (POLLERR | POLLHUP | POLLNVAL)) {
				conn->want_close = true;
			}

			bool made_progress = false;
			if (!conn->want_close && (ready & POLLIN)) {
				made_progress |= handle_read(conn, IO_MODE);
			}
			if (!conn->want_close && (ready & POLLOUT)) {
				made_progress |= handle_write(conn, IO_MODE);
			}
			if (!conn->want_close && made_progress) {
				conn_mark_active(conn);
			}
			if (conn->want_close) {
				log_message(LogLevel::Info, "client disconnected: fd=%d",
							conn->fd);
				conn_destroy(conn);
			}
		}
		// read, write完后，下个poll()会继续监视这些fd的事件，直到连接关闭
		process_timers();
	}

	for (Conn *conn : g_data.fd2conn) {
		conn_destroy(conn);
	}
}

int main(int argc, char **argv) {
	signal(SIGINT, handle_signal);
	signal(SIGTERM, handle_signal);

	int port = parse_port(argc, argv);
	int server_fd = create_server_socket(port);

	log_message(LogLevel::Info, "tcp server listening: addr=0.0.0.0 port=%d",
				port);

	event_loop(server_fd);

	close(server_fd);
	log_message(LogLevel::Info, "server stopped");

	return 0;
}
