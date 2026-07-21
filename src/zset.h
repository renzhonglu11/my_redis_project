#pragma once

#include "avl.h"
#include "hashtable.h"

struct ZSet {
	AVLNode *root = NULL;
	HMap hmap;
};

struct ZNode {
	AVLNode tree;
	HNode hmap;
	double score = 0.0;
	size_t len = 0;
	char name[0]; // flexible array. The start of the array, but you need malloc
				  // to allocate space for it.
};

bool zset_insert(ZSet *zset, const char *name, size_t len, double score);
ZNode *zset_lookup(ZSet *zset, const char *name, size_t len);
void zset_delete(ZSet *zset, ZNode *node);
ZNode *zset_seekge(ZSet *zset, double score, const char *name, size_t len);
uint32_t zset_count(ZSet *zset, double min_score, double max_score);
void zset_clear(ZSet *zset);
ZNode *znode_offset(ZNode *node, int64_t offset);
