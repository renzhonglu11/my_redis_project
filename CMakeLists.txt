cmake_minimum_required(VERSION 3.16)

project(make_redis_proj LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(PORT "6380" CACHE STRING "Default port for run-* targets")
set(REDIS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src")

add_library(redis_common STATIC
	src/buffer.cpp
	src/connection.cpp
	src/io.cpp
	src/kv_store.cpp
	src/protocol.cpp
	src/server_request.cpp
	src/server_data.cpp
	src/hashtable.cpp
	src/logger.cpp
	src/avl.cpp
	src/zset.cpp
)
target_include_directories(redis_common PUBLIC ${REDIS_SOURCE_DIR})
target_compile_options(redis_common PRIVATE -Wall -Wextra -pedantic)

add_executable(server src/server.cpp)
target_link_libraries(server PRIVATE redis_common)
target_compile_options(server PRIVATE -Wall -Wextra -pedantic)

add_executable(client src/client.cpp)
target_link_libraries(client PRIVATE redis_common)
target_compile_options(client PRIVATE -Wall -Wextra -pedantic)

add_executable(pipeline_client src/pipeline_client.cpp)
target_link_libraries(pipeline_client PRIVATE redis_common)
target_compile_options(pipeline_client PRIVATE -Wall -Wextra -pedantic)

add_executable(kv_client src/kv_client.cpp)
target_link_libraries(kv_client PRIVATE redis_common)
target_compile_options(kv_client PRIVATE -Wall -Wextra -pedantic)

enable_testing()

add_subdirectory(tests)

add_custom_target(run-server
	COMMAND server ${PORT}
	DEPENDS server
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

add_custom_target(run-client
	COMMAND client ${PORT}
	DEPENDS client
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

add_custom_target(run-pipeline-client
	COMMAND pipeline_client ${PORT}
	DEPENDS pipeline_client
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

add_custom_target(run-kv-client
	COMMAND kv_client ${PORT}
	DEPENDS kv_client
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

add_custom_target(run-test-clients
	COMMAND ${CMAKE_COMMAND} -E env PORT=${PORT} bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_clients.sh ${PORT}
	DEPENDS client
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)
