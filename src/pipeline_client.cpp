#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "io.h"

static const size_t k_max_msg = 32 << 20;

static int parse_port(int argc, char **argv) {
	if (argc < 2) {
		return 6379;
	}

	char *end = NULL;
	long port = strtol(argv[1], &end, 10);
	if (*argv[1] == '\0' || *end != '\0' || port < 1 || port > 65535) {
		fprintf(stderr, "Usage: %s [port]\n", argv[0]);
		exit(EXIT_FAILURE);
	}

	return (int)port;
}

static int connect_to_server(int port) {
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd == -1) {
		perror("socket");
		return -1;
	}

	struct sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_port = htons((uint16_t)port);
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

	if (connect(fd, (struct sockaddr *)&address, sizeof(address)) == -1) {
		perror("connect");
		close(fd);
		return -1;
	}

	return fd;
}

static int32_t send_req(int fd, const void *data, size_t len) {
	if (len > k_max_msg) {
		fprintf(stderr, "request too long: %zu\n", len);
		return -1;
	}

	uint32_t net_len = htonl((uint32_t)len);
	std::vector<uint8_t> write_buffer(4 + len);

	memcpy(write_buffer.data(), &net_len, 4);
	memcpy(write_buffer.data() + 4, data, len);

	if (write_full(fd, write_buffer.data(), write_buffer.size()) == -1) {
		perror("write");
		return -1;
	}

	return 0;
}

static int32_t read_res(int fd) {
	uint32_t response_len = 0;
	int32_t header_read = read_full(fd, &response_len, 4);
	if (header_read == -1) {
		perror("read");
		return -1;
	}

	if (header_read != 4) {
		fprintf(stderr, "server closed before response header\n");
		return -1;
	}

	response_len = ntohl(response_len);

	if (response_len > k_max_msg) {
		fprintf(stderr, "response too long: %u\n", response_len);
		return -1;
	}

	std::vector<uint8_t> read_buffer(response_len);
	int32_t body_read = read_full(fd, read_buffer.data(), response_len);
	if (body_read == -1) {
		perror("read");
		return -1;
	}

	if (body_read != (int32_t)response_len) {
		fprintf(stderr, "server closed before full response body\n");
		return -1;
	}

	size_t preview_len = response_len < 80 ? response_len : 80;
	printf("Received: %u bytes: %.*s%s\n", response_len, (int)preview_len,
		   (const char *)read_buffer.data(),
		   response_len > preview_len ? "..." : "");
	return 0;
}

int main(int argc, char **argv) {
	int port = parse_port(argc, argv);
	int fd = connect_to_server(port);
	if (fd == -1) {
		exit(EXIT_FAILURE);
	}

	std::vector<std::string> query_list = {
		"hello1",
		"hello2",
		"hello3",
		std::string(k_max_msg, 'z'),
		"hello5",
	};

	for (const std::string &s : query_list) {
		int32_t err = send_req(fd, s.data(), s.size());
		if (err) {
			close(fd);
			exit(EXIT_FAILURE);
		}
		printf("Sent: %zu bytes\n", s.size());
	}

	for (size_t i = 0; i < query_list.size(); ++i) {
		int32_t err = read_res(fd);
		if (err) {
			close(fd);
			exit(EXIT_FAILURE);
		}
	}

	close(fd);
	return 0;
}
