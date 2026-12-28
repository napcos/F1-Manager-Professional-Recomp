#pragma once
#include "guest.hpp"

#include <cstdint>
#include <vector>

// The game loads the drivers of its 3D library from 3D.RSC. Their code was
// converted with the game's, so the copy the game loads only tells which
// driver it wants and which of its functions the driver calls.
namespace drivers {
// Called when the game has loaded a driver: its description of the driver, and
// the address the driver was loaded at.
void loaded(std::uint32_t image, std::uint32_t base);

// The variables of each driver, and what they hold before the game runs.
struct Data {
    std::uint8_t* memory;
    std::vector<std::uint8_t> original;
};
const std::vector<Data>& data(); // the first call has to come before the game runs
}
