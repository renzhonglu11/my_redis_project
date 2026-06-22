#include "kv_store.h"

#include "hashtable.h"
#include "logger.h"
#include "protocol.h"

#include <cassert>
#include <cstddef>
#include <stdint.h>
#include <string>

#define container_of(ptr, T, member) ((T *)((char *)ptr - offsetof(T, member)))

// append serialized data types to the back
static bool out_nil(Buffer &out) { return buf_append_u8(out, TAG_NIL); }
static bool out_str(Buffer &out, const char *s, size_t size) {
	return buf_append_u8(out, TAG_STR) && buf_append_u32(out, (uint32_t)size) &&
		   buffer_append(&out, (const uint8_t *)s, size);
}
static bool out_int(Buffer &out, int64_t val) {
	return buf_append_u8(out, TAG_INT) && buf_append_i64(out, val);
}
[[maybe_unused]] static bool out_dbl(Buffer &out, double val) {
	return buf_append_u8(out, TAG_DBL) && buf_append_dbl(out, val);
}
bool out_err(Buffer &out, uint32_t code, const std::string &msg) {
	return buf_append_u8(out, TAG_ERR) && buf_append_u32(out, code) &&
		   buf_append_u32(out, (uint32_t)msg.size()) &&
		   buffer_append(&out, (const uint8_t *)msg.data(), msg.size());
}
static bool out_arr(Buffer &out, uint32_t n) {
	return buf_append_u8(out, TAG_ARR) && buf_append_u32(out, n);
}

static struct {
	HMap db;
} g_data;

struct Entry {
	HNode node;
	std::string key;
	std::string val;
};

static bool entry_equals(HNode *a, HNode *b) {
	Entry *ea = container_of(a, Entry, node);
	Entry *eb = container_of(b, Entry, node);
	return ea->key == eb->key;
}

// FNV hash
static uint64_t str_hash(const uint8_t *data, size_t len) {
	uint32_t h = 0x811C9DC5;
	for (size_t i = 0; i < len; i++) {
		h = (h + data[i]) * 0x01000193;
	}
	return h;
}

static void entry_set_hash(Entry *entry) {
	entry->node.hcode =
		str_hash((const uint8_t *)entry->key.data(), entry->key.size());
}

static HNode *lookup_entry(std::vector<std::string> &cmd, Entry *key_entry) {
	key_entry->key = cmd[1];
	entry_set_hash(key_entry);
	return hm_lookup(&g_data.db, &key_entry->node, &entry_equals);
}

bool kv_get(std::vector<std::string> &cmd, Buffer &out) {
	Entry key_entry;
	HNode *result_node = lookup_entry(cmd, &key_entry);
	if (!result_node) {
		return out_nil(out);
	}

	const std::string &val = container_of(result_node, Entry, node)->val;
	assert(val.size() <= MAX_MSG_SIZE);

	log_message(LogLevel::Info, "GET \"%s\" -> \"%s\"",
				log_preview_bytes(cmd[1]).c_str(),
				log_preview_bytes(val).c_str());
	return out_str(out, val.data(), val.size());
}

bool kv_set(std::vector<std::string> &cmd, Buffer &out) {
	Entry key_entry;
	HNode *result_node = lookup_entry(cmd, &key_entry);
	if (result_node) {
		Entry *entry = container_of(result_node, Entry, node);
		entry->val.swap(cmd[2]);
		log_message(LogLevel::Info, "SET \"%s\" -> \"%s\"",
					log_preview_bytes(cmd[1]).c_str(),
					log_preview_bytes(entry->val).c_str());
		return out_nil(out);
	}

	// not found, insert a new entry
	Entry *entry = new Entry();
	entry->key = cmd[1];
	entry->val.swap(cmd[2]);
	entry_set_hash(entry);
	hm_insert(&g_data.db, &entry->node);

	log_message(LogLevel::Info, "SET \"%s\" -> \"%s\"",
				log_preview_bytes(cmd[1]).c_str(),
				log_preview_bytes(entry->val).c_str());
	return out_nil(out);
}

bool kv_del(std::vector<std::string> &cmd, Buffer &out) {
	Entry key_entry;
	lookup_entry(cmd, &key_entry);
	HNode *node = hm_delete(&g_data.db, &key_entry.node, &entry_equals);
	int64_t deleted = node ? 1 : 0;
	if (node) {
		delete container_of(node, Entry, node);
	}

	log_message(LogLevel::Info, "DEL \"%s\" -> %ld",
				log_preview_bytes(cmd[1]).c_str(), deleted);
	return out_int(out, deleted);
}

static bool cb_keys(HNode *node, void *arg) {
	Buffer &out = *(Buffer *)arg;
	const std::string &key = container_of(node, Entry, node)->key;
	return out_str(out, key.data(), key.size());
}

bool kv_keys(std::vector<std::string> &, Buffer &out) {
	size_t nkeys = hm_size(&g_data.db);
	assert(nkeys <= UINT32_MAX);
	log_message(LogLevel::Info, "KEYS -> %zu", nkeys);
	return out_arr(out, (uint32_t)nkeys) &&
		   hm_foreach(&g_data.db, &cb_keys, (void *)&out);
}
