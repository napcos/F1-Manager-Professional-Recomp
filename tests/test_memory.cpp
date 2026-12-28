#include "guest.hpp"
#include "memory.hpp"

#include <cstdio>
#include <cstring>

// On Windows this also covers starting the program again to get the addresses.
int main() {
    memory::map_low();
    std::memset(guest_pointer(0xa0000), 0x5a, 0x10000);
    if (*guest_pointer(0xaffff) != 0x5a) return 1;

    const auto first = memory::allocate_low(1), second = memory::allocate_low(100);
    if (!first || first % 16 || second != first + 16) return 2;
    if (!memory::release_low(first) || memory::release_low(first)) return 3;
    if (memory::allocate_low(16) != first) return 4;
    if (memory::allocate_low(0x20000)) return 5;

    const auto before = memory::largest_free();
    const auto block = memory::allocate(5000);
    if (!block || block % 4096 || memory::largest_free() != before - 8192) return 6;
    if (!memory::release(block) || memory::largest_free() != before) return 7;
    std::puts("memory tests passed");
}
