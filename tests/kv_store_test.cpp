#include "kv_store.h"
#include "protocol.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

static bool read_u8(const Buffer &buf, size_t &pos, uint8_t &out) {
	if (pos + 1 > buf.size()) {
		return false;
	}
	out = buf.bytes()[pos++];
	return true;
}

static bool read_u32(const Buffer &buf, size_t &pos, uint32_t &out) {
	if (pos + 4 > buf.size()) {
		return false;
	}
	memcpy(&out, buf.bytes() + pos, 4);
	pos += 4;
	return true;
}

static bool read_i64(const Buffer &buf, size_t &pos, int64_t &out) {
	if (pos + 8 > buf.size()) {
		return false;
	}
	memcpy(&out, buf.bytes() + pos, 8);
	pos += 8;
	return true;
}

static bool expect_nil(const char *name, const Buffer &buf) {
	size_t pos = 0;
	uint8_t tag = 0;
	if (!read_u8(buf, pos, tag) || tag != TAG_NIL || pos != buf.size()) {
		fprintf(stderr, "FAIL %s: expected nil, got len=%zu tag=%u\n", name,
				buf.size(), tag);
		return false;
	}
	return true;
}

static bool expect_str(const char *name, const Buffer &buf,
					   const std::string &expected) {
	size_t pos = 0;
	uint8_t tag = 0;
	uint32_t len = 0;
	if (!read_u8(buf, pos, tag) || tag != TAG_STR ||
		!read_u32(buf, pos, len) || pos + len != buf.size()) {
		fprintf(stderr, "FAIL %s: expected str frame, got len=%zu tag=%u\n",
				name, buf.size(), tag);
		return false;
	}

	std::string actual((const char *)buf.bytes() + pos, len);
	if (actual != expected) {
		fprintf(stderr, "FAIL %s: expected data_len=%zu got=%zu\n", name,
				expected.size(), actual.size());
		return false;
	}
	return true;
}

static bool expect_int(const char *name, const Buffer &buf, int64_t expected) {
	size_t pos = 0;
	uint8_t tag = 0;
	int64_t actual = 0;
	if (!read_u8(buf, pos, tag) || tag != TAG_INT ||
		!read_i64(buf, pos, actual) || pos != buf.size()) {
		fprintf(stderr, "FAIL %s: expected int frame, got len=%zu tag=%u\n",
				name, buf.size(), tag);
		return false;
	}
	if (actual != expected) {
		fprintf(stderr, "FAIL %s: expected int=%ld got=%ld\n", name, expected,
				actual);
		return false;
	}
	return true;
}

static bool expect_arr_strings(const char *name, const Buffer &buf,
							   std::vector<std::string> expected) {
	size_t pos = 0;
	uint8_t tag = 0;
	uint32_t count = 0;
	if (!read_u8(buf, pos, tag) || tag != TAG_ARR ||
		!read_u32(buf, pos, count) || count != expected.size()) {
		fprintf(stderr, "FAIL %s: expected array count=%zu, got len=%zu "
						"tag=%u count=%u\n",
				name, expected.size(), buf.size(), tag, count);
		return false;
	}

	std::vector<std::string> actual;
	for (uint32_t i = 0; i < count; ++i) {
		uint8_t elem_tag = 0;
		uint32_t len = 0;
		if (!read_u8(buf, pos, elem_tag) || elem_tag != TAG_STR ||
			!read_u32(buf, pos, len) || pos + len > buf.size()) {
			fprintf(stderr, "FAIL %s: malformed string element index=%u\n",
					name, i);
			return false;
		}
		actual.push_back(std::string((const char *)buf.bytes() + pos, len));
		pos += len;
	}

	if (pos != buf.size()) {
		fprintf(stderr, "FAIL %s: array has trailing bytes=%zu\n", name,
				buf.size() - pos);
		return false;
	}

	std::sort(actual.begin(), actual.end());
	std::sort(expected.begin(), expected.end());
	if (actual != expected) {
		fprintf(stderr, "FAIL %s: array keys mismatch\n", name);
		return false;
	}
	return true;
}

