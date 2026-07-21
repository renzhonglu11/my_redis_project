add_executable(parse_req_test parse_req_test.cpp)
target_link_libraries(parse_req_test PRIVATE redis_common)
target_compile_options(parse_req_test PRIVATE -Wall -Wextra -pedantic)

add_test(NAME parse_req_test COMMAND parse_req_test)

add_executable(hashtable_test hashtable_test.cpp)
target_link_libraries(hashtable_test PRIVATE redis_common)
target_compile_options(hashtable_test PRIVATE -Wall -Wextra -pedantic)

add_test(NAME hashtable_test COMMAND hashtable_test)

add_executable(kv_store_test kv_store_test.cpp)
target_link_libraries(kv_store_test PRIVATE redis_common)
target_compile_options(kv_store_test PRIVATE -Wall -Wextra -pedantic)

add_test(NAME kv_store_test COMMAND kv_store_test)

add_executable(avl_test avl_test.cpp)
target_link_libraries(avl_test PRIVATE redis_common)
target_compile_options(avl_test PRIVATE -Wall -Wextra -pedantic)

add_test(NAME avl_test COMMAND avl_test)

add_executable(zset_test zset_test.cpp)
target_link_libraries(zset_test PRIVATE redis_common)
target_compile_options(zset_test PRIVATE -Wall -Wextra -pedantic)

add_test(NAME zset_test COMMAND zset_test)
