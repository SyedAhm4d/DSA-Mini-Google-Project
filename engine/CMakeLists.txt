cmake_minimum_required(VERSION 3.20)
project(dsa_search_engine CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

if(MSVC)
    add_compile_options(/W4 /O2 /utf-8)
else()
    add_compile_options(-Wall -Wextra -O3)
endif()

# Header-only deps live here: cpp-httplib.h, nlohmann/json.hpp (see third_party/README.md)
include_directories(${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/third_party)

# ── Targets ──────────────────────────────────────────────────────────
set(ENGINE_COMMON src/tokenizer.cpp src/lexicon.cpp src/index_files.cpp)

add_executable(indexer src/indexer_main.cpp ${ENGINE_COMMON})
add_executable(inspect src/inspect_main.cpp ${ENGINE_COMMON})
add_executable(query src/query_main.cpp src/query_engine.cpp src/snippets.cpp src/ranker.cpp src/glove.cpp ${ENGINE_COMMON})
add_executable(autocomplete src/autocomplete_main.cpp src/trie.cpp ${ENGINE_COMMON})
add_executable(rank_test src/rank_test_main.cpp src/ranker.cpp)
add_executable(semantic src/semantic_main.cpp src/glove.cpp ${ENGINE_COMMON})

# Stub kept for toolchain sanity checks; remove once real mains are stable.
add_executable(engine src/main.cpp)

add_executable(server
    src/server_main.cpp
    src/compactor.cpp
    src/delta_index.cpp
    src/ingest_parser.cpp
    src/query_engine.cpp
    src/snippets.cpp
    src/trie.cpp
    src/ranker.cpp
    src/glove.cpp
    ${ENGINE_COMMON}
)
find_package(Threads REQUIRED)
target_link_libraries(server PRIVATE Threads::Threads)
if(WIN32 AND NOT MSVC)
    target_link_libraries(server PRIVATE ws2_32)
endif()
