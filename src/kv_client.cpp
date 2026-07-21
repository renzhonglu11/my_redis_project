#include "io.h"
#include "protocol.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <string>
#include <vector>

struct ExpectedResponse {
	uint8_t tag = TAG_NIL;
	std::string data;
	int64_t integer = 0;
	uint32_t err_code = 0;
};

struct ResponseFrame {
	uint32_t body_len = 0;
	uint8_t body_len_bytes[4] = {0, 0, 0, 0};
	std::vector<uint8_t> body;
};

static int parse_port(int argc, char **argv) {
	if (argc < 2) {
		return 6380;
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
	std::vector<uint8_t> body;
	append_u32(body, (uint32_t)args.size());
	for (const std::string &arg : args) {
		append_str(body, arg);
	}

	std::vector<uint8_t> framed;
	append_u32(framed, (uint32_t)body.size());
	framed.insert(framed.end(), body.begin(), body.end());
	return framed;
}

static bool send_req(int fd, const std::vector<std::string> &args) {
	std::vector<uint8_t> req = make_req(args);
	if (req.size() > 4 + MAX_MSG_SIZE) {
		fprintf(stderr, "request too long: %zu\n", req.size());
		return false;
	}

	if (write_full(fd, req.data(), req.size()) == -1) {
		perror("write");
		return false;
	}
	return true;
}

static bool read_response(int fd, ResponseFrame &out) {
	uint32_t net_len = 0;
	int32_t header_read = read_full(fd, &net_len, 4);
	if (header_read == -1) {
		perror("read");
		return false;
	}
	if (header_read != 4) {
		fprintf(stderr, "server closed before response header\n");
		return false;
	}

	memcpy(out.body_len_bytes, &net_len, 4);
	uint32_t len = ntohl(net_len);
	if (len > MAX_MSG_SIZE) {
		fprintf(stderr, "invalid response length: %u\n", len);
		return false;
	}

	out.body_len = len;
	out.body.resize(len);
	int32_t body_read = read_full(fd, out.body.data(), out.body.size());
	if (body_read == -1) {
		perror("read");
		return false;
	}
	if (body_read != (int32_t)out.body.size()) {
		fprintf(stderr, "server closed before full response body\n");
		return false;
	}
	return true;
}

static bool read_u32(const std::vector<uint8_t> &buf, size_t &pos,
					 uint32_t &out) {
	if (pos + 4 > buf.size()) {
		return false;
	}
	memcpy(&out, buf.data() + pos, 4);
	pos += 4;
	return true;
}

static bool read_i64(const std::vector<uint8_t> &buf, size_t &pos,
					 int64_t &out) {
	if (pos + 8 > buf.size()) {
		return false;
	}
	memcpy(&out, buf.data() + pos, 8);
	pos += 8;
	return true;
}

static bool read_dbl(const std::vector<uint8_t> &buf, size_t &pos,
					 double &out) {
	if (pos + 8 > buf.size()) {
		return false;
	}
	memcpy(&out, buf.data() + pos, 8);
	pos += 8;
	return true;
}

static const char *tag_name(uint8_t tag) {
	switch (tag) {
	case TAG_NIL:
		return "TAG_NIL";
	case TAG_ERR:
		return "TAG_ERR";
	case TAG_STR:
		return "TAG_STR";
	case TAG_INT:
		return "TAG_INT";
	case TAG_DBL:
		return "TAG_DBL";
	case TAG_ARR:
		return "TAG_ARR";
	default:
		return "UNKNOWN";
	}
}

static void print_indent(size_t indent) {
	for (size_t i = 0; i < indent; ++i) {
		printf(" ");
	}
}

static void print_bytes_preview(const std::vector<uint8_t> &buf, size_t pos,
								size_t len) {
	size_t limit = len < 32 ? len : 32;
	for (size_t i = 0; i < limit; ++i) {
		printf("%02x", buf[pos + i]);
		if (i + 1 < limit) {
			printf(" ");
		}
	}
	if (len > limit) {
		printf(" ...");
	}
}

static bool print_serialized_value(const std::vector<uint8_t> &body,
								   size_t &pos, size_t indent) {
	if (pos >= body.size()) {
		print_indent(indent);
		printf("<truncated>\n");
		return false;
	}

	uint8_t tag = body[pos++];
	print_indent(indent);
	printf("%s", tag_name(tag));
	switch (tag) {
	case TAG_NIL:
		printf("\n");
		return true;
	case TAG_STR: {
		uint32_t len = 0;
		if (!read_u32(body, pos, len) || pos + len > body.size()) {
			printf(" | malformed STR\n");
			return false;
		}
		printf(" | strlen=%u | bytes=", len);
		print_bytes_preview(body, pos, len);
		printf("\n");
		pos += len;
		return true;
	}
	case TAG_INT: {
		int64_t val = 0;
		if (!read_i64(body, pos, val)) {
			printf(" | malformed INT\n");
			return false;
		}
		printf(" | int64=%ld\n", val);
		return true;
	}
	case TAG_DBL: {
		double val = 0;
		if (!read_dbl(body, pos, val)) {
			printf(" | malformed DBL\n");
			return false;
		}
		printf(" | double=%g\n", val);
		return true;
	}
	case TAG_ERR: {
		uint32_t code = 0;
		uint32_t len = 0;
		if (!read_u32(body, pos, code) || !read_u32(body, pos, len) ||
			pos + len > body.size()) {
			printf(" | malformed ERR\n");
			return false;
		}
		std::string msg((const char *)body.data() + pos, len);
		printf(" | error_code=%u | msg_len=%u | msg=\"%s\"\n", code, len,
			   msg.c_str());
		pos += len;
		return true;
	}
	case TAG_ARR: {
		uint32_t count = 0;
		if (!read_u32(body, pos, count)) {
			printf(" | malformed ARR\n");
			return false;
		}
		printf(" | count=%u\n", count);
		for (uint32_t i = 0; i < count; ++i) {
			print_indent(indent + 2);
			printf("[%u] ", i);
			if (!print_serialized_value(body, pos, indent + 6)) {
				return false;
			}
		}
		return true;
	}
	default:
		printf(" | raw=");
		print_bytes_preview(body, pos, body.size() - pos);
		printf("\n");
		pos = body.size();
		return false;
	}
}

static void print_response_protocol(const char *name,
									const ResponseFrame &frame) {
	const std::vector<uint8_t> &body = frame.body;
	printf("\n%s response:\n", name);
	printf("+----------------+------------------------------+\n");
	printf("| body_len: 4B   | serialized value             |\n");
	printf("+----------------+------------------------------+\n");
	printf("| %02x %02x %02x %02x (%u) | ",
		   frame.body_len_bytes[0], frame.body_len_bytes[1],
		   frame.body_len_bytes[2], frame.body_len_bytes[3], frame.body_len);

	if (body.empty()) {
		printf("<empty>\n");
		printf("+----------------+------------------------------+\n");
		return;
	}

	size_t pos = 0;
	print_serialized_value(body, pos, 0);
	if (pos != body.size()) {
		printf("| trailing bytes: %zu\n", body.size() - pos);
	}
	printf("+----------------+------------------------------+\n");
}

static bool expect_response(const char *name, const ResponseFrame &frame,
							const ExpectedResponse &expected) {
	const std::vector<uint8_t> &actual = frame.body;
	print_response_protocol(name, frame);

	if (actual.empty() || actual[0] != expected.tag) {
		fprintf(stderr, "FAIL %s: expected tag=%u, got len=%zu tag=%u\n", name,
				expected.tag, actual.size(), actual.empty() ? 255 : actual[0]);
		return false;
	}

	size_t pos = 1;
	switch (expected.tag) {
	case TAG_NIL:
		if (pos != actual.size()) {
			fprintf(stderr, "FAIL %s: nil has trailing bytes len=%zu\n", name,
					actual.size());
			return false;
		}
		break;
	case TAG_STR: {
		uint32_t len = 0;
		if (!read_u32(actual, pos, len) || pos + len != actual.size()) {
			fprintf(stderr, "FAIL %s: malformed string len=%zu\n", name,
					actual.size());
			return false;
		}
		std::string data((const char *)actual.data() + pos, len);
		if (data != expected.data) {
			fprintf(stderr, "FAIL %s: expected data_len=%zu got=%zu\n", name,
					expected.data.size(), data.size());
			return false;
		}
		break;
	}
	case TAG_INT: {
		int64_t integer = 0;
		if (!read_i64(actual, pos, integer) || pos != actual.size() ||
			integer != expected.integer) {
			fprintf(stderr, "FAIL %s: expected int=%ld got=%ld len=%zu\n", name,
					expected.integer, integer, actual.size());
			return false;
		}
		break;
	}
	case TAG_ERR: {
		uint32_t code = 0;
		uint32_t len = 0;
		if (!read_u32(actual, pos, code) || !read_u32(actual, pos, len) ||
			pos + len != actual.size()) {
			fprintf(stderr, "FAIL %s: malformed error len=%zu\n", name,
					actual.size());
			return false;
		}
		std::string msg((const char *)actual.data() + pos, len);
		if (code != expected.err_code || msg != expected.data) {
			fprintf(stderr, "FAIL %s: expected err=%u data_len=%zu got err=%u "
							"data_len=%zu\n",
					name, expected.err_code, expected.data.size(), code,
					msg.size());
			return false;
		}
		break;
	}
	case TAG_ARR: {
		uint32_t count = 0;
		if (!read_u32(actual, pos, count) ||
			count != (uint32_t)expected.integer) {
			fprintf(stderr, "FAIL %s: expected array count=%ld got=%u\n", name,
					expected.integer, count);
			return false;
		}
		break;
	}
	default:
		fprintf(stderr, "FAIL %s: unsupported expected tag=%u\n", name,
				expected.tag);
		return false;
	}

	printf("PASS %s: tag=%u len=%zu\n", name, expected.tag, actual.size());
	return true;
}

static bool send_and_expect(int fd, const char *name,
							const std::vector<std::string> &args,
							const ExpectedResponse &expected) {
	if (!send_req(fd, args)) {
		return false;
	}

	ResponseFrame actual;
	if (!read_response(fd, actual)) {
		return false;
	}

	return expect_response(name, actual, expected);
}

int main(int argc, char **argv) {
	int port = parse_port(argc, argv);
	int fd = connect_to_server(port);
	if (fd == -1) {
		return 1;
	}

	bool ok = true;
	ok &= send_and_expect(fd, "get missing", {"get", "kv_client:missing"},
						  {TAG_NIL, "", 0, 0});
	ok &= send_and_expect(fd, "set value", {"set", "kv_client:key", "value1"},
						  {TAG_NIL, "", 0, 0});
	ok &= send_and_expect(fd, "get value", {"get", "kv_client:key"},
						  {TAG_STR, "value1", 0, 0});
	ok &= send_and_expect(fd, "overwrite value",
						  {"set", "kv_client:key", "value2"},
						  {TAG_NIL, "", 0, 0});
	ok &= send_and_expect(fd, "get overwritten", {"get", "kv_client:key"},
						  {TAG_STR, "value2", 0, 0});
	ok &= send_and_expect(fd, "set binary",
						  {"set", "kv_client:binary", std::string("a\0b", 3)},
						  {TAG_NIL, "", 0, 0});
	ok &= send_and_expect(fd, "get binary", {"get", "kv_client:binary"},
						  {TAG_STR, std::string("a\0b", 3), 0, 0});
	ok &= send_and_expect(fd, "keys", {"keys"}, {TAG_ARR, "", 2, 0});
	ok &= send_and_expect(fd, "delete key", {"del", "kv_client:key"},
						  {TAG_INT, "", 1, 0});
	ok &= send_and_expect(fd, "get deleted", {"get", "kv_client:key"},
						  {TAG_NIL, "", 0, 0});
	ok &= send_and_expect(fd, "invalid command", {"unknown"},
						  {TAG_ERR, "ERR unrecognized command", 0, 1});

	close(fd);
	return ok ? 0 : 1;
}
