// Tests for the zset module.
//
// znode_new is a static (file-private) helper, so this translation unit
// #include's zset.cpp directly to reach it, rather than linking zset.cpp as a
// library object. zset.cpp is not (yet) part of the redis_common library, so
// this causes no duplicate symbols.
#include "zset.cpp"

#include <cstdio>
#include <cstring>

// ── helpers ───────────────────────────────────────────────────────────────

// Look up a name in the zset's hashtable side; returns the ZNode or NULL.
static ZNode *zset_find(ZSet *zset, const char *name, size_t len) {
	HKey key;
	key.node.hcode = str_hash((const uint8_t *)name, len);
	key.name = name;
	key.len = len;
	HNode *found = hm_lookup(&zset->hmap, &key.node, &hcmp);
	return found ? container_of(found, ZNode, hmap) : NULL;
}

// Minimal AVL invariant check on a tree of ZNode::tree nodes.
static bool tree_verify(AVLNode *node) {
	if (!node) return true;
	if (node->left && node->left->parent != node) return false;
	if (node->right && node->right->parent != node) return false;
	uint32_t lh = avl_height(node->left);
	uint32_t rh = avl_height(node->right);
	if (node->height != 1 + (lh > rh ? lh : rh)) return false;
	if (node->cnt != 1 + avl_cnt(node->left) + avl_cnt(node->right)) return false;
	if (lh > rh + 1 || rh > lh + 1) return false;
	return tree_verify(node->left) && tree_verify(node->right);
}

static void zset_destroy(ZSet *zset) {
	while (zset->root) {
		ZNode *node = container_of(zset->root, ZNode, tree);
		zset_delete(zset, node);
	}
	hm_clear(&zset->hmap);
}

// ── znode_new ─────────────────────────────────────────────────────────────

static bool test_znode_new_fields() {
	const char *name = "alice";
	ZNode *node = znode_new(name, 5, 3.5);
	if (!node) {
		fprintf(stderr, "FAIL znode_new fields: returned NULL\n");
		return false;
	}
	bool ok = true;
	if (node->score != 3.5) {
		fprintf(stderr, "FAIL znode_new fields: score=%g\n", node->score);
		ok = false;
	}
	if (node->len != 5) {
		fprintf(stderr, "FAIL znode_new fields: len=%zu\n", node->len);
		ok = false;
	}
	if (memcmp(node->name, name, 5) != 0) {
		fprintf(stderr, "FAIL znode_new fields: name bytes mismatch\n");
		ok = false;
	}
	if (node->hmap.next != NULL) {
		fprintf(stderr, "FAIL znode_new fields: hmap.next not NULL\n");
		ok = false;
	}
	uint64_t expect_h = str_hash((const uint8_t *)name, 5);
	if (node->hmap.hcode != expect_h) {
		fprintf(stderr, "FAIL znode_new fields: hcode=%llu expected=%llu\n",
				(unsigned long long)node->hmap.hcode,
				(unsigned long long)expect_h);
		ok = false;
	}
	// tree initialized as a singleton: no links, height=cnt=1
	if (node->tree.parent || node->tree.left || node->tree.right) {
		fprintf(stderr, "FAIL znode_new fields: tree pointers not NULL\n");
		ok = false;
	}
	if (node->tree.height != 1 || node->tree.cnt != 1) {
		fprintf(stderr, "FAIL znode_new fields: height=%u cnt=%u\n",
				node->tree.height, node->tree.cnt);
		ok = false;
	}
	free(node);
	return ok;
}

static bool test_znode_new_empty_name() {
	ZNode *node = znode_new("", 0, 0.0);
	if (!node) {
		fprintf(stderr, "FAIL empty name: returned NULL\n");
		return false;
	}
	bool ok = true;
	if (node->len != 0) {
		fprintf(stderr, "FAIL empty name: len=%zu\n", node->len);
		ok = false;
	}
	uint64_t expect_h = str_hash((const uint8_t *)"", 0);
	if (node->hmap.hcode != expect_h) {
		fprintf(stderr, "FAIL empty name: hcode mismatch\n");
		ok = false;
	}
	free(node);
	return ok;
}

