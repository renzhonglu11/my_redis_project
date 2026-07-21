#include "kv_store.h"

#include "hashtable.h"
#include "logger.h"
#include "protocol.h"
#include "utils.h"
#include "zset.h"

#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <stdint.h>
#include <string>
#include <string_view>

namespace {

enum ErrorCode : uint32_t {
	ERR_UNKNOWN = 1,
	ERR_BAD_TYPE = 3,
	ERR_BAD_ARGUMENT = 4,
};

enum class ValueType : uint32_t {
	String = 1,
	SortedSet = 2,
};

struct Entry {
	HNode node;
	std::string key;
	ValueType type = ValueType::String;
	std::string string_value;
	ZSet zset;
};

struct LookupKey {
	HNode node;
	std::string_view key;
};

struct Database {
	HMap entries;
};

Database g_database;
ZSet g_empty_zset;

Entry *entry_from_node(HNode *node) {
	return reinterpret_cast<Entry *>(reinterpret_cast<char *>(node) -
									 offsetof(Entry, node));
}

LookupKey make_lookup_key(std::string_view key) {
	LookupKey lookup;
	lookup.key = key;
	lookup.node.hcode =
		str_hash(reinterpret_cast<const uint8_t *>(key.data()), key.size());
	return lookup;
}

bool entry_equals(HNode *node, HNode *key) {
	const Entry *entry = entry_from_node(node);
	const LookupKey *lookup = reinterpret_cast<const LookupKey *>(
		reinterpret_cast<const char *>(key) - offsetof(LookupKey, node));
	return entry->key == lookup->key;
}

Entry *find_entry(std::string_view key) {
	LookupKey lookup = make_lookup_key(key);
	HNode *node = hm_lookup(&g_database.entries, &lookup.node, &entry_equals);
	return node ? entry_from_node(node) : nullptr;
}

Entry *insert_entry(std::string_view key, ValueType type) {
	Entry *entry = new Entry();
	entry->key.assign(key.data(), key.size());
	entry->type = type;
	entry->node.hcode =
		str_hash(reinterpret_cast<const uint8_t *>(entry->key.data()),
				 entry->key.size());
	hm_insert(&g_database.entries, &entry->node);
	return entry;
}

Entry *detach_entry(std::string_view key) {
	LookupKey lookup = make_lookup_key(key);
	HNode *node = hm_delete(&g_database.entries, &lookup.node, &entry_equals);
	return node ? entry_from_node(node) : nullptr;
}

void destroy_entry(Entry *entry) {
	if (entry->type == ValueType::SortedSet) {
		zset_clear(&entry->zset);
	}
	delete entry;
}

ZSet *find_zset(std::string_view key) {
	Entry *entry = find_entry(key);
	if (!entry) {
		return &g_empty_zset;
	}
	return entry->type == ValueType::SortedSet ? &entry->zset : nullptr;
}

bool parse_double(const std::string &text, double &out) {
	char *end = nullptr;
	out = std::strtod(text.c_str(), &end);
	return end == text.c_str() + text.size() && !std::isnan(out);
}

bool parse_int64(const std::string &text, int64_t &out) {
	char *end = nullptr;
	out = std::strtoll(text.c_str(), &end, 10);
	return end == text.c_str() + text.size();
}

bool out_nil(Buffer &out) { return buf_append_u8(out, TAG_NIL); }

bool out_string(Buffer &out, std::string_view value) {
	return value.size() <= UINT32_MAX && buf_append_u8(out, TAG_STR) &&
		   buf_append_u32(out, static_cast<uint32_t>(value.size())) &&
		   buffer_append(&out, reinterpret_cast<const uint8_t *>(value.data()),
						 value.size());
}

bool out_int(Buffer &out, int64_t value) {
	return buf_append_u8(out, TAG_INT) && buf_append_i64(out, value);
}

bool out_double(Buffer &out, double value) {
	return buf_append_u8(out, TAG_DBL) && buf_append_dbl(out, value);
}

bool out_array(Buffer &out, uint32_t size) {
	return buf_append_u8(out, TAG_ARR) && buf_append_u32(out, size);
}

bool begin_array(Buffer &out, size_t &count_offset) {
	if (!out_array(out, 0)) {
		return false;
	}
	count_offset = out.size() - sizeof(uint32_t);
	return true;
}

void end_array(Buffer &out, size_t count_offset, uint32_t size) {
	assert(count_offset >= 1);
	assert(count_offset + sizeof(size) <= out.size());
	assert(out[count_offset - 1] == TAG_ARR);
	std::memcpy(&out[count_offset], &size, sizeof(size));
}

bool append_key(HNode *node, void *arg) {
	Buffer &out = *static_cast<Buffer *>(arg);
	return out_string(out, entry_from_node(node)->key);
}

} // namespace

