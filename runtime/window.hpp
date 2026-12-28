#pragma once
#include <cstdint>

// The window on the desktop. Only Windows has one for now; elsewhere these do
// nothing and the picture is available through --screenshot.
namespace window {
bool open(); // false when there is no window support
void show(const std::uint8_t* pixels, int width, int height); // bottom-up rows, 24-bit, 4-byte aligned
void handle_events(); // passes keyboard and mouse to input
}
