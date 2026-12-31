#include "memory.hpp"

#include "guest.hpp"
#include "recomp/game_image.hpp"
#include "state.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#endif

#ifdef _WIN32
extern "C" std::uint8_t guest_low[], guest_low_end[]; // in entry.asm
#endif

namespace {
constexpr std::uint32_t page = 4096, paragraph = 16, capacity = recomp::GameImage::arena_size;
constexpr std::uint32_t arena = recomp::GameImage::end; // free space in the program, see entry.asm

constexpr std::uint32_t low_start = 0x80000, low_end = 0xa0000, window_end = 0xb0000;
constexpr std::size_t low_size = window_end - low_start;

class Heap {
public:
    Heap(std::uint32_t base, std::uint32_t size, std::uint32_t unit) : unit_(unit), blocks_{{base, {size, false}}} {}

    std::uint32_t allocate(std::uint32_t size) {
        if (size == 0 || size > capacity) return 0;
        size = (size + unit_ - 1) & ~(unit_ - 1);
        for (auto& [address, block] : blocks_) {
            if (block.used || block.size < size) continue;
            if (block.size > size) blocks_[address + size] = {block.size - size, false};
            block = {size, true};
            std::memset(guest_pointer(address), 0, size);
            return address;
        }
        return 0;
    }

    bool release(std::uint32_t address) {
        const auto it = blocks_.find(address);
        if (it == blocks_.end() || !it->second.used) return false;
        it->second.used = false;
        if (const auto next = std::next(it); next != blocks_.end() && !next->second.used) {
            it->second.size += next->second.size;
            blocks_.erase(next);
        }
        if (it != blocks_.begin()) {
            const auto previous = std::prev(it);
            if (!previous->second.used) {
                previous->second.size += it->second.size;
                blocks_.erase(it);
            }
        }
        return true;
    }

    std::uint32_t largest_free() const {
        std::uint32_t best = 0;
        for (const auto& [address, block] : blocks_)
            if (!block.used && block.size > best) best = block.size;
        return best;
    }

    // The blocks, and what is in the used ones if this is the only copy.
    void state(State& state, bool contents) {
        auto left = state.count(blocks_.size());
        if (state.loading()) blocks_.clear();
        auto it = blocks_.begin();
        for (; left; --left) {
            std::uint32_t address = 0;
            Block block{};
            if (!state.loading()) address = it->first, block = it->second, ++it;
            state.values(address, block.size, block.used);
            if (state.loading()) blocks_[address] = block;
            if (contents && block.used) state.block(guest_pointer(address), block.size);
        }
    }

private:
    struct Block {
        std::uint32_t size;
        bool used;
    };
    std::uint32_t unit_;
    std::map<std::uint32_t, Block> blocks_;
};

Heap& extended() {
    static Heap heap(arena, capacity, page);
    return heap;
}
Heap& conventional() {
    static Heap heap(low_start, low_end - low_start, paragraph);
    return heap;
}

}

std::uint32_t memory::allocate(std::uint32_t size) { return extended().allocate(size); }
bool memory::release(std::uint32_t address) { return extended().release(address); }
std::uint32_t memory::largest_free() { return extended().largest_free(); }
std::uint32_t memory::allocate_low(std::uint32_t size) { return conventional().allocate(size); }
bool memory::release_low(std::uint32_t address) { return conventional().release(address); }

std::uint32_t memory::arena_address() { return arena; }

void memory::state(State& state) {
    extended().state(state, true);
    conventional().state(state, false);
    state.block(guest_pointer(low_start), low_size); // the VGA window included
}

void memory::map_low() {
    void* const wanted = guest_pointer<void>(low_start);
#ifdef _WIN32
    // Part of the program, so nothing else can be there. It is among the code, which is read-only.
    DWORD before;
    if (guest_address(guest_low) <= low_start && guest_address(guest_low_end) >= window_end &&
        VirtualProtect(wanted, low_size, PAGE_READWRITE, &before)) return;
#else
    // Without MAP_FIXED the address is only a request, so nothing is replaced.
    if (mmap(wanted, low_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == wanted) return;
#endif
    std::fprintf(stderr, "The system does not allow memory at address %05Xh\n", low_start);
    std::exit(1);
}