static bool test_znode_new_binary_name() {
	// A name with an embedded NUL: lookup is length-based, not null-terminated.
	const char name[] = {'a', '\0', 'b', 'c'};
	ZNode *node = znode_new(name, 4, 1.25);
	if (!node) {
		fprintf(stderr, "FAIL binary name: returned NULL\n");
		return false;
	}
	bool ok = true;
	if (node->len != 4) {
		fprintf(stderr, "FAIL binary name: len=%zu\n", node->len);
		ok = false;
	}
	if (memcmp(node->name, name, 4) != 0) {
		fprintf(stderr, "FAIL binary name: bytes mismatch\n");
		ok = false;
	}
	free(node);
	return ok;
}

// znode_new must set hcode + name so the node plugs into the hashtable and is
// findable through hcmp (which container_of's back to the ZNode).
static bool test_znode_new_hmap_roundtrip() {
	HMap hmap = {};
	ZNode *node = znode_new("data", 4, 9.0);
	if (!node) return false;
	hm_insert(&hmap, &node->hmap);

	HKey key;
	key.node.hcode = str_hash((const uint8_t *)"data", 4);
	key.name = "data";
	key.len = 4;

	HNode *found = hm_lookup(&hmap, &key.node, &hcmp);
	if (found != &node->hmap) {
		fprintf(stderr, "FAIL hmap roundtrip: lookup missed the node\n");
		free(node);
		hm_clear(&hmap);
		return false;
	}
	ZNode *zn = container_of(found, ZNode, hmap);
	if (zn != node || zn->score != 9.0) {
		fprintf(stderr, "FAIL hmap roundtrip: wrong node/score via container_of\n");
		free(node);
		hm_clear(&hmap);
		return false;
	}
	hm_delete(&hmap, &key.node, &hcmp);
	free(node);
	hm_clear(&hmap);
	return true;
}

// ── zset_delete ───────────────────────────────────────────────────────────

// Delete the only node: must clear both the AVL root and the hashtable and
// free the ZNode.
static bool test_zset_delete_single() {
	ZSet zset = {};
	ZNode *node = znode_new("solo", 4, 1.0);
	if (!node) return false;
	hm_insert(&zset.hmap, &node->hmap);
	zset.root = &node->tree;

	zset_delete(&zset, node);

	bool ok = true;
	if (zset.root != NULL) {
		fprintf(stderr, "FAIL delete single: root not cleared\n");
		ok = false;
	}
	if (zset_find(&zset, "solo", 4) != NULL) {
		fprintf(stderr, "FAIL delete single: node still in hmap\n");
		ok = false;
	}
	if (hm_size(&zset.hmap) != 0) {
		fprintf(stderr, "FAIL delete single: hmap size=%zu\n", hm_size(&zset.hmap));
		ok = false;
	}
	hm_clear(&zset.hmap);
	return ok;
}

// Delete a leaf from a 3-node tree: AVL root stays, the leaf is detached, the
// other two nodes remain in both structures.
static bool test_zset_delete_leaf_from_tree() {
	ZSet zset = {};
	ZNode *A = znode_new("a", 1, 1.0);
	ZNode *B = znode_new("b", 1, 2.0);
	ZNode *C = znode_new("c", 1, 3.0);
	if (!A || !B || !C) {
		free(A); free(B); free(C);
		return false;
	}
	// balanced tree: B root, A left, C right
	B->tree.left = &A->tree;  A->tree.parent = &B->tree;
	B->tree.right = &C->tree; C->tree.parent = &B->tree;
	zset.root = avl_fix(&A->tree); // walk up, fix heights/cnt; returns B
	if (zset.root != &B->tree) {
		fprintf(stderr, "FAIL setup: avl_fix did not return B as root\n");
		zset_delete(&zset, A); zset_delete(&zset, B); zset_delete(&zset, C);
		hm_clear(&zset.hmap);
		return false;
	}
	hm_insert(&zset.hmap, &A->hmap);
	hm_insert(&zset.hmap, &B->hmap);
	hm_insert(&zset.hmap, &C->hmap);

	zset_delete(&zset, A); // delete the left leaf

	bool ok = true;
	if (zset.root != &B->tree) {
		fprintf(stderr, "FAIL delete leaf: root changed to %p\n", (void *)zset.root);
		ok = false;
	}
	if (B->tree.left != NULL) {
		fprintf(stderr, "FAIL delete leaf: A not detached from B->left\n");
		ok = false;
	}
	if (B->tree.right != &C->tree) {
		fprintf(stderr, "FAIL delete leaf: C lost from B->right\n");
		ok = false;
	}
	if (!tree_verify(zset.root)) {
		fprintf(stderr, "FAIL delete leaf: AVL invariants broken\n");
		ok = false;
	}
	if (zset_find(&zset, "a", 1) != NULL) {
		fprintf(stderr, "FAIL delete leaf: A still in hmap\n");
		ok = false;
	}
	if (zset_find(&zset, "b", 1) != B || zset_find(&zset, "c", 1) != C) {
		fprintf(stderr, "FAIL delete leaf: B or C lost from hmap\n");
		ok = false;
	}
	if (hm_size(&zset.hmap) != 2) {
		fprintf(stderr, "FAIL delete leaf: hmap size=%zu\n", hm_size(&zset.hmap));
		ok = false;
	}

	// cleanup the rest
	zset_delete(&zset, C);
	zset_delete(&zset, B);
	hm_clear(&zset.hmap);
	return ok;
}

