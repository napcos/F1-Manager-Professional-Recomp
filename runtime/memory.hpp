#pragma once
#include <cstdint>

class State;

// Memory handed to the game. Addresses are below 4 GiB and page-aligned.
namespace memory {
std::uint32_t allocate(std::uint32_t size); // 0 when full
bool release(std::uint32_t address);
std::uint32_t largest_free();

// Memory below 1 MiB, for buffers the game shares with real-mode DOS drivers
// and for the VGA window. Exits with a message if the system refuses it.
void map_low();
// An environment variable that Windows programs started from here must not get:
// it says that this process was started again to have that memory.
constexpr wchar_t mark[] = L"F1_LOW_MEMORY";
std::uint32_t allocate_low(std::uint32_t size); // 16-byte aligned, 0 when full
bool release_low(std::uint32_t address);

std::uint32_t arena_address(); // where allocate() takes its memory from
void state(State& state);
}
