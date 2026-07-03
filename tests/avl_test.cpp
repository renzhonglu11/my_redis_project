#include "avl.h"

#include <cstdio>

// ── helpers ───────────────────────────────────────────────────────────────

static uint32_t max_u32(uint32_t a, uint32_t b) { return a < b ? b : a; }

static bool avl_verify(AVLNode *node) {
    if (!node) return true;
    if (node->left && node->left->parent != node) {
        fprintf(stderr, "FAIL parent: left child of %p has parent %p\n",
                (void *)node, (void *)node->left->parent);
        return false;
    }
    if (node->right && node->right->parent != node) {
        fprintf(stderr, "FAIL parent: right child of %p has parent %p\n",
                (void *)node, (void *)node->right->parent);
        return false;
    }
    uint32_t eh = 1 + max_u32(avl_height(node->left), avl_height(node->right));
    if (node->height != eh) {
        fprintf(stderr, "FAIL height: node %p has %u, expected %u\n",
                (void *)node, node->height, eh);
        return false;
    }
    uint32_t ec = 1 + avl_cnt(node->left) + avl_cnt(node->right);
    if (node->cnt != ec) {
        fprintf(stderr, "FAIL cnt: node %p has %u, expected %u\n",
                (void *)node, node->cnt, ec);
        return false;
    }
    uint32_t lh = avl_height(node->left);
    uint32_t rh = avl_height(node->right);
    if (lh > rh + 1 || rh > lh + 1) {
        fprintf(stderr, "FAIL balance: node %p lh=%u rh=%u\n",
                (void *)node, lh, rh);
        return false;
    }
    return avl_verify(node->left) && avl_verify(node->right);
}

// ── init / helpers ────────────────────────────────────────────────────────

static bool test_avl_init() {
    AVLNode n;
    // scribble to catch missing field writes
    n.parent = (AVLNode *)0xdead;
    n.left = (AVLNode *)0xbeef;
    n.right = (AVLNode *)0xcafe;
    n.height = 99;
    n.cnt = 99;
    avl_init(&n);
    if (n.parent != NULL || n.left != NULL || n.right != NULL) {
        fprintf(stderr, "FAIL init: pointers not NULL\n");
        return false;
    }
    if (n.height != 1 || n.cnt != 1) {
        fprintf(stderr, "FAIL init: height=%u cnt=%u, expected 1 1\n",
                n.height, n.cnt);
        return false;
    }
    return true;
}

static bool test_avl_height_cnt_null() {
    if (avl_height(NULL) != 0) {
        fprintf(stderr, "FAIL: avl_height(NULL) != 0\n");
        return false;
    }
    if (avl_cnt(NULL) != 0) {
        fprintf(stderr, "FAIL: avl_cnt(NULL) != 0\n");
        return false;
    }
    return true;
}

static bool test_avl_height_cnt_nonnull() {
    AVLNode n;
    avl_init(&n);
    n.height = 5;
    n.cnt = 12;
    if (avl_height(&n) != 5) {
        fprintf(stderr, "FAIL: avl_height non-null\n");
        return false;
    }
    if (avl_cnt(&n) != 12) {
        fprintf(stderr, "FAIL: avl_cnt non-null\n");
        return false;
    }
    return true;
}

// ── avl_fix: single node & balanced trees ────────────────────────────────

static bool test_avl_fix_single() {
    AVLNode n;
    avl_init(&n);
    AVLNode *root = avl_fix(&n);
    if (root != &n) {
        fprintf(stderr, "FAIL fix single: root changed\n");
        return false;
    }
    return avl_verify(root);
}

