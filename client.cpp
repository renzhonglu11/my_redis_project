#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "io.h"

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

static void append_u32(std::vector<uint8_t> &buf, uint32_t value) {
	uint32_t net_value = htonl(value);
	const uint8_t *p = (const uint8_t *)&net_value;
	buf.insert(buf.end(), p, p + 4);
}

static void append_str(std::vector<uint8_t> &buf, const std::string &s) {
	append_u32(buf, (uint32_t)s.size());
	buf.insert(buf.end(), s.begin(), s.end());
}

static std::vector<uint8_t> make_req(const std::vector<std::string> &args) {
	std::vector<uint8_t> req;
	append_u32(req, (uint32_t)args.size());
	for (const std::string &arg : args) {
		append_str(req, arg);
	}
	return req;
}

int main(int argc, char **argv) {

	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd == -1) {
		perror("socket");
		exit(EXIT_FAILURE);
	}

	int port = parse_port(argc, argv);
	struct sockaddr_in address;
	memset(&address, 0, sizeof(address));
	address.sin_family = AF_INET;
	address.sin_port = htons((uint16_t)port);
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

	int rv = connect(fd, (struct sockaddr *)&address, sizeof(address));

	if (rv == -1) {
		perror("connect");
		close(fd);
		exit(EXIT_FAILURE);
	}

	std::vector<uint8_t> message = make_req({"set", "hello", "world"});
	uint32_t message_len = (uint32_t)message.size();
	uint32_t message_net_len = htonl(message_len);
	char write_buffer[4 + 4096];

	memcpy(write_buffer, &message_net_len, 4);
	memcpy(&write_buffer[4], message.data(), message_len);

	if (write_full(fd, write_buffer, 4 + message_len) == -1) {
		perror("write");
		close(fd);
		exit(EXIT_FAILURE);
	}

	char read_buffer[4 + 4096];
	int32_t header_read = read_full(fd, read_buffer, 4);
	if (header_read == -1) {
		perror("read");
		close(fd);
		exit(EXIT_FAILURE);
	}

	if (header_read != 4) {
		fprintf(stderr, "server closed before response header\n");
		close(fd);
		exit(EXIT_FAILURE);
	}

	uint32_t response_len = 0;
	memcpy(&response_len, read_buffer, 4);
	response_len = ntohl(response_len);

	if (response_len > 4096) {
		fprintf(stderr, "response too long: %u\n", response_len);
		close(fd);
		exit(EXIT_FAILURE);
	}

	int32_t body_read = read_full(fd, &read_buffer[4], response_len);
	if (body_read == -1) {
		perror("read");
		close(fd);
		exit(EXIT_FAILURE);
	}

	if (body_read != (int32_t)response_len) {
		fprintf(stderr, "server closed before full response body\n");
		close(fd);
		exit(EXIT_FAILURE);
	}

	if (response_len < 4) {
		fprintf(stderr, "invalid response: too short\n");
		close(fd);
		exit(EXIT_FAILURE);
	}

	uint32_t status = 0;
	memcpy(&status, &read_buffer[4], 4);
	status = ntohl(status);
	uint32_t data_len = response_len - 4;

	printf("Received status=%u data_len=%u\n", status, data_len);
	if (data_len > 0) {
		printf("data: %.*s\n", (int)data_len, &read_buffer[8]);
	}
	close(fd);

	return 0;
}
