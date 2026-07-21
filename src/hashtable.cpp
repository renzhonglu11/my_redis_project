#include "hashtable.h"
#include <cassert>
#include <cstdlib>

const size_t k_rehashing_work = 128; // 搬运的次数
const size_t k_max_load_factor = 8;

static HNode *h_detach(HTab *tab, HNode **from) {
	HNode *node = *from;
	*from = node->next;
	tab->size--;
	return node;
}

static void h_insert(HTab *targetTab, HNode *node) {
	size_t idx = node->hcode & targetTab->mask; // 取模，得到bucket的index
												// 头插法
	// targetTab->tab[idx] -> A -> B -> NULL
	node->next =
		targetTab
			->tab[idx]; // node->next指向原来的头结点, 即node -> A -> B -> NULL
	targetTab->tab[idx] = node; // targetTab->tab[idx] -> node -> A -> B -> NULL
	targetTab->size++;
}

static void h_init(HTab *tab, size_t n) {
	assert((n & (n - 1)) == 0); // n must be a power of 2
	// calloc会将分配的内存初始化为0，确保所有桶都被初始化为NULL
	tab->tab = (HNode **)calloc(n, sizeof(HNode *));
	tab->mask = n - 1;
	tab->size = 0;
}

static bool h_too_big(HTab *tab) {
	size_t threshold = (tab->mask + 1) * k_max_load_factor;
	return tab->size > threshold;
}

static void hm_trigger_rehashing(HMap *hmap) {
	hmap->older = hmap->newer; // (newer, older) <- (new_table, newer)
	h_init(&hmap->newer, (hmap->newer.mask + 1) * 2);
	hmap->migrate_pos = 0;
}

static void hm_help_rehashing(HMap *hmap) {
	size_t nwork = 0;
	while (nwork < k_rehashing_work && hmap->older.size > 0) {
		// find a non-empty slot
		// migrate_pos：第几个bucket
		HNode **from = &hmap->older.tab[hmap->migrate_pos];
		if (!*from) {
			hmap->migrate_pos++;
			continue; // empty slot
		}
		// move the first list item to the newer table
		h_insert(&hmap->newer, h_detach(&hmap->older, from));
		nwork++;
	}
	// discard the old table if done
	if (hmap->older.size == 0 && hmap->older.tab) {
		free(hmap->older.tab);
		hmap->older = HTab{};
	}
}

static HNode **h_lookup(HTab *htab, HNode *key, bool (*eq)(HNode *, HNode *)) {
	if (!htab->tab) {
		return NULL;
	}
	size_t idx = key->hcode & htab->mask;
	HNode **cur =
		&htab->tab[idx]; // get the pointer of the corrosponding bucket which
						 // points to the head of the linked list
	while (*cur) {
		if ((*cur)->hcode == key->hcode && eq(*cur, key)) {
			return cur;
		}
		cur = &(*cur)->next;
	}
	return NULL;
}

HNode *hm_lookup(HMap *hmap, HNode *key, bool (*eq)(HNode *, HNode *)) {
	hm_help_rehashing(hmap);
	HNode **from = h_lookup(&hmap->newer, key, eq);
	if (!from) {
		from = h_lookup(&hmap->older, key, eq);
	}
	return from ? *from : NULL;
}

size_t hm_size(HMap *hmap) { return hmap->newer.size + hmap->older.size; }

static bool h_foreach(HTab *htab, bool (*cb)(HNode *, void *), void *arg) {
	if (!htab->tab) {
		return true;
	}

	for (size_t i = 0; i <= htab->mask; ++i) {
		for (HNode *node = htab->tab[i]; node != NULL; node = node->next) {
			if (!cb(node, arg)) {
				return false;
			}
		}
	}
	return true;
}

bool hm_foreach(HMap *hmap, bool (*cb)(HNode *, void *), void *arg) {
	hm_help_rehashing(hmap);
	return h_foreach(&hmap->newer, cb, arg) &&
		   h_foreach(&hmap->older, cb, arg);
}

void hm_clear(HMap *hmap) {
	free(hmap->newer.tab);
	free(hmap->older.tab);
	*hmap = HMap{};
}

void hm_insert(HMap *hmap, HNode *node) {
	if (!hmap->newer.tab) {
		h_init(&hmap->newer, 4); // 4 buckets to start with
	}

	h_insert(&hmap->newer, node);

	if (hmap->older.tab) {
		// 继续搬运
		hm_help_rehashing(hmap);
		// Accelerate rehashing if newer table is already too big
		while (hmap->older.tab && h_too_big(&hmap->newer)) {
			hm_help_rehashing(hmap);
		}
		return;
	}

	if (h_too_big(&hmap->newer)) {
		// tigger rehashing
		hm_trigger_rehashing(hmap);
	}

	hm_help_rehashing(hmap); // migrate some keys
}

HNode *hm_delete(HMap *hmap, HNode *key, bool (*eq)(HNode *, HNode *)) {
	hm_help_rehashing(hmap);

	if (HNode **from = h_lookup(&hmap->newer, key, eq)) {
		return h_detach(&hmap->newer, from);
	}
	if (HNode **from = h_lookup(&hmap->older, key, eq)) {
		return h_detach(&hmap->older, from);
	}
	return NULL;
}
