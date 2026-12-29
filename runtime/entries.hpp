#pragma once
#include "guest.hpp"
#include "recomp/game_image.hpp"

// The runtime's functions whose addresses get into the game's memory, and so
// into saved games. They have to be the same in every version. On Linux CMake
// puts the functions at a fixed place. Windows refuses programs with gaps
// between sections, so there the game gets the address of a jump to each,
// which game::place writes.
extern "C" {
extern std::uint8_t guest_call_return[], guest_interrupt_return[]; // in entry.asm
void guest_default_interrupt();
}

namespace entries {
#ifdef _WIN32
constexpr bool jumps = true;
#else
constexpr bool jumps = false;
#endif
// In the order that entry.asm has too.
inline const void* function(unsigned number) {
    const void* const all[] = {guest_call_return, guest_interrupt_return, reinterpret_cast<const void*>(&guest_default_interrupt)};
    return all[number];
}
constexpr unsigned count = 3;

inline std::uint32_t address(unsigned number) {
    using recomp::GameImage;
    return jumps ? GameImage::entries + number * GameImage::entry_size : guest_address(function(number));
}
inline std::uint32_t call_return() { return address(0); }
inline std::uint32_t interrupt_return() { return address(1); }
inline std::uint32_t default_interrupt() { return address(2); }
}
