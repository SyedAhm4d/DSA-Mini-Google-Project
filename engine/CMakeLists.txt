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
# Stub executable so the toolchain can be verified before real code lands.
add_executable(engine src/main.cpp)

# Planned targets (add src files as they are built):
#   add_executable(indexer  src/indexer_main.cpp src/tokenizer.cpp src/lexicon.cpp ...)
#   add_executable(server   src/server_main.cpp  src/query_engine.cpp src/delta_index.cpp ...)