bool out_err(Buffer &out, uint32_t code, const std::string &message) {
	return message.size() <= UINT32_MAX && buf_append_u8(out, TAG_ERR) &&
		   buf_append_u32(out, code) &&
		   buf_append_u32(out, static_cast<uint32_t>(message.size())) &&
		   buffer_append(&out,
						 reinterpret_cast<const uint8_t *>(message.data()),
						 message.size());
}

bool do_get(const std::vector<std::string> &cmd, Buffer &out) {
	Entry *entry = find_entry(cmd[1]);
	if (!entry) {
		return out_nil(out);
	}
	if (entry->type != ValueType::String) {
		return out_err(out, ERR_BAD_TYPE, "not a string value");
	}

	assert(entry->string_value.size() <= MAX_MSG_SIZE);
	log_message(LogLevel::Info, "GET \"%s\" -> \"%s\"",
				log_preview_bytes(cmd[1]).c_str(),
				log_preview_bytes(entry->string_value).c_str());
	return out_string(out, entry->string_value);
}

bool do_set(const std::vector<std::string> &cmd, Buffer &out) {
	Entry *entry = find_entry(cmd[1]);
	if (entry && entry->type != ValueType::String) {
		return out_err(out, ERR_BAD_TYPE, "a non-string value exists");
	}
	if (!entry) {
		entry = insert_entry(cmd[1], ValueType::String);
	}

	entry->string_value = cmd[2];
	log_message(LogLevel::Info, "SET \"%s\" -> \"%s\"",
				log_preview_bytes(cmd[1]).c_str(),
				log_preview_bytes(entry->string_value).c_str());
	return out_nil(out);
}

bool do_del(const std::vector<std::string> &cmd, Buffer &out) {
	Entry *entry = detach_entry(cmd[1]);
	const bool was_deleted = entry != nullptr;
	if (entry) {
		destroy_entry(entry);
	}

	const int64_t deleted = was_deleted ? 1 : 0;
	log_message(LogLevel::Info, "DEL \"%s\" -> %ld",
				log_preview_bytes(cmd[1]).c_str(), deleted);
	return out_int(out, deleted);
}

bool do_keys(const std::vector<std::string> &, Buffer &out) {
	const size_t key_count = hm_size(&g_database.entries);
	if (key_count > UINT32_MAX) {
		return false;
	}

	log_message(LogLevel::Info, "KEYS -> %zu", key_count);
	return out_array(out, static_cast<uint32_t>(key_count)) &&
		   hm_foreach(&g_database.entries, &append_key, &out);
}

bool do_zadd(const std::vector<std::string> &cmd, Buffer &out) {
	double score = 0;
	if (!parse_double(cmd[2], score)) {
		return out_err(out, ERR_BAD_ARGUMENT, "invalid score");
	}

	Entry *entry = find_entry(cmd[1]);
	if (entry && entry->type != ValueType::SortedSet) {
		return out_err(out, ERR_BAD_TYPE, "not a zset value");
	}
	if (!entry) {
		entry = insert_entry(cmd[1], ValueType::SortedSet);
	}

	const std::string &member = cmd[3];
	const bool added =
		zset_insert(&entry->zset, member.data(), member.size(), score);
	return out_int(out, added ? 1 : 0);
}

bool do_zscore(const std::vector<std::string> &cmd, Buffer &out) {
	ZSet *zset = find_zset(cmd[1]);
	if (!zset) {
		return out_err(out, ERR_BAD_TYPE, "not a zset value");
	}

	const std::string &member = cmd[2];
	ZNode *node = zset_lookup(zset, member.data(), member.size());
	return node ? out_double(out, node->score) : out_nil(out);
}

