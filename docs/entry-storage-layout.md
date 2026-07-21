# `Entry` 在哈希表中的存储关系

```text
g_data.db
  └── bucket
        └── HNode* ──────┐
                          ▼
                    Entry（堆上）
                    ├── HNode node
                    ├── std::string key
                    ├── uint32_t type
                    ├── std::string val
                    └── ZSet zset
```

`g_data.db` 的哈希桶保存的是 `Entry::node` 的地址。`node` 是堆上
`Entry` 对象的成员，因此可以通过 `container_of(node, Entry, node)` 从
`HNode*` 找回完整的 `Entry*`，进而读取或修改对应的 `key`、`type`、
`val` 和 `zset`。

插入时：

```cpp
Entry *ent = new Entry();
hm_insert(&g_data.db, &ent->node);
```

查找后恢复 `Entry`：

```cpp
HNode *node = hm_lookup(...);
Entry *ent = container_of(node, Entry, node);
```


Znode,Zset:
```text
                    ZSet
              ┌───────────────┐
              │ root          │
              │ hmap          │
              └──────┬────────┘
                     │
       ┌─────────────┴─────────────┐
       │                           │
       ▼                           ▼

按 score 排序的 AVL 树         按 name 查找的 HMap

          bob(20)                  bucket
          /    \                     │
    alice(10)  carol(30)             ▼
                                   HNode
                                     │
                                     ▼
                                  ZNode bob
```

```text
                 同一个 ZNode
                name="bob"
                 score=20
                 /      \
          HNode hmap   AVLNode tree
             ↑              ↑
          哈希表索引       AVL 树索引
```