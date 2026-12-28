#include "guest.hpp"
#include "memory.hpp"
#include "state.hpp"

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

    // A saved state brings back the blocks and what was in them.
    const auto kept = memory::allocate(5000);
    std::memset(guest_pointer(kept), 0x21, 5000);
    const auto free = memory::largest_free();
    State saved;
    memory::state(saved);
    std::memset(guest_pointer(kept), 0, 5000);
    *guest_pointer(0xaffff) = 0;
    if (!memory::release(kept) || !memory::allocate(100000)) return 8;
    State restored(saved.bytes());
    memory::state(restored);
    if (memory::largest_free() != free || *guest_pointer(kept + 4999) != 0x21 || *guest_pointer(0xaffff) != 0x5a) return 9;
    auto half = saved.bytes();
    half.resize(half.size() / 2);
    State broken(half);
    try {
        memory::state(broken);
        return 10;
    } catch (const std::runtime_error&) {
    }
    std::puts("memory tests passed");
}
