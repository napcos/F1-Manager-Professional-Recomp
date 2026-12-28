#include "memory.hpp"

#include "guest.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/mman.h>
#endif

namespace {
constexpr std::uint32_t page = 4096, capacity = 64u << 20;
// Static storage is inside the executable image, which has a low address.
alignas(page) std::uint8_t arena[capacity];

struct Block {
    std::uint32_t size;
    bool used;
};
std::map<std::uint32_t, Block> blocks{{0, {capacity, false}}};

constexpr std::uint32_t low_start = 0x80000, low_end = 0xa0000, window_end = 0xb0000;
std::uint32_t low_next = low_start;
}

std::uint32_t memory::allocate(std::uint32_t size) {
    if (size == 0 || size > capacity) return 0;
    size = (size + page - 1) & ~(page - 1);
    for (auto& [offset, block] : blocks) {
        if (block.used || block.size < size) continue;
        if (block.size > size) blocks[offset + size] = {block.size - size, false};
        block = {size, true};
        std::memset(arena + offset, 0, size);
        return guest_address(arena + offset);
    }
    return 0;
}

bool memory::release(std::uint32_t address) {
    const auto it = blocks.find(address - guest_address(arena));
    if (it == blocks.end() || !it->second.used) return false;
    it->second.used = false;
    if (const auto next = std::next(it); next != blocks.end() && !next->second.used) {
        it->second.size += next->second.size;
        blocks.erase(next);
    }
    if (it != blocks.begin()) {
        const auto previous = std::prev(it);
        if (!previous->second.used) {
            previous->second.size += it->second.size;
            blocks.erase(it);
        }
    }
    return true;
}

std::uint32_t memory::largest_free() {
    std::uint32_t best = 0;
    for (const auto& [offset, block] : blocks)
        if (!block.used && block.size > best) best = block.size;
    return best;
}

void memory::map_low() {
    void* const wanted = guest_pointer<void>(low_start);
    constexpr std::size_t size = window_end - low_start;
#ifdef _WIN32
    const bool mapped = VirtualAlloc(wanted, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) == wanted;
#else
    // Without MAP_FIXED the address is only a request, so nothing is replaced.
    const bool mapped = mmap(wanted, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == wanted;
#endif
    if (mapped) return;
    std::fprintf(stderr, "The system does not allow memory at address %05Xh\n", low_start);
    std::exit(1);
}

std::uint32_t memory::allocate_low(std::uint32_t size) {
    size = (size + 15) & ~15u;
    if (size > low_end - low_next) return 0;
    const auto address = low_next;
    low_next += size;
    return address;
}
