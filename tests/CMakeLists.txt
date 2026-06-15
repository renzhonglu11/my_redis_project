add_executable(parse_req_test parse_req_test.cpp)
target_link_libraries(parse_req_test PRIVATE redis_common)
target_compile_options(parse_req_test PRIVATE -Wall -Wextra -pedantic)

add_test(NAME parse_req_test COMMAND parse_req_test)

add_executable(hashtable_test hashtable_test.cpp)
target_link_libraries(hashtable_test PRIVATE redis_common)
target_compile_options(hashtable_test PRIVATE -Wall -Wextra -pedantic)

add_test(NAME hashtable_test COMMAND hashtable_test)