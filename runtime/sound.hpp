#pragma once
#include "files.hpp"

#include <cstdint>

class State;

// Digital sound. The game's sound library (Miles 3.50) mixes everything itself
// and asks a small real-mode driver, through int 66h, to play two halves of a
// buffer in turn. This stands in for that driver.
namespace sound {
struct Call {
    std::uint16_t ax, bx, cx, dx, si, di;
};

// Adds the DIG.INI that the game's setup program would have written. With a
// recording path, sound goes to that WAV file and not to the speakers.
void start(Files& files, const std::string& recording);
// "driver" is the segment where the library loaded the driver file.
bool driver_call(std::uint16_t driver, Call& call);
// The game itself asks the card for its version and sets the volume of the CD.
bool read_port(std::uint32_t port, std::uint32_t& value);
bool write_port(std::uint32_t port, std::uint32_t value);
void state(State& state);
}
