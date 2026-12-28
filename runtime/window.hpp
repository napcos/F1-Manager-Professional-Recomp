#pragma once
#include <cstdint>

// The window on the desktop, made with the Windows API or, elsewhere, SDL 2.
namespace window {
bool open(); // false when that is not possible
void show(const std::uint8_t* pixels, int width, int height); // bottom-up rows, 24-bit, 4-byte aligned
void handle_events(); // passes keyboard and mouse to input
}
