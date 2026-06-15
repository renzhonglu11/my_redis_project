#include "hashtable.h"

#include <cstdlib>
#include <cstdio>

static bool eq_by_hcode(HNode *a, HNode *b) { return a->hcode == b->hcode; }

static HNode *alloc_node(uint64_t hcode) {
    HNode *n = (HNode *)malloc(sizeof(HNode));
    n->next = NULL;
    n->hcode = hcode;
    return n;
}

static void free_node_chain(HNode *n) {
    while (n) {
        HNode *next = n->next;
        free(n);
        n = next;
    }
}

static bool test_basic_lookup_size_clear() {
    HMap hmap = {};

    const size_t tab_size = 8;
    hmap.newer.tab = (HNode **)calloc(tab_size, sizeof(HNode *));
    hmap.newer.mask = tab_size - 1;
    hmap.newer.size = 0;

    HNode *n = alloc_node(5);
    size_t idx = n->hcode & hmap.newer.mask;
    hmap.newer.tab[idx] = n;
    hmap.newer.size = 1;

    HNode key = {};
    key.hcode = 5;

    HNode *found = hm_lookup(&hmap, &key, eq_by_hcode);
    if (found != n) {
        fprintf(stderr, "FAIL basic lookup: expected %p got %p\n", (void *)n,
                (void *)found);
        hm_clear(&hmap);
        return false;
    }

    if (hm_size(&hmap) != 1) {
        fprintf(stderr, "FAIL size: expected 1 got %zu\n", hm_size(&hmap));
        hm_clear(&hmap);
        return false;
    }

    HNode key2 = {};
    key2.hcode = 7;
    if (hm_lookup(&hmap, &key2, eq_by_hcode) != NULL) {
        fprintf(stderr, "FAIL lookup missing: expected NULL\n");
        hm_clear(&hmap);
        return false;
    }

    hm_clear(&hmap);
    if (hm_size(&hmap) != 0 || hmap.newer.tab != NULL) {
        fprintf(stderr, "FAIL clear: expected empty map\n");
        return false;
    }

    // free node since hm_clear freed the table but not the nodes we allocated
    free(n);
    return true;
}

static bool test_rehashing_movement() {
    HMap hmap = {};

    // older has small table
    const size_t older_size = 4;
    hmap.older.tab = (HNode **)calloc(older_size, sizeof(HNode *));
    hmap.older.mask = older_size - 1;

    // newer has larger table
    const size_t newer_size = 8;
    hmap.newer.tab = (HNode **)calloc(newer_size, sizeof(HNode *));
    hmap.newer.mask = newer_size - 1;

    // place a node in older at migrate_pos 0
    HNode *n = alloc_node(2);
    hmap.older.tab[0] = n;
    hmap.older.size = 1;

    // ensure migrate_pos starts at 0
    hmap.migrate_pos = 0;

    HNode key = {};
    key.hcode = 2;

    // lookup should trigger rehashing which moves the node to newer
    HNode *found = hm_lookup(&hmap, &key, eq_by_hcode);
    if (found == NULL) {
        fprintf(stderr, "FAIL rehash lookup: expected node to be found\n");
        hm_clear(&hmap);
        return false;
    }

    // after rehashing, older should be freed
    if (hmap.older.tab != NULL || hmap.older.size != 0) {
        fprintf(stderr, "FAIL rehash: expected older cleared\n");
        hm_clear(&hmap);
        return false;
    }

    // cleanup: hm_clear will free newer.tab; but we must free the node
    free(found);
    hm_clear(&hmap);
    return true;
}

int main() {
    bool ok = true;
    ok &= test_basic_lookup_size_clear();
    ok &= test_rehashing_movement();

    if (ok) {
        printf("PASS hashtable_test\n");
        return 0;
    } else {
        fprintf(stderr, "hashtable_test failed\n");
        return 1;
    }
}