static bool test_missing_key() {
	std::vector<std::string> cmd = {"get", "kv_store_test:missing"};
	Buffer out;
	bool ok = kv_get(cmd, out);
	ok &= expect_nil("missing key", out);
	return ok;
}

static bool test_set_get_overwrite_delete() {
	const std::string key = "kv_store_test:key";
	bool ok = true;

	std::vector<std::string> set_cmd = {"set", key, "value1"};
	Buffer set_out;
	ok &= kv_set(set_cmd, set_out);
	ok &= expect_nil("set initial", set_out);

	std::vector<std::string> get_cmd = {"get", key};
	Buffer get_out;
	ok &= kv_get(get_cmd, get_out);
	ok &= expect_str("get initial", get_out, "value1");

	std::vector<std::string> update_cmd = {"set", key, "value2"};
	Buffer update_out;
	ok &= kv_set(update_cmd, update_out);
	ok &= expect_nil("set overwrite", update_out);

	Buffer get_updated;
	ok &= kv_get(get_cmd, get_updated);
	ok &= expect_str("get overwritten", get_updated, "value2");

	std::vector<std::string> del_cmd = {"del", key};
	Buffer del_out;
	ok &= kv_del(del_cmd, del_out);
	ok &= expect_int("delete existing", del_out, 1);

	Buffer get_deleted;
	ok &= kv_get(get_cmd, get_deleted);
	ok &= expect_nil("get deleted", get_deleted);

	Buffer del_missing;
	ok &= kv_del(del_cmd, del_missing);
	ok &= expect_int("delete missing", del_missing, 0);

	return ok;
}

static bool test_binary_key_value() {
	const std::string key("kv_store_test:\0binary", 21);
	std::string value("a\0b", 3);
	bool ok = true;

	std::vector<std::string> set_cmd = {"set", key, value};
	Buffer set_out;
	ok &= kv_set(set_cmd, set_out);
	ok &= expect_nil("set binary", set_out);

	std::vector<std::string> get_cmd = {"get", key};
	Buffer get_out;
	ok &= kv_get(get_cmd, get_out);
	ok &= expect_str("get binary", get_out, value);

	std::vector<std::string> del_cmd = {"del", key};
	Buffer del_out;
	ok &= kv_del(del_cmd, del_out);
	ok &= expect_int("delete binary", del_out, 1);
	return ok;
}

static bool test_keys() {
	const std::string key1 = "kv_store_test:keys:1";
	const std::string key2 = "kv_store_test:keys:2";
	bool ok = true;

	std::vector<std::string> set_cmd1 = {"set", key1, "value1"};
	Buffer set_out1;
	ok &= kv_set(set_cmd1, set_out1);
	ok &= expect_nil("set keys 1", set_out1);

	std::vector<std::string> set_cmd2 = {"set", key2, "value2"};
	Buffer set_out2;
	ok &= kv_set(set_cmd2, set_out2);
	ok &= expect_nil("set keys 2", set_out2);

	std::vector<std::string> keys_cmd = {"keys"};
	Buffer keys_out;
	ok &= kv_keys(keys_cmd, keys_out);
	ok &= expect_arr_strings("keys", keys_out, {key1, key2});

	std::vector<std::string> del_cmd1 = {"del", key1};
	std::vector<std::string> del_cmd2 = {"del", key2};
	Buffer del_out1;
	Buffer del_out2;
	ok &= kv_del(del_cmd1, del_out1);
	ok &= kv_del(del_cmd2, del_out2);
	return ok;
}

int main() {
	bool ok = true;
	ok &= test_missing_key();
	ok &= test_set_get_overwrite_delete();
	ok &= test_binary_key_value();
	ok &= test_keys();

	if (ok) {
		printf("PASS kv_store_test\n");
		return 0;
	}

	fprintf(stderr, "kv_store_test failed\n");
	return 1;
}
