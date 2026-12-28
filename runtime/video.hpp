#pragma once
#include "guest.hpp"

#include <cstdint>
#include <string>
#include <vector>

class State;

// A VGA card with VESA 1.2 modes. The game draws through the 64 KiB window at
// A0000h; switching banks copies the window to and from video memory.
namespace video {
void start(const std::string& screenshot, bool trace); // screenshot: BMP file kept up to date, or empty
bool bios_call(Registers& r);                          // INT 10h; false when not handled
bool real_bios_call(std::uint32_t& eax, std::uint32_t& ebx, std::uint32_t& ecx, std::uint32_t& edx,
                    std::uint32_t buffer);
bool read_port(std::uint32_t port, std::uint32_t& value);
bool write_port(std::uint32_t port, std::uint32_t size, std::uint32_t value);
// The picture on screen, made smaller: top-down rows, 24-bit.
std::vector<std::uint8_t> thumbnail(int width, int height);
void state(State& state);
}
