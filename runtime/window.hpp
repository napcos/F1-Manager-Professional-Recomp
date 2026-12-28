#pragma once
#include <cstdint>

// The window on the desktop, made with the Windows API or, elsewhere, SDL 2.
// Sizes are in pixels of the monitor.
namespace window {
struct Size {
    int width, height;
};
enum class Filter {
    hd,     // see upscale.hpp
    smooth, // blended pixels
    none,   // square pixels
};
struct Look {
    bool fullscreen = false;
    Size size{960, 720}; // when not full screen
    bool stretch = false; // fill the window instead of keeping the picture's 4:3 shape
    Filter filter = Filter::hd;
};

bool open(); // false when that is not possible
void change(const Look& look);
Size size();    // of the area to draw on
Size monitor(); // zero when unknown
void show(const std::uint8_t* pixels, int width, int height); // bottom-up rows, 24-bit, 4-byte aligned
// Shows a picture in the middle, over the darkened game, and the system's
// mouse pointer. Top-down rows of 0xffRRGGBB. Null takes it away.
void show_panel(const std::uint32_t* pixels, int width, int height);
void handle_events(); // passes keyboard and mouse to the menu and to input
}
