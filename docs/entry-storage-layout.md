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

## server理解

```text
第一步：服务器拥有连接

fd2conn:
[null, null, null, null, Conn A, null, null, Conn B]


第二步：根据连接状态构造 poll_args

poll_args:
[
  {listen_fd, POLLIN},
  {4, POLLIN | POLLERR},
  {7, POLLOUT | POLLERR}
]


第三步：调用 poll()

poll(poll_args.data(), poll_args.size(), timeout_ms)


第四步：内核填写 revents

Client A 发来数据：

poll_args[1].revents = POLLIN


第五步：找到对应 Conn

conn = fd2conn[poll_args[1].fd]
     = fd2conn[4]
     = Conn A


第六步：处理读取

handle_read(conn)
```

一句话理解：

> `fd2conn` 是服务器长期保存的“连接数据库”，而 `poll_args` 是每一轮临时生成的“本轮要交给 `poll()` 监视的 socket 清单”。

[1]: https://build-your-own.org/redis/12/12_server.cpp.htm "redis/12/12_server.cpp | Build Your Own Redis with
C/C++"
