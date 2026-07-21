#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "avl.h"
#include "utils.h"
#include "zset.h"

// intrusive data structure
#define container_of(ptr, type, member)                                        \
	((type *)((char *)(ptr)-offsetof(type, member)))

// a helper structure for the hashtable lookup
struct HKey {
	HNode node;
	const char *name = NULL;
	size_t len = 0;
};

static void znode_del(ZNode *node) { free(node); }

static bool hcmp(HNode *node, HNode *key) {
	// 从内部找到外层的name和length，然后比较长度和内容是否相同
	ZNode *znode = container_of(node, ZNode, hmap);
	HKey *hkey = container_of(key, HKey, node);
	if (znode->len != hkey->len) {
		return false;
	}
	return 0 == memcmp(znode->name, hkey->name, znode->len);
}

static ZNode *znode_new(const char *name, size_t len, double score) {
	size_t size = sizeof(ZNode) + len;
	ZNode *node = (ZNode *)malloc(size);
	if (!node)
		return NULL;
	avl_init(&node->tree);
	node->hmap.next = NULL;
	node->hmap.hcode = str_hash((uint8_t *)name, len);
	node->score = score;
	node->len = len;
	memcpy(&node->name[0], name, len);
	return node;
}
static size_t min(size_t lhs, size_t rhs) { return lhs < rhs ? lhs : rhs; }

static bool zless(AVLNode *lhs, double score, const char *name, size_t len) {
	ZNode *zl = container_of(lhs, ZNode, tree);

	if (zl->score != score) {
		return zl->score < score;
	}
	int rv = memcmp(zl->name, name, min(zl->len, len));
	if (rv != 0) {
		return rv < 0;
	}
	return zl->len < len;
}

// (lhs.score, lhs.name) < (rhs.score, rhs.name)
static bool zless(AVLNode *lhs, AVLNode *rhs) {
	ZNode *zr = container_of(rhs, ZNode, tree);
	return zless(lhs, zr->score, zr->name, zr->len);
}

void zset_delete(ZSet *zset, ZNode *node) {
	HKey key;
	key.node.hcode = node->hmap.hcode;
	key.name = node->name;
	key.len = node->len;
	HNode *found = hm_delete(&zset->hmap, &key.node, &hcmp);

	assert(found);

	// remove from the AVL tree
	zset->root = avl_del(&node->tree);
	znode_del(node);
}

ZNode *zset_lookup(ZSet *zset, const char *name, size_t len) {
	/**
	1, build the dummy key for lookup, which is HKey
	2, use the hashtable to find the node
	3, if found, return the ZNode, otherwise return NULL
	 */
	if (!zset->root) {
		return NULL;
	}
	HKey key;
	key.node.hcode = str_hash((const uint8_t *)name, len);
	key.name = name;
	key.len = len;
	HNode *found = hm_lookup(&zset->hmap, &key.node, &hcmp);
	return found ? container_of(found, ZNode, hmap) : NULL;
}

// insert into the AVL tree
static void tree_insert(ZSet *zset, ZNode *node) {
	AVLNode *parent = NULL; // insert under this node
	AVLNode **from =
		&zset->root; // the incoming pointer to the next node。 It can use to
					 // save the address of the left or right child of the
					 // parent node, or the root pointer of the tree.

	while (*from) { // tree search
		parent = *from;
		from = zless(&node->tree, parent) ? &parent->left : &parent->right;
	}
	*from = &node->tree; // attach the new node
	node->tree.parent = parent;
	zset->root = avl_fix(&node->tree);
}

// update the score of an existing node
static void zset_update(ZSet *zset, ZNode *node, double score) {
	if (node->score == score) {
		return; // no change
	}
	// remove from AVL tree
	zset->root = avl_del(&node->tree);
	node->score = score;
	// re-insert into AVL tree
	tree_insert(zset, node);
}

bool zset_insert(ZSet *zset, const char *name, size_t len, double score) {
	/**
	1. First do the lookup to see if the node already exists
	2. if there is score
		a. if score is the same, nothing to do
		b. if score is different, delete the old node and insert the new node
	3. if there is no score, insert the new node
		a. create ZNode
		b. insert into AVL tree
		c. insert into hashtable
		d. return true
	 */
	ZNode *node = zset_lookup(zset, name, len);
	if (node) {
		zset_update(zset, node, score);
		return false;
	} else {
		node = znode_new(name, len, score);
		hm_insert(&zset->hmap, &node->hmap);
		tree_insert(zset, node);
		return true;
	}
}

ZNode *zset_seekge(ZSet *zset, double score, const char *name, size_t len) {
	// seek the first node with (score, name) >= (score, name)
	// left child is less than the parent, right child is greater than the
	// parent
	AVLNode *found = NULL;
	for (AVLNode *node = zset->root; node;) {
		if (zless(node, score, name, len)) {
			node = node->right;
		} else {
			found = node;
			node = node->left;
		}
	}
	return found ? container_of(found, ZNode, tree) : NULL;
}

static AVLNode *tree_seek_score_ge(ZSet *zset, double score) {
	AVLNode *found = NULL;
	for (AVLNode *node = zset->root; node;) {
		ZNode *znode = container_of(node, ZNode, tree);
		if (znode->score < score) {
			node = node->right;
		} else {
			found = node;
			node = node->left;
		}
	}
	return found;
}

static AVLNode *tree_seek_score_gt(ZSet *zset, double score) {
	AVLNode *found = NULL;
	for (AVLNode *node = zset->root; node;) {
		ZNode *znode = container_of(node, ZNode, tree);
		if (znode->score <= score) {
			node = node->right;
		} else {
			found = node;
			node = node->left;
		}
	}
	return found;
}

uint32_t zset_count(ZSet *zset, double min_score, double max_score) {
	if (!zset->root || min_score > max_score) {
		return 0;
	}

	AVLNode *first = tree_seek_score_ge(zset, min_score);
	if (!first) {
		return 0;
	}
	AVLNode *after_last = tree_seek_score_gt(zset, max_score);

	int64_t first_rank = avl_rank(first);
	int64_t after_last_rank =
		after_last ? avl_rank(after_last) : avl_cnt(zset->root);
	assert(first_rank >= 0 && after_last_rank >= first_rank);
	return (uint32_t)(after_last_rank - first_rank);
}

ZNode *znode_offset(ZNode *node, int64_t offset) {
	AVLNode *tnode = node ? avl_offset(&node->tree, offset) : NULL;
	return tnode ? container_of(tnode, ZNode, tree) : NULL;
}

static void tree_dispose(AVLNode *node) {
	if (!node) {
		return;
	}
	tree_dispose(node->left);
	tree_dispose(node->right);
	znode_del(container_of(node, ZNode, tree));
}

void zset_clear(ZSet *zset) {
	hm_clear(&zset->hmap);
	tree_dispose(zset->root);
	zset->root = NULL;
}
