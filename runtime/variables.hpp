#pragma once
#include "game.hpp"

#include <cstdint>
#include <cstring>

// The game's own variables, by their addresses in the Italian F1.EXE, as in hints/f1.
namespace variables {
constexpr std::uint32_t turn = 0x1aba7c;    // whose turn it is, from 1
constexpr std::uint32_t sliders = 0x18ce94; // four, of the screen that improves a design

// Other editions have the same variables in the same order. Those with a value
// from the start, like the sliders, moved by another distance than the rest.
inline std::uint8_t* place(std::uint32_t address) {
    constexpr std::uint32_t first_without_value = 0x199ed0;
    return address < first_without_value ? game::sliders + (static_cast<std::int32_t>(address) - static_cast<std::int32_t>(sliders))
                                         : game::turn + (static_cast<std::int32_t>(address) - static_cast<std::int32_t>(turn));
}

template <class Value = std::int32_t>
Value get(std::uint32_t address) {
    Value value;
    std::memcpy(&value, place(address), sizeof value);
    return value;
}

inline void set(std::uint32_t address, int value) {
    const std::int32_t stored = value;
    std::memcpy(place(address), &stored, sizeof stored);
}
}
