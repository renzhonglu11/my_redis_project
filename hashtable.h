#pragma once

#include <stddef.h>
#include <stdint.h>

struct HNode {
	HNode *next = nullptr;
	uint64_t hcode = 0; // hash code of the key
};

// a simple fixed-sized hashtable
struct HTab {
	HNode **tab = NULL; // a pointer to an array of slots(HNode pointers)
	size_t mask = 0;	// power of 2 array size, 2^n - 1
	size_t size = 0;	// number of keys
};

// the real hashtable interface.
// it uses 2 hashtables for progressive rehashing.
struct HMap {
	HTab newer;
	HTab older;
	size_t migrate_pos = 0;
};

HNode *hm_lookup(HMap *hmap, HNode *key, bool (*eq)(HNode *, HNode *));
void hm_insert(HMap *hmap, HNode *node);
HNode *hm_delete(HMap *hmap, HNode *key, bool (*eq)(HNode *, HNode *));
bool hm_foreach(HMap *hmap, bool (*cb)(HNode *, void *), void *arg);
void hm_clear(HMap *hmap);
size_t hm_size(HMap *hmap);
