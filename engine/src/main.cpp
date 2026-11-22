// Stub entry point — verifies the toolchain builds.
// Replace with indexer_main.cpp / server_main.cpp as components land.
#include <cstdio>
#include <cstdint>

int main() {
    // Sanity check: on-disk contract types must be fixed-width.
    static_assert(sizeof(std::uint32_t) == 4);
    static_assert(sizeof(std::uint64_t) == 8);
    std::puts("dsa_search_engine stub OK");
    return 0;
}