// ── znode_offset ──────────────────────────────────────────────────────────

static bool test_znode_offset() {
	ZSet zset = {};
	struct Entry {
		const char *name;
		double score;
	};
	// Deliberately insert in an order different from the sorted order.  The
	// equal-score entries also verify that offsets follow the name tie-breaker.
	const Entry entries[] = {
		{"delta", 3.0}, {"bravo", 1.0}, {"foxtrot", 4.0},
		{"alpha", 2.0}, {"golf", 5.0}, {"echo", 2.0},
		{"charlie", 2.0},
	};
	for (const Entry &entry : entries) {
		if (!zset_insert(&zset, entry.name, strlen(entry.name), entry.score)) {
			fprintf(stderr, "FAIL znode_offset setup: insert %s failed\n", entry.name);
			zset_destroy(&zset);
			return false;
		}
	}

	ZNode *start = zset_lookup(&zset, "charlie", 7);
	if (!start || !tree_verify(zset.root)) {
		fprintf(stderr, "FAIL znode_offset setup: missing start node or invalid tree\n");
		zset_destroy(&zset);
		return false;
	}

	struct Expectation {
		int64_t offset;
		const char *name;
	};
	const Expectation expectations[] = {
		{-2, "bravo"}, {-1, "alpha"}, {0, "charlie"}, {1, "echo"},
		{2, "delta"},  {3, "foxtrot"}, {4, "golf"},
	};

	bool ok = true;
	for (const Expectation &expectation : expectations) {
		ZNode *node = znode_offset(start, expectation.offset);
		if (!node || node->len != strlen(expectation.name) ||
			memcmp(node->name, expectation.name, node->len) != 0) {
			fprintf(stderr, "FAIL znode_offset: offset %lld did not return %s\n",
					(long long)expectation.offset, expectation.name);
			ok = false;
		}
	}
	if (znode_offset(start, -3) != NULL || znode_offset(start, 5) != NULL) {
		fprintf(stderr, "FAIL znode_offset: out-of-range offset returned a node\n");
		ok = false;
	}
	if (znode_offset(NULL, 0) != NULL || znode_offset(NULL, 1) != NULL) {
		fprintf(stderr, "FAIL znode_offset: NULL input did not return NULL\n");
		ok = false;
	}

	zset_destroy(&zset);
	return ok;
}

// ── main ──────────────────────────────────────────────────────────────────

int main() {
	bool ok = true;
	ok &= test_znode_new_fields();
	ok &= test_znode_new_empty_name();
	ok &= test_znode_new_binary_name();
	ok &= test_znode_new_hmap_roundtrip();
	ok &= test_zset_delete_single();
	ok &= test_zset_delete_leaf_from_tree();
	ok &= test_znode_offset();

	if (ok) {
		printf("PASS zset_test\n");
		return 0;
	}
	fprintf(stderr, "zset_test failed\n");
	return 1;
}
