#include "kv_store.h"
#include "protocol.h"
#include "server_request.h"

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

static bool read_dbl(const Buffer &buf, size_t &pos, double &out) {
	if (pos + sizeof(out) > buf.size()) {
		return false;
	}
	memcpy(&out, buf.bytes() + pos, sizeof(out));
	pos += sizeof(out);
	return true;
}

static void print_response(const Buffer &buf) {
	size_t pos = 0;
	uint8_t tag = 0;
	if (!read_u8(buf, pos, tag)) {
		printf("actual=<malformed empty response>\n");
		return;
	}

	if (tag == TAG_NIL && pos == buf.size()) {
		printf("actual=nil\n");
		return;
	}
	if (tag == TAG_INT) {
		int64_t value = 0;
		if (read_i64(buf, pos, value) && pos == buf.size()) {
			printf("actual=int %ld\n", value);
			return;
		}
	}
	if (tag == TAG_DBL) {
		double value = 0;
		if (read_dbl(buf, pos, value) && pos == buf.size()) {
			printf("actual=double %g\n", value);
			return;
		}
	}
	if (tag == TAG_ERR) {
		uint32_t code = 0;
		uint32_t len = 0;
		if (read_u32(buf, pos, code) && read_u32(buf, pos, len) &&
			pos + len == buf.size()) {
			printf("actual=error code=%u msg=%.*s\n", code, (int)len,
					(const char *)buf.bytes() + pos);
			return;
		}
	}
	printf("actual=<malformed response, tag=%u len=%zu>\n", tag, buf.size());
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

static bool expect_dbl(const char *name, const Buffer &buf, double expected) {
	size_t pos = 0;
	uint8_t tag = 0;
	double actual = 0;
	if (!read_u8(buf, pos, tag) || tag != TAG_DBL ||
		!read_dbl(buf, pos, actual) || pos != buf.size()) {
		fprintf(stderr, "FAIL %s: expected double frame, got len=%zu tag=%u\n",
				name, buf.size(), tag);
		return false;
	}
	if (actual != expected) {
		fprintf(stderr, "FAIL %s: expected double=%g got=%g\n", name, expected,
				actual);
		return false;
	}
	return true;
}

static bool expect_err(const char *name, const Buffer &buf, uint32_t expected_code,
					   const std::string &expected_msg) {
	size_t pos = 0;
	uint8_t tag = 0;
	uint32_t code = 0;
	uint32_t len = 0;
	if (!read_u8(buf, pos, tag) || tag != TAG_ERR ||
		!read_u32(buf, pos, code) || !read_u32(buf, pos, len) ||
		pos + len != buf.size()) {
		fprintf(stderr, "FAIL %s: expected error frame, got len=%zu tag=%u\n",
				name, buf.size(), tag);
		return false;
	}

	std::string msg((const char *)buf.bytes() + pos, len);
	if (code != expected_code || msg != expected_msg) {
		fprintf(stderr, "FAIL %s: expected error code=%u msg=%s, got code=%u msg=%s\n",
				name, expected_code, expected_msg.c_str(), code, msg.c_str());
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

struct ZQueryItem {
	std::string name;
	double score;
};

static bool expect_arr_zquery_items(const char *name, const Buffer &buf,
									const std::vector<ZQueryItem> &expected) {
	size_t pos = 0;
	uint8_t tag = 0;
	uint32_t count = 0;
	if (!read_u8(buf, pos, tag) || tag != TAG_ARR ||
		!read_u32(buf, pos, count) || count != expected.size() * 2) {
		fprintf(stderr, "FAIL %s: expected zquery array count=%zu, got tag=%u count=%u\n",
				name, expected.size() * 2, tag, count);
		return false;
	}

	for (size_t i = 0; i < expected.size(); ++i) {
		uint8_t name_tag = 0;
		uint32_t name_len = 0;
		if (!read_u8(buf, pos, name_tag) || name_tag != TAG_STR ||
			!read_u32(buf, pos, name_len) || pos + name_len > buf.size()) {
			fprintf(stderr, "FAIL %s: malformed name at pair=%zu\n", name, i);
			return false;
		}
		std::string actual_name((const char *)buf.bytes() + pos, name_len);
		pos += name_len;

		uint8_t score_tag = 0;
		double actual_score = 0;
		if (!read_u8(buf, pos, score_tag) || score_tag != TAG_DBL ||
			!read_dbl(buf, pos, actual_score)) {
			fprintf(stderr, "FAIL %s: malformed score at pair=%zu\n", name, i);
			return false;
		}
		if (actual_name != expected[i].name || actual_score != expected[i].score) {
			fprintf(stderr,
					"FAIL %s: pair=%zu expected=(%s, %g) got=(%s, %g)\n",
					name, i, expected[i].name.c_str(), expected[i].score,
					actual_name.c_str(), actual_score);
			return false;
		}
	}

	if (pos != buf.size()) {
		fprintf(stderr, "FAIL %s: array has trailing bytes=%zu\n", name,
				buf.size() - pos);
		return false;
	}
	return true;
}

static void print_zquery_response(const Buffer &buf) {
	size_t pos = 0;
	uint8_t tag = 0;
	uint32_t count = 0;
	if (!read_u8(buf, pos, tag) || tag != TAG_ARR ||
		!read_u32(buf, pos, count) || count % 2 != 0) {
		print_response(buf);
		return;
	}

	printf("actual=array [");
	for (uint32_t i = 0; i < count; i += 2) {
		uint8_t name_tag = 0;
		uint32_t name_len = 0;
		uint8_t score_tag = 0;
		double score = 0;
		if (!read_u8(buf, pos, name_tag) || name_tag != TAG_STR ||
			!read_u32(buf, pos, name_len) || pos + name_len > buf.size()) {
			printf("<malformed>]\n");
			return;
		}
		const char *member = (const char *)buf.bytes() + pos;
		pos += name_len;
		if (!read_u8(buf, pos, score_tag) || score_tag != TAG_DBL ||
			!read_dbl(buf, pos, score)) {
			printf("<malformed>]\n");
			return;
		}
		printf("%s%.*s:%g", i == 0 ? "" : ", ", (int)name_len, member,
				score);
	}
	printf("]%s\n", pos == buf.size() ? "" : " <trailing bytes>");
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

static bool test_do_set_insert_and_overwrite() {
	const std::string key = "kv_store_test:do_set";
	bool ok = true;

	std::vector<std::string> set_cmd = {"set", key, "value1"};
	Buffer set_out;
	ok &= do_set(set_cmd, set_out);
	ok &= expect_nil("do_set initial", set_out);

	std::vector<std::string> get_initial_cmd = {"get", key};
	Buffer get_initial_out;
	ok &= kv_get(get_initial_cmd, get_initial_out);
	ok &= expect_str("do_set get initial", get_initial_out, "value1");

	std::vector<std::string> update_cmd = {"set", key, "value2"};
	Buffer update_out;
	ok &= do_set(update_cmd, update_out);
	ok &= expect_nil("do_set overwrite", update_out);

	std::vector<std::string> get_updated_cmd = {"get", key};
	Buffer get_updated_out;
	ok &= kv_get(get_updated_cmd, get_updated_out);
	ok &= expect_str("do_set get overwritten", get_updated_out, "value2");

	std::vector<std::string> del_cmd = {"del", key};
	Buffer del_out;
	ok &= kv_del(del_cmd, del_out);
	ok &= expect_int("do_set cleanup", del_out, 1);

	return ok;
}

static bool test_do_get_existing_and_missing() {
	const std::string key = "kv_store_test:do_get";
	bool ok = true;

	std::vector<std::string> set_cmd = {"set", key, "value"};
	Buffer set_out;
	ok &= do_set(set_cmd, set_out);
	ok &= expect_nil("do_get setup", set_out);

	std::vector<std::string> get_cmd = {"get", key};
	Buffer get_out;
	ok &= do_get(get_cmd, get_out);
	ok &= expect_str("do_get existing", get_out, "value");

	std::vector<std::string> missing_cmd = {
		"get", "kv_store_test:do_get:missing"};
	Buffer missing_out;
	ok &= do_get(missing_cmd, missing_out);
	ok &= expect_nil("do_get missing", missing_out);

	std::vector<std::string> cleanup_cmd = {"del", key};
	Buffer cleanup_out;
	ok &= do_del(cleanup_cmd, cleanup_out);
	ok &= expect_int("do_get cleanup", cleanup_out, 1);

	return ok;
}

static bool test_do_del_existing_and_missing() {
	const std::string key = "kv_store_test:do_del";
	bool ok = true;

	std::vector<std::string> set_cmd = {"set", key, "value"};
	Buffer set_out;
	ok &= do_set(set_cmd, set_out);
	ok &= expect_nil("do_del setup", set_out);

	std::vector<std::string> del_cmd = {"del", key};
	Buffer del_out;
	ok &= do_del(del_cmd, del_out);
	ok &= expect_int("do_del existing", del_out, 1);

	std::vector<std::string> get_cmd = {"get", key};
	Buffer get_out;
	ok &= do_get(get_cmd, get_out);
	ok &= expect_nil("do_del removed value", get_out);

	std::vector<std::string> del_missing_cmd = {"del", key};
	Buffer del_missing_out;
	ok &= do_del(del_missing_cmd, del_missing_out);
	ok &= expect_int("do_del missing", del_missing_out, 0);

	return ok;
}

static bool test_do_keys() {
	const std::string key1 = "kv_store_test:do_keys:1";
	const std::string key2 = "kv_store_test:do_keys:2";
	bool ok = true;

	std::vector<std::string> set_cmd1 = {"set", key1, "value1"};
	std::vector<std::string> set_cmd2 = {"set", key2, "value2"};
	Buffer set_out1;
	Buffer set_out2;
	ok &= do_set(set_cmd1, set_out1);
	ok &= expect_nil("do_keys setup 1", set_out1);
	ok &= do_set(set_cmd2, set_out2);
	ok &= expect_nil("do_keys setup 2", set_out2);

	std::vector<std::string> keys_cmd = {"keys"};
	Buffer keys_out;
	ok &= do_keys(keys_cmd, keys_out);
	ok &= expect_arr_strings("do_keys", keys_out, {key1, key2});

	std::vector<std::string> del_cmd1 = {"del", key1};
	std::vector<std::string> del_cmd2 = {"del", key2};
	Buffer del_out1;
	Buffer del_out2;
	ok &= do_del(del_cmd1, del_out1);
	ok &= expect_int("do_keys cleanup 1", del_out1, 1);
	ok &= do_del(del_cmd2, del_out2);
	ok &= expect_int("do_keys cleanup 2", del_out2, 1);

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

static bool test_do_zadd_and_zscore() {
	const std::string key = "kv_store_test:zadd";
	bool ok = true;

	std::vector<std::string> add_cmd = {"zadd", key, "1.5", "alice"};
	Buffer add_out;
	printf("  ZADD %s 1.5 alice -> expect added=1\n", key.c_str());
	ok &= do_zadd(add_cmd, add_out);
	printf("    ");
	print_response(add_out);
	ok &= expect_int("zadd new member", add_out, 1);

	std::vector<std::string> score_cmd = {"zscore", key, "alice"};
	Buffer score_out;
	printf("  ZSCORE %s alice -> expect score=1.5\n", key.c_str());
	ok &= do_zscore(score_cmd, score_out);
	printf("    ");
	print_response(score_out);
	ok &= expect_dbl("zscore new member", score_out, 1.5);

	std::vector<std::string> update_cmd = {"zadd", key, "2.75", "alice"};
	Buffer update_out;
	printf("  ZADD %s 2.75 alice -> expect added=0 (update)\n",
			key.c_str());
	ok &= do_zadd(update_cmd, update_out);
	printf("    ");
	print_response(update_out);
	ok &= expect_int("zadd existing member", update_out, 0);

	std::vector<std::string> updated_score_cmd = {"zscore", key, "alice"};
	Buffer updated_score_out;
	printf("  ZSCORE %s alice -> expect score=2.75\n", key.c_str());
	ok &= do_zscore(updated_score_cmd, updated_score_out);
	printf("    ");
	print_response(updated_score_out);
	ok &= expect_dbl("zscore updated member", updated_score_out, 2.75);

	std::vector<std::string> missing_member_cmd = {"zscore", key, "bob"};
	Buffer missing_member_out;
	printf("  ZSCORE %s bob -> expect nil\n", key.c_str());
	ok &= do_zscore(missing_member_cmd, missing_member_out);
	printf("    ");
	print_response(missing_member_out);
	ok &= expect_nil("zscore missing member", missing_member_out);

	std::vector<std::string> cleanup_cmd = {"del", key};
	Buffer cleanup_out;
	ok &= do_del(cleanup_cmd, cleanup_out);
	ok &= expect_int("zadd cleanup", cleanup_out, 1);
	return ok;
}

static bool test_do_zrem() {
	const std::string key = "kv_store_test:zrem";
	bool ok = true;

	std::vector<std::string> add_cmd = {"zadd", key, "4", "alice"};
	Buffer add_out;
	printf("  ZADD %s 4 alice -> expect added=1\n", key.c_str());
	ok &= do_zadd(add_cmd, add_out);
	printf("    ");
	print_response(add_out);
	ok &= expect_int("zrem setup", add_out, 1);

	std::vector<std::string> rem_cmd = {"zrem", key, "alice"};
	Buffer rem_out;
	printf("  ZREM %s alice -> expect removed=1\n", key.c_str());
	ok &= do_zrem(rem_cmd, rem_out);
	printf("    ");
	print_response(rem_out);
	ok &= expect_int("zrem existing member", rem_out, 1);

	std::vector<std::string> score_cmd = {"zscore", key, "alice"};
	Buffer score_out;
	printf("  ZSCORE %s alice -> expect nil after removal\n", key.c_str());
	ok &= do_zscore(score_cmd, score_out);
	printf("    ");
	print_response(score_out);
	ok &= expect_nil("zrem removed member", score_out);

	std::vector<std::string> rem_missing_cmd = {"zrem", key, "alice"};
	Buffer rem_missing_out;
	printf("  ZREM %s alice -> expect removed=0\n", key.c_str());
	ok &= do_zrem(rem_missing_cmd, rem_missing_out);
	printf("    ");
	print_response(rem_missing_out);
	ok &= expect_int("zrem missing member", rem_missing_out, 0);

	std::vector<std::string> missing_key_cmd = {
		"zrem", "kv_store_test:zrem:missing", "alice"};
	Buffer missing_key_out;
	printf("  ZREM kv_store_test:zrem:missing alice -> expect removed=0\n");
	ok &= do_zrem(missing_key_cmd, missing_key_out);
	printf("    ");
	print_response(missing_key_out);
	ok &= expect_int("zrem missing key", missing_key_out, 0);

	std::vector<std::string> cleanup_cmd = {"del", key};
	Buffer cleanup_out;
	ok &= do_del(cleanup_cmd, cleanup_out);
	ok &= expect_int("zrem cleanup", cleanup_out, 1);
	return ok;
}

static bool test_do_zrank() {
	const std::string key = "kv_store_test:zrank";
	const ZQueryItem entries[] = {
		{"bob", 20.0},
		{"alice", 10.0},
		{"dave", 20.0},
		{"carol", 15.0},
	};
	bool ok = true;

	for (const ZQueryItem &entry : entries) {
		std::vector<std::string> add_cmd = {
			"zadd", key, std::to_string(entry.score), entry.name};
		Buffer add_out;
		ok &= do_zadd(add_cmd, add_out);
		ok &= expect_int("zrank setup", add_out, 1);
	}

	struct RankExpectation {
		const char *member;
		int64_t rank;
	};
	const RankExpectation expectations[] = {
		{"alice", 0},
		{"carol", 1},
		{"bob", 2},
		{"dave", 3},
	};
	for (const RankExpectation &expectation : expectations) {
		std::vector<std::string> rank_cmd = {"zrank", key, expectation.member};
		Buffer rank_out;
		printf("  ZRANK %s %s -> expect rank=%ld\n", key.c_str(),
				expectation.member, expectation.rank);
		ok &= do_zrank(rank_cmd, rank_out);
		printf("    ");
		print_response(rank_out);
		ok &= expect_int("zrank existing member", rank_out, expectation.rank);
	}

	std::vector<std::string> update_cmd = {"zadd", key, "5", "bob"};
	Buffer update_out;
	ok &= do_zadd(update_cmd, update_out);
	ok &= expect_int("zrank update score", update_out, 0);

	std::vector<std::string> updated_rank_cmd = {"zrank", key, "bob"};
	Buffer updated_rank_out;
	printf("  ZRANK %s bob after score update -> expect rank=0\n", key.c_str());
	ok &= do_zrank(updated_rank_cmd, updated_rank_out);
	printf("    ");
	print_response(updated_rank_out);
	ok &= expect_int("zrank after score update", updated_rank_out, 0);

	std::vector<std::string> missing_member_cmd = {"zrank", key, "nobody"};
	Buffer missing_member_out;
	ok &= do_zrank(missing_member_cmd, missing_member_out);
	ok &= expect_nil("zrank missing member", missing_member_out);

	std::vector<std::string> missing_key_cmd = {
		"zrank", "kv_store_test:zrank:missing", "alice"};
	Buffer missing_key_out;
	ok &= do_zrank(missing_key_cmd, missing_key_out);
	ok &= expect_nil("zrank missing key", missing_key_out);

	const std::string wrong_type_key = "kv_store_test:zrank:wrong_type";
	std::vector<std::string> set_cmd = {"set", wrong_type_key, "value"};
	Buffer set_out;
	ok &= do_set(set_cmd, set_out);
	ok &= expect_nil("zrank wrong type setup", set_out);

	std::vector<std::string> wrong_type_cmd = {"zrank", wrong_type_key, "alice"};
	Buffer wrong_type_out;
	ok &= do_zrank(wrong_type_cmd, wrong_type_out);
	ok &= expect_err("zrank wrong type", wrong_type_out, 3, "not a zset value");

	std::vector<std::string> wrong_type_cleanup_cmd = {"del", wrong_type_key};
	Buffer wrong_type_cleanup_out;
	ok &= do_del(wrong_type_cleanup_cmd, wrong_type_cleanup_out);
	ok &= expect_int("zrank wrong type cleanup", wrong_type_cleanup_out, 1);

	std::vector<std::string> cleanup_cmd = {"del", key};
	Buffer cleanup_out;
	ok &= do_del(cleanup_cmd, cleanup_out);
	ok &= expect_int("zrank cleanup", cleanup_out, 1);
	return ok;
}

static bool test_do_zcount() {
	const std::string key = "kv_store_test:zcount";
	const ZQueryItem entries[] = {
		{"alice", 10.0}, {"bob", 20.0},  {"carol", 35.0},
		{"dave", 50.0},  {"erin", 50.0}, {"frank", 70.0},
	};
	bool ok = true;

	for (const ZQueryItem &entry : entries) {
		std::vector<std::string> add_cmd = {
			"zadd", key, std::to_string(entry.score), entry.name};
		Buffer add_out;
		ok &= do_zadd(add_cmd, add_out);
		ok &= expect_int("zcount setup", add_out, 1);
	}

	struct CountExpectation {
		const char *min_score;
		const char *max_score;
		int64_t count;
	};
	const CountExpectation expectations[] = {
		{"20", "50", 4}, // both boundaries are inclusive
		{"50", "50", 2}, // two members have score 50
		{"21", "49", 1},
		{"51", "69", 0},
		{"80", "90", 0},
		{"60", "40", 0}, // reversed range
	};

	for (const CountExpectation &expectation : expectations) {
		std::vector<std::string> count_cmd = {
			"zcount", key, expectation.min_score, expectation.max_score};
		Buffer count_out;
		printf("  ZCOUNT %s %s %s -> expect count=%ld\n", key.c_str(),
				expectation.min_score, expectation.max_score,
				expectation.count);
		ok &= do_zcount(count_cmd, count_out);
		printf("    ");
		print_response(count_out);
		ok &= expect_int("zcount range", count_out, expectation.count);
	}

	std::vector<std::string> missing_key_cmd = {
		"zcount", "kv_store_test:zcount:missing", "20", "50"};
	Buffer missing_key_out;
	ok &= do_zcount(missing_key_cmd, missing_key_out);
	ok &= expect_int("zcount missing key", missing_key_out, 0);

	std::vector<std::string> invalid_min_cmd = {
		"zcount", key, "not-a-number", "50"};
	Buffer invalid_min_out;
	ok &= do_zcount(invalid_min_cmd, invalid_min_out);
	ok &= expect_err("zcount invalid min", invalid_min_out, 4,
				 "invalid min or max");

	std::vector<std::string> invalid_max_cmd = {
		"zcount", key, "20", "not-a-number"};
	Buffer invalid_max_out;
	ok &= do_zcount(invalid_max_cmd, invalid_max_out);
	ok &= expect_err("zcount invalid max", invalid_max_out, 4,
				 "invalid min or max");

	const std::string wrong_type_key = "kv_store_test:zcount:wrong_type";
	std::vector<std::string> set_cmd = {"set", wrong_type_key, "value"};
	Buffer set_out;
	ok &= do_set(set_cmd, set_out);
	ok &= expect_nil("zcount wrong type setup", set_out);

	std::vector<std::string> wrong_type_cmd = {
		"zcount", wrong_type_key, "20", "50"};
	Buffer wrong_type_out;
	ok &= do_zcount(wrong_type_cmd, wrong_type_out);
	ok &= expect_err("zcount wrong type", wrong_type_out, 3, "not a zset value");

	std::vector<std::string> wrong_type_cleanup_cmd = {"del", wrong_type_key};
	Buffer wrong_type_cleanup_out;
	ok &= do_del(wrong_type_cleanup_cmd, wrong_type_cleanup_out);
	ok &= expect_int("zcount wrong type cleanup", wrong_type_cleanup_out, 1);

	std::vector<std::string> cleanup_cmd = {"del", key};
	Buffer cleanup_out;
	ok &= do_del(cleanup_cmd, cleanup_out);
	ok &= expect_int("zcount cleanup", cleanup_out, 1);
	return ok;
}

static bool test_zset_invalid_score_and_wrong_type() {
	bool ok = true;
	std::vector<std::string> invalid_cmd = {
		"zadd", "kv_store_test:zadd:invalid", "not-a-number", "alice"};
	Buffer invalid_out;
	printf("  ZADD kv_store_test:zadd:invalid not-a-number alice -> expect invalid-score error\n");
	ok &= do_zadd(invalid_cmd, invalid_out);
	printf("    ");
	print_response(invalid_out);
	ok &= expect_err("zadd invalid score", invalid_out, 4, "invalid score");

	const std::string key = "kv_store_test:zset:wrong_type";
	std::vector<std::string> set_cmd = {"set", key, "value"};
	Buffer set_out;
	ok &= do_set(set_cmd, set_out);
	ok &= expect_nil("zset wrong type setup", set_out);

	std::vector<std::string> add_cmd = {"zadd", key, "1", "alice"};
	Buffer add_out;
	printf("  ZADD %s 1 alice -> expect wrong-type error\n", key.c_str());
	ok &= do_zadd(add_cmd, add_out);
	printf("    ");
	print_response(add_out);
	ok &= expect_err("zadd wrong type", add_out, 3, "not a zset value");

	std::vector<std::string> score_cmd = {"zscore", key, "alice"};
	Buffer score_out;
	printf("  ZSCORE %s alice -> expect wrong-type error\n", key.c_str());
	ok &= do_zscore(score_cmd, score_out);
	printf("    ");
	print_response(score_out);
	ok &= expect_err("zscore wrong type", score_out, 3, "not a zset value");

	std::vector<std::string> rem_cmd = {"zrem", key, "alice"};
	Buffer rem_out;
	printf("  ZREM %s alice -> expect wrong-type error\n", key.c_str());
	ok &= do_zrem(rem_cmd, rem_out);
	printf("    ");
	print_response(rem_out);
	ok &= expect_err("zrem wrong type", rem_out, 3, "not a zset value");

	std::vector<std::string> cleanup_cmd = {"del", key};
	Buffer cleanup_out;
	ok &= do_del(cleanup_cmd, cleanup_out);
	ok &= expect_int("zset wrong type cleanup", cleanup_out, 1);
	return ok;
}

static bool test_do_zquery() {
	const std::string key = "kv_store_test:zquery";
	const ZQueryItem entries[] = {
		{"delta", 3.0}, {"bravo", 1.0}, {"foxtrot", 4.0},
		{"alpha", 2.0}, {"golf", 5.0},  {"echo", 2.0},
		{"charlie", 2.0},
	};
	bool ok = true;

	for (const ZQueryItem &entry : entries) {
		std::vector<std::string> add_cmd = {
			"zadd", key, std::to_string(entry.score), entry.name};
		Buffer add_out;
		ok &= do_zadd(add_cmd, add_out);
		ok &= expect_int("zquery setup", add_out, 1);
	}

	std::vector<std::string> start_cmd = {"zquery", key, "2", "alpha", "0", "4"};
	Buffer start_out;
	printf("  ZQUERY %s 2 alpha 0 4 -> expect alpha, charlie\n", key.c_str());
	ok &= do_zquery(start_cmd, start_out);
	printf("    ");
	print_zquery_response(start_out);
	ok &= expect_arr_zquery_items("zquery start", start_out,
								{{"alpha", 2.0}, {"charlie", 2.0}});

	std::vector<std::string> negative_offset_cmd = {
		"zquery", key, "2", "charlie", "-1", "6"};
	Buffer negative_offset_out;
	printf("  ZQUERY %s 2 charlie -1 6 -> expect alpha, charlie, echo\n",
			key.c_str());
	ok &= do_zquery(negative_offset_cmd, negative_offset_out);
	printf("    ");
	print_zquery_response(negative_offset_out);
	ok &= expect_arr_zquery_items("zquery negative offset", negative_offset_out,
								{{"alpha", 2.0}, {"charlie", 2.0}, {"echo", 2.0}});

	std::vector<std::string> positive_offset_cmd = {
		"zquery", key, "3", "delta", "1", "4"};
	Buffer positive_offset_out;
	printf("  ZQUERY %s 3 delta 1 4 -> expect foxtrot, golf\n", key.c_str());
	ok &= do_zquery(positive_offset_cmd, positive_offset_out);
	printf("    ");
	print_zquery_response(positive_offset_out);
	ok &= expect_arr_zquery_items("zquery positive offset", positive_offset_out,
								{{"foxtrot", 4.0}, {"golf", 5.0}});

	std::vector<std::string> past_end_cmd = {
		"zquery", key, "5", "golf", "1", "4"};
	Buffer past_end_out;
	printf("  ZQUERY %s 5 golf 1 4 -> expect empty array\n", key.c_str());
	ok &= do_zquery(past_end_cmd, past_end_out);
	printf("    ");
	print_zquery_response(past_end_out);
	ok &= expect_arr_zquery_items("zquery past end", past_end_out, {});

	std::vector<std::string> missing_key_cmd = {
		"zquery", "kv_store_test:zquery:missing", "0", "", "0", "4"};
	Buffer missing_key_out;
	printf("  ZQUERY missing key -> expect empty array\n");
	ok &= do_zquery(missing_key_cmd, missing_key_out);
	printf("    ");
	print_zquery_response(missing_key_out);
	ok &= expect_arr_zquery_items("zquery missing key", missing_key_out, {});

	std::vector<std::string> invalid_score_cmd = {
		"zquery", key, "not-a-number", "alpha", "0", "4"};
	Buffer invalid_score_out;
	ok &= do_zquery(invalid_score_cmd, invalid_score_out);
	ok &= expect_err("zquery invalid score", invalid_score_out, 4, "invalid score");

	std::vector<std::string> invalid_offset_cmd = {
		"zquery", key, "2", "alpha", "not-an-offset", "4"};
	Buffer invalid_offset_out;
	ok &= do_zquery(invalid_offset_cmd, invalid_offset_out);
	ok &= expect_err("zquery invalid offset", invalid_offset_out, 4,
				 "invalid offset or limit");

	std::vector<std::string> invalid_limit_cmd = {
		"zquery", key, "2", "alpha", "0", "1"};
	Buffer invalid_limit_out;
	ok &= do_zquery(invalid_limit_cmd, invalid_limit_out);
	ok &= expect_err("zquery invalid limit", invalid_limit_out, 4,
				 "limit must be greater than 1");

	const std::string wrong_type_key = "kv_store_test:zquery:wrong_type";
	std::vector<std::string> set_cmd = {"set", wrong_type_key, "value"};
	Buffer set_out;
	ok &= do_set(set_cmd, set_out);
	ok &= expect_nil("zquery wrong type setup", set_out);

	std::vector<std::string> wrong_type_cmd = {
		"zquery", wrong_type_key, "0", "", "0", "4"};
	Buffer wrong_type_out;
	printf("  ZQUERY string key -> expect wrong-type error\n");
	ok &= do_zquery(wrong_type_cmd, wrong_type_out);
	printf("    ");
	print_response(wrong_type_out);
	ok &= expect_err("zquery wrong type", wrong_type_out, 3, "not a zset value");

	std::vector<std::string> wrong_type_cleanup_cmd = {"del", wrong_type_key};
	Buffer wrong_type_cleanup_out;
	ok &= do_del(wrong_type_cleanup_cmd, wrong_type_cleanup_out);
	ok &= expect_int("zquery wrong type cleanup", wrong_type_cleanup_out, 1);

	std::vector<std::string> cleanup_cmd = {"del", key};
	Buffer cleanup_out;
	ok &= do_del(cleanup_cmd, cleanup_out);
	ok &= expect_int("zquery cleanup", cleanup_out, 1);
	return ok;
}

static bool test_server_request_zset_dispatch() {
	const std::string key = "kv_store_test:dispatch:zset";
	bool ok = true;

	std::vector<std::string> add_cmd = {"zadd", key, "9.5", "alice"};
	Buffer add_out;
	ok &= do_request(add_cmd, add_out);
	ok &= expect_int("dispatch zadd", add_out, 1);

	std::vector<std::string> score_cmd = {"zscore", key, "alice"};
	Buffer score_out;
	ok &= do_request(score_cmd, score_out);
	ok &= expect_dbl("dispatch zscore", score_out, 9.5);

	std::vector<std::string> rank_cmd = {"zrank", key, "alice"};
	Buffer rank_out;
	ok &= do_request(rank_cmd, rank_out);
	ok &= expect_int("dispatch zrank", rank_out, 0);

	std::vector<std::string> count_cmd = {"zcount", key, "9", "10"};
	Buffer count_out;
	ok &= do_request(count_cmd, count_out);
	ok &= expect_int("dispatch zcount", count_out, 1);

	std::vector<std::string> query_cmd = {
		"zquery", key, "9.5", "alice", "0", "2"};
	Buffer query_out;
	ok &= do_request(query_cmd, query_out);
	ok &= expect_arr_zquery_items("dispatch zquery", query_out,
								{{"alice", 9.5}});

	std::vector<std::string> cleanup_cmd = {"del", key};
	Buffer cleanup_out;
	ok &= do_request(cleanup_cmd, cleanup_out);
	ok &= expect_int("dispatch cleanup", cleanup_out, 1);
	return ok;
}

int main() {
	bool ok = true;
	ok &= test_missing_key();
	ok &= test_set_get_overwrite_delete();
	ok &= test_do_set_insert_and_overwrite();
	ok &= test_do_get_existing_and_missing();
	ok &= test_do_del_existing_and_missing();
	ok &= test_do_keys();
	ok &= test_binary_key_value();
	ok &= test_keys();
	printf("RUN test_do_zadd_and_zscore\n");
	ok &= test_do_zadd_and_zscore();
	printf("RUN test_do_zrem\n");
	ok &= test_do_zrem();
	printf("RUN test_do_zrank\n");
	ok &= test_do_zrank();
	printf("RUN test_do_zcount\n");
	ok &= test_do_zcount();
	printf("RUN test_zset_invalid_score_and_wrong_type\n");
	ok &= test_zset_invalid_score_and_wrong_type();
	printf("RUN test_do_zquery\n");
	ok &= test_do_zquery();
	printf("RUN test_server_request_zset_dispatch\n");
	ok &= test_server_request_zset_dispatch();

	if (ok) {
		printf("PASS kv_store_test\n");
		return 0;
	}

	fprintf(stderr, "kv_store_test failed\n");
	return 1;
}
