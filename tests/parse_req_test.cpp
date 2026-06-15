#include "server_request.h"

#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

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

static bool expect_success(const char *name, const std::vector<uint8_t> &req,
						   const std::vector<std::string> &expected) {
	std::vector<std::string> actual;
	int32_t rc = parse_req(req.data(), req.size(), actual);
	if (rc != 0 || actual != expected) {
		fprintf(stderr, "FAIL %s: rc=%d, parsed=%zu, expected=%zu\n", name, rc,
				actual.size(), expected.size());
		return false;
	}
	printf("PASS %s\n", name);
	return true;
}

static bool expect_failure(const char *name, const std::vector<uint8_t> &req) {
	std::vector<std::string> actual = {"keep"};
	int32_t rc = parse_req(req.data(), req.size(), actual);
	if (rc == 0 || actual != std::vector<std::string>{"keep"}) {
		fprintf(stderr, "FAIL %s: expected parse failure without output changes\n",
				name);
		return false;
	}
	printf("PASS %s\n", name);
	return true;
}

int main() {
	bool ok = true;

	ok &= expect_success("basic command", make_req({"set", "key", "value"}),
						 {"set", "key", "value"});

	std::string with_null("a\0b", 3);
	ok &= expect_success("binary safe strings",
						 make_req({"key with spaces", "x|y\r\nz", with_null}),
						 {"key with spaces", "x|y\r\nz", with_null});

	ok &= expect_success("empty request", make_req({}), {});

	std::vector<uint8_t> truncated = make_req({"get", "abc"});
	truncated.pop_back();
	ok &= expect_failure("truncated string", truncated);

	std::vector<uint8_t> extra = make_req({"ping"});
	extra.push_back('x');
	ok &= expect_failure("extra bytes", extra);

	std::vector<uint8_t> short_header = {0, 0, 0};
	ok &= expect_failure("short nstr", short_header);

	return ok ? 0 : 1;
}