# CLAUDE.md

A "build your own Redis"-style learning project in C++17. CMake build, a static
`redis_common` library, several executables, and a `tests/` suite run via CTest.

## Build

```bash
cmake -S . -B build            # configure (re-run after editing CMakeLists)
cmake --build build            # build everything
cmake --build build --target zset_test   # build one target
```

`redis_common` is compiled with `-Wall -Wextra -pedantic`. No `-Werror`, so
warnings do not break the build.

## Run tests

```bash
ctest --test-dir build              # whole suite
ctest --test-dir build -R zset      # filter by name
./build/tests/zset_test             # run one binary directly
```

Each test binary prints `PASS <name>` on success and returns 0, or prints a
`FAIL ...` line to stderr and returns 1.

## Memory checking

Two complementary tools — pick one, do not combine (ASan's runtime conflicts
with valgrind).

### Valgrind (no recompile needed — run on the existing binary)

```bash
# one test
valgrind --leak-check=full \
         --show-leak-kinds=definite,indirect \
         --track-origins=yes \
         --error-exitcode=99 \
         ./build/tests/zset_test
```

Batch over all tests (non-zero exit code = problem found):

```bash
for t in parse_req_test hashtable_test kv_store_test avl_test zset_test; do
    valgrind --leak-check=full --show-leak-kinds=definite,indirect \
             --error-exitcode=99 ./build/tests/$t >/dev/null 2>/tmp/vg_$t.log
    printf "%-18s exit=%d  " "$t" "$?"
    grep -hoE "definitely lost: [0-9]+ bytes|ERROR SUMMARY: [0-9]+ errors" \
         /tmp/vg_$t.log | tr '\n' ' '
    echo
done
```

Reading the output:
- `definitely lost` — a real leak; the stack shows the **allocation** site (not
  the missing free). Go find who should have freed it.
- `still reachable` — a pointer still exists at exit (globals, library
  internals); usually ignorable.
- `Invalid read/write of size N` — use-after-free or out-of-bounds.
- `--error-exitcode=99` makes leaks/failures visible to scripts and CI.

Valgrind is ~10-50x slower — fine for unit tests, not for the server.

### AddressSanitizer + UBSan (requires recompile, much faster, catches more)

ASan also catches stack/global buffer overflows that valgrind misses.

```bash
clang++ -std=c++17 -I. -fsanitize=address,undefined \
        -fno-sanitize-recover=undefined -g -O1 \
        tests/zset_test.cpp avl.cpp hashtable.cpp -o /tmp/zset_test_asan
ASAN_OPTIONS=detect_leaks=1 /tmp/zset_test_asan
```

Note: ASan/UBSan need to be added to the target's compile flags in CMake to
apply to the whole project, not just hand-compiled binaries.

## Project notes

- **`zset.cpp` is not yet in the `redis_common` library** (see `CMakeLists.txt`).
  `znode_new` is `static`, and `tests/zset_test.cpp` reaches it by
  `#include "zset.cpp"` directly. When `zset.cpp` is added to the library,
  remove the `#include` and link normally instead.
- **`ZNode::name` is a `char name[0]` flexible array** (`zset.h`), which is a C
  extension. `-pedantic` warns `ISO C++ forbids zero-size array`. Non-fatal
  today; wrap the struct in `#pragma GCC diagnostic ignored "-Wpedantic"` if it
  becomes noise.
- `ZSet` is dual-indexed: an AVL tree (`root`, ordered by score) and a hashtable
  (`hmap`, keyed by name). One `ZNode` is linked into both via its `tree` and
  `hmap` members; `container_of` recovers the `ZNode*` from either.