bool do_zrem(const std::vector<std::string> &cmd, Buffer &out) {
	ZSet *zset = find_zset(cmd[1]);
	if (!zset) {
		return out_err(out, ERR_BAD_TYPE, "not a zset value");
	}

	const std::string &member = cmd[2];
	ZNode *node = zset_lookup(zset, member.data(), member.size());
	if (node) {
		zset_delete(zset, node);
	}
	return out_int(out, node ? 1 : 0);
}

// zrank players bob
bool do_zrank(const std::vector<std::string> &cmd, Buffer &out) {
	ZSet *zset = find_zset(cmd[1]);
	if (!zset) {
		return out_err(out, ERR_BAD_TYPE, "not a zset value");
	}

	const std::string &member = cmd[2];
	ZNode *node = zset_lookup(zset, member.data(), member.size());
	return node ? out_int(out, avl_rank(&node->tree)) : out_nil(out);
}

bool do_zcount(const std::vector<std::string> &cmd, Buffer &out) {
	double min_score = 0;
	double max_score = 0;
	if (!parse_double(cmd[2], min_score) ||
		!parse_double(cmd[3], max_score)) {
		return out_err(out, ERR_BAD_ARGUMENT, "invalid min or max");
	}

	ZSet *zset = find_zset(cmd[1]);
	if (!zset) {
		return out_err(out, ERR_BAD_TYPE, "not a zset value");
	}
	return out_int(out, zset_count(zset, min_score, max_score));
}

bool do_zquery(const std::vector<std::string> &cmd, Buffer &out) {
	double score = 0;
	int64_t offset = 0;
	int64_t limit = 0;
	if (!parse_double(cmd[2], score)) {
		return out_err(out, ERR_BAD_ARGUMENT, "invalid score");
	}
	if (!parse_int64(cmd[4], offset) || !parse_int64(cmd[5], limit)) {
		return out_err(out, ERR_BAD_ARGUMENT, "invalid offset or limit");
	}

	ZSet *zset = find_zset(cmd[1]);
	if (!zset) {
		return out_err(out, ERR_BAD_TYPE, "not a zset value");
	}
	if (limit <= 1) {
		return out_err(out, ERR_BAD_ARGUMENT, "limit must be greater than 1");
	}

	const std::string &member = cmd[3];
	ZNode *node = zset_seekge(zset, score, member.data(), member.size());
	node = znode_offset(node, offset);

	size_t count_offset = 0;
	if (!begin_array(out, count_offset)) {
		return false;
	}

	int64_t element_count = 0;
	while (node && element_count < limit) {
		if (!out_string(out, std::string_view(node->name, node->len)) ||
			!out_double(out, node->score)) {
			return false;
		}
		node = znode_offset(node, 1);
		element_count += 2;
	}

	assert(element_count >= 0 &&
		   static_cast<uint64_t>(element_count) <= UINT32_MAX);
	end_array(out, count_offset, static_cast<uint32_t>(element_count));
	return true;
}

bool kv_get(const std::vector<std::string> &cmd, Buffer &out) {
	return do_get(cmd, out);
}

bool kv_set(const std::vector<std::string> &cmd, Buffer &out) {
	return do_set(cmd, out);
}

bool kv_del(const std::vector<std::string> &cmd, Buffer &out) {
	return do_del(cmd, out);
}

bool kv_keys(const std::vector<std::string> &cmd, Buffer &out) {
	return do_keys(cmd, out);
}

bool kv_dispatch(const std::vector<std::string> &cmd, Buffer &out) {
	using CommandHandler = bool (*)(const std::vector<std::string> &, Buffer &);
	struct CommandSpec {
		std::string_view name;
		size_t argument_count;
		CommandHandler handler;
	};
	static const CommandSpec commands[] = {
		{"get", 2, &do_get},	   {"set", 3, &do_set},
		{"del", 2, &do_del},	   {"keys", 1, &do_keys},
		{"zadd", 4, &do_zadd},	   {"zrem", 3, &do_zrem},
		{"zscore", 3, &do_zscore}, {"zrank", 3, &do_zrank},
		{"zcount", 4, &do_zcount}, {"zquery", 6, &do_zquery},
	};

	for (const CommandSpec &command : commands) {
		if (cmd.size() == command.argument_count && cmd[0] == command.name) {
			return command.handler(cmd, out);
		}
	}

	log_message(LogLevel::Info, "unrecognized command: argc=%zu", cmd.size());
	return out_err(out, ERR_UNKNOWN, "ERR unrecognized command");
}