static bool test_avl_fix_balanced_two() {
    //  root
    //  /  \
    // L    R
    AVLNode root, L, R;
    avl_init(&root); avl_init(&L); avl_init(&R);
    root.left = &L;  L.parent = &root;
    root.right = &R; R.parent = &root;

    AVLNode *new_root = avl_fix(&root);
    if (new_root != &root) {
        fprintf(stderr, "FAIL fix balanced two: root changed\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_fix: LL case (right rotation) ────────────────────────────────────

static bool test_avl_fix_ll() {
    //      3(root)
    //     /
    //    2(A)
    //   /
    //  1(B)
    AVLNode root, A, B;
    avl_init(&root); avl_init(&A); avl_init(&B);
    root.left = &A; A.parent = &root;
    A.left = &B;    B.parent = &A;

    AVLNode *new_root = avl_fix(&B); // walk up from deepest

    // After right rotation: A becomes root, B left child, root right child
    if (new_root != &A) {
        fprintf(stderr, "FAIL LL: expected root %p, got %p\n",
                (void *)&A, (void *)new_root);
        return false;
    }
    if (A.left != &B || A.right != &root) {
        fprintf(stderr, "FAIL LL: wrong structure after rotation\n");
        return false;
    }
    if (B.parent != &A || root.parent != &A) {
        fprintf(stderr, "FAIL LL: wrong parent pointers\n");
        return false;
    }
    if (root.left != NULL || root.right != NULL) {
        fprintf(stderr, "FAIL LL: old root should be leaf\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_fix: RR case (left rotation) ─────────────────────────────────────

static bool test_avl_fix_rr() {
    //  1(root)
    //   \
    //    2(A)
    //     \
    //      3(B)
    AVLNode root, A, B;
    avl_init(&root); avl_init(&A); avl_init(&B);
    root.right = &A; A.parent = &root;
    A.right = &B;    B.parent = &A;

    AVLNode *new_root = avl_fix(&B); // walk up from deepest

    // After left rotation: A becomes root, root left child, B right child
    if (new_root != &A) {
        fprintf(stderr, "FAIL RR: expected root %p, got %p\n",
                (void *)&A, (void *)new_root);
        return false;
    }
    if (A.left != &root || A.right != &B) {
        fprintf(stderr, "FAIL RR: wrong structure after rotation\n");
        return false;
    }
    if (root.parent != &A || B.parent != &A) {
        fprintf(stderr, "FAIL RR: wrong parent pointers\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_fix: LR case (left-right double rotation) ────────────────────────

static bool test_avl_fix_lr() {
    //      3(root)
    //     /
    //    1(A)
    //     \
    //      2(B)
    AVLNode root, A, B;
    avl_init(&root); avl_init(&A); avl_init(&B);
    root.left = &A; A.parent = &root;
    A.right = &B;   B.parent = &A;

    AVLNode *new_root = avl_fix(&B); // walk up from deepest

    // After double rotation: B becomes root, A left child, root right child
    if (new_root != &B) {
        fprintf(stderr, "FAIL LR: expected root %p, got %p\n",
                (void *)&B, (void *)new_root);
        return false;
    }
    if (B.left != &A || B.right != &root) {
        fprintf(stderr, "FAIL LR: wrong structure after rotation\n");
        return false;
    }
    if (A.parent != &B || root.parent != &B) {
        fprintf(stderr, "FAIL LR: wrong parent pointers\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_fix: RL case (right-left double rotation) ────────────────────────

static bool test_avl_fix_rl() {
    //  1(root)
    //   \
    //    3(A)
    //   /
    //  2(B)
    AVLNode root, A, B;
    avl_init(&root); avl_init(&A); avl_init(&B);
    root.right = &A; A.parent = &root;
    A.left = &B;     B.parent = &A;

    AVLNode *new_root = avl_fix(&B); // walk up from deepest

    // After double rotation: B becomes root, root left child, A right child
    if (new_root != &B) {
        fprintf(stderr, "FAIL RL: expected root %p, got %p\n",
                (void *)&B, (void *)new_root);
        return false;
    }
    if (B.left != &root || B.right != &A) {
        fprintf(stderr, "FAIL RL: wrong structure after rotation\n");
        return false;
    }
    if (root.parent != &B || A.parent != &B) {
        fprintf(stderr, "FAIL RL: wrong parent pointers\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_fix: incremental inserts walk-up pattern ───────────────────────

static bool test_avl_fix_chain() {
    // Simulate inserting nodes one by one on the left, calling avl_fix after
    // each insertion. This is the real usage pattern — avl_fix handles max
    // diff of 2, so building a 5-deep chain all at once would overflow it.
    AVLNode n1, n2, n3, n4, n5;
    avl_init(&n1); avl_init(&n2); avl_init(&n3);
    avl_init(&n4); avl_init(&n5);

    AVLNode *root = &n1; // start with single node

    // "insert" n2 as left child of n1
    n1.left = &n2; n2.parent = &n1;
    root = avl_fix(&n2);

    // "insert" n3 as left child of n2
    n2.left = &n3; n3.parent = &n2;
    root = avl_fix(&n3);

    // "insert" n4 as left child of n3
    n3.left = &n4; n4.parent = &n3;
    root = avl_fix(&n4);

    // "insert" n5 as left child of the leftmost node
    // find leftmost: walk down from root
    AVLNode *cur = root;
    while (cur->left) cur = cur->left;
    cur->left = &n5; n5.parent = cur;
    root = avl_fix(&n5);

    if (!root) {
        fprintf(stderr, "FAIL chain: root is NULL\n");
        return false;
    }
    return avl_verify(root);
}

// ── avl_fix: RR at root with inner child ────────────────────────────────

static bool test_avl_fix_rr_inner() {
    //      root
    //     /   \
    //   L       A
    //          / \
    //         X   B
    //              \
    //               C
    // Imbalance is at root: lh=1 (L), rh=3 (A→B→C). Fix is rot_left(root).
    // After rotation: A becomes root, root becomes A->left with children L,X.
    AVLNode root, L, A, X, B, C;
    avl_init(&root); avl_init(&L); avl_init(&A);
    avl_init(&X); avl_init(&B); avl_init(&C);
    root.left = &L;  L.parent = &root;
    root.right = &A; A.parent = &root;
    A.left = &X;     X.parent = &A;
    A.right = &B;    B.parent = &A;
    B.right = &C;    C.parent = &B;

    AVLNode *new_root = avl_fix(&C);

    if (!new_root) {
        fprintf(stderr, "FAIL RR inner: root is NULL\n");
        return false;
    }
    // After rot_left(root): A becomes the new root
    // A->left  = root (old root), root->right = X (inner)
    // A->right = B
    if (new_root != &A) {
        fprintf(stderr, "FAIL RR inner: expected A as new root, got %p\n",
                (void *)new_root);
        return false;
    }
    // old root is now left child of A, holding L and X
    if (A.left != &root || root.right != &X) {
        fprintf(stderr, "FAIL RR inner: wrong structure after rotation\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_del: leaf node ───────────────────────────────────────────────────

static bool test_avl_del_leaf() {
    //  root
    //  /  \
    // L    R
    AVLNode root, L, R;
    avl_init(&root); avl_init(&L); avl_init(&R);
    root.left = &L;  L.parent = &root;
    root.right = &R; R.parent = &root;

    // Fix heights
    avl_fix(&L);

    // Delete leaf L
    AVLNode *new_root = avl_del(&L);
    if (new_root != &root) {
        fprintf(stderr, "FAIL del leaf: root changed unexpectedly\n");
        return false;
    }
    if (root.left != NULL) {
        fprintf(stderr, "FAIL del leaf: L not removed\n");
        return false;
    }
    if (root.right != &R) {
        fprintf(stderr, "FAIL del leaf: R should still be right child\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_del: node with only left child ───────────────────────────────────

static bool test_avl_del_left_child_only() {
    //  root
    //  /
    // L
    AVLNode root, L;
    avl_init(&root); avl_init(&L);
    root.left = &L; L.parent = &root;
    avl_fix(&L);

    AVLNode *new_root = avl_del(&root);
    if (new_root != &L) {
        fprintf(stderr, "FAIL del left only: L should become root\n");
        return false;
    }
    if (L.parent != NULL) {
        fprintf(stderr, "FAIL del left only: new root parent should be NULL\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_del: node with only right child ──────────────────────────────────

static bool test_avl_del_right_child_only() {
    //  root
    //    \
    //     R
    AVLNode root, R;
    avl_init(&root); avl_init(&R);
    root.right = &R; R.parent = &root;
    avl_fix(&R);

    AVLNode *new_root = avl_del(&root);
    if (new_root != &R) {
        fprintf(stderr, "FAIL del right only: R should become root\n");
        return false;
    }
    if (R.parent != NULL) {
        fprintf(stderr, "FAIL del right only: new root parent should be NULL\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_del: root node (leaf) ────────────────────────────────────────────

static bool test_avl_del_root_leaf() {
    AVLNode root;
    avl_init(&root);
    AVLNode *new_root = avl_del(&root);
    if (new_root != NULL) {
        fprintf(stderr, "FAIL del root leaf: expected NULL\n");
        return false;
    }
    return true;
}

// ── avl_del: node with two children, successor is direct right child ─────

static bool test_avl_del_two_children_successor_direct_right() {
    //    root
    //   /    \
    //  L      S(successor)
    //           \
    //            C
    AVLNode root, L, S, C;
    avl_init(&root); avl_init(&L); avl_init(&S); avl_init(&C);
    root.left = &L;  L.parent = &root;
    root.right = &S; S.parent = &root;
    S.right = &C;    C.parent = &S;
    avl_fix(&L); // fix heights bottom-up
    avl_fix(&C);

    AVLNode *new_root = avl_del(&root);

    // S should become new root with L as left and C as right child
    if (new_root != &S) {
        fprintf(stderr, "FAIL del two children direct: expected root %p, got %p\n",
                (void *)&S, (void *)new_root);
        return false;
    }
    if (S.left != &L || S.right != &C) {
        fprintf(stderr, "FAIL del two children direct: wrong structure\n");
        return false;
    }
    if (L.parent != &S || C.parent != &S) {
        fprintf(stderr, "FAIL del two children direct: wrong parent pointers\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_del: node with two children, successor deeper in left chain ──────

static bool test_avl_del_two_children_successor_deep() {
    //    root
    //   /    \
    //  L      R
    //        /
    //       S (successor)
    AVLNode root, L, R, S;
    avl_init(&root); avl_init(&L); avl_init(&R); avl_init(&S);
    root.left = &L;  L.parent = &root;
    root.right = &R; R.parent = &root;
    R.left = &S;     S.parent = &R;
    avl_fix(&L); avl_fix(&S);

    AVLNode *new_root = avl_del(&root);

    // S becomes new root, L left child, R right child
    if (new_root != &S) {
        fprintf(stderr, "FAIL del two children deep: expected root %p, got %p\n",
                (void *)&S, (void *)new_root);
        return false;
    }
    if (S.left != &L || S.right != &R) {
        fprintf(stderr, "FAIL del two children deep: wrong structure\n");
        return false;
    }
    if (L.parent != &S || R.parent != &S) {
        fprintf(stderr, "FAIL del two children deep: wrong parent pointers\n");
        return false;
    }
    // R should have no left child (S was detached from it)
    if (R.left != NULL) {
        fprintf(stderr, "FAIL del two children deep: R.left should be NULL\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_del: triggers rebalancing ────────────────────────────────────────

static bool test_avl_del_rebalance() {
    // Build a balanced tree of 3 nodes and delete one to trigger rebalance
    //
    //     root
    //    /    \
    //   L      R
    //  /
    // LL
    //
    // Delete R → root becomes left-heavy (lh=2, rh=0 after update).
    // avl_del will call avl_fix from root's parent position which should
    // trigger a right rotation.
    AVLNode root, L, R, LL;
    avl_init(&root); avl_init(&L); avl_init(&R); avl_init(&LL);
    root.left = &L;  L.parent = &root;
    root.right = &R; R.parent = &root;
    L.left = &LL;    LL.parent = &L;

    // fix heights by walking up from deepest
    avl_fix(&LL);
    avl_fix(&R);

    AVLNode *new_root = avl_del(&R);

    if (!new_root) {
        fprintf(stderr, "FAIL del rebalance: root is NULL\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── avl_del: delete from deeper position, check chain rebalance ─────────

static bool test_avl_del_deep_rebalance() {
    //        root
    //       /    \
    //      A      B
    //     / \
    //    C   D
    //   /
    //  E
    //
    // Delete B → root becomes left-heavy. The avl_fix call from avl_del_easy
    // should rebalance properly.
    AVLNode root, A, B, C, D, E;
    avl_init(&root); avl_init(&A); avl_init(&B);
    avl_init(&C); avl_init(&D); avl_init(&E);
    root.left = &A;  A.parent = &root;
    root.right = &B; B.parent = &root;
    A.left = &C;     C.parent = &A;
    A.right = &D;    D.parent = &A;
    C.left = &E;     E.parent = &C;

    avl_fix(&E);
    avl_fix(&D);
    avl_fix(&B);

    AVLNode *new_root = avl_del(&B);

    if (!new_root) {
        fprintf(stderr, "FAIL del deep rebalance: root is NULL\n");
        return false;
    }
    return avl_verify(new_root);
}

// ── stress: insert-like pattern, then delete one by one ─────────────────

static bool test_avl_insert_delete_sequence() {
    // Simulate building a tree by inserting nodes and then deleting them.
    // We use avl_fix after each "insert" (manual pointer wiring) and
    // avl_del for removals, verifying invariants after each step.

    AVLNode nodes[7];
    for (int i = 0; i < 7; i++) avl_init(&nodes[i]);

    // Build a balanced BST-like structure:
    //         n3 (root)
    //       /      \
    //      n1       n5
    //     /  \     /  \
    //    n0  n2  n4   n6
    AVLNode *root = &nodes[3];
    root->left = &nodes[1];  nodes[1].parent = root;
    root->right = &nodes[5]; nodes[5].parent = root;
    nodes[1].left = &nodes[0];  nodes[0].parent = &nodes[1];
    nodes[1].right = &nodes[2]; nodes[2].parent = &nodes[1];
    nodes[5].left = &nodes[4];  nodes[4].parent = &nodes[5];
    nodes[5].right = &nodes[6]; nodes[6].parent = &nodes[5];

    // Fix heights from deepest leaves
    avl_fix(&nodes[0]);
    avl_fix(&nodes[2]);
    avl_fix(&nodes[4]);
    avl_fix(&nodes[6]);

    if (!avl_verify(root)) return false;

    // Delete leaves one by one, verifying after each
    root = avl_del(&nodes[0]);
    if (!avl_verify(root)) { fprintf(stderr, "FAIL seq: after del n0\n"); return false; }

    root = avl_del(&nodes[2]);
    if (!avl_verify(root)) { fprintf(stderr, "FAIL seq: after del n2\n"); return false; }

    root = avl_del(&nodes[4]);
    if (!avl_verify(root)) { fprintf(stderr, "FAIL seq: after del n4\n"); return false; }

    root = avl_del(&nodes[6]);
    if (!avl_verify(root)) { fprintf(stderr, "FAIL seq: after del n6\n"); return false; }

    // Delete internal node
    root = avl_del(&nodes[1]);
    if (!avl_verify(root)) { fprintf(stderr, "FAIL seq: after del n1\n"); return false; }

    // Delete another internal node
    root = avl_del(&nodes[5]);
    if (!avl_verify(root)) { fprintf(stderr, "FAIL seq: after del n5\n"); return false; }

    // Only n3 should remain
    root = avl_del(&nodes[3]);
    if (root != NULL) {
        fprintf(stderr, "FAIL seq: expected NULL after deleting all\n");
        return false;
    }

    return true;
}

// ── avl_fix: cnt maintained through rotations ────────────────────────────

static bool test_avl_fix_cnt_maintained() {
    // Build LL case and verify cnt values after rotation
    AVLNode root, A, B;
    avl_init(&root); avl_init(&A); avl_init(&B);
    root.left = &A; A.parent = &root;
    A.left = &B;    B.parent = &A;

    AVLNode *new_root = avl_fix(&B);

    // After rotation, total count should be 3
    if (new_root->cnt != 3) {
        fprintf(stderr, "FAIL cnt: root has cnt=%u, expected 3\n",
                new_root->cnt);
        return false;
    }
    // new_root is A. A->left = B, A->right = root.
    // B->cnt = 1, root->cnt = 1
    if (B.cnt != 1) {
        fprintf(stderr, "FAIL cnt: B has cnt=%u, expected 1\n", B.cnt);
        return false;
    }
    if (root.cnt != 1) {
        fprintf(stderr, "FAIL cnt: old root has cnt=%u, expected 1\n", root.cnt);
        return false;
    }
    return avl_verify(new_root);
}

// ── main ─────────────────────────────────────────────────────────────────

int main() {
    bool ok = true;
    ok &= test_avl_init();
    ok &= test_avl_height_cnt_null();
    ok &= test_avl_height_cnt_nonnull();
    ok &= test_avl_fix_single();
    ok &= test_avl_fix_balanced_two();
    ok &= test_avl_fix_ll();
    ok &= test_avl_fix_rr();
    ok &= test_avl_fix_lr();
    ok &= test_avl_fix_rl();
    ok &= test_avl_fix_chain();
    ok &= test_avl_fix_rr_inner();
    ok &= test_avl_del_leaf();
    ok &= test_avl_del_left_child_only();
    ok &= test_avl_del_right_child_only();
    ok &= test_avl_del_root_leaf();
    ok &= test_avl_del_two_children_successor_direct_right();
    ok &= test_avl_del_two_children_successor_deep();
    ok &= test_avl_del_rebalance();
    ok &= test_avl_del_deep_rebalance();
    ok &= test_avl_insert_delete_sequence();
    ok &= test_avl_fix_cnt_maintained();

    if (ok) {
        printf("PASS avl_test\n");
        return 0;
    } else {
        fprintf(stderr, "avl_test failed\n");
        return 1;
    }
}
