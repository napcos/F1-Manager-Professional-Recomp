#pragma once
#include "gpu.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>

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
enum class Shape {
    wide,      // the game's 4:3 picture, and scenery to the left and right of it
    original,  // 4:3
    stretched, // fills the window
};
enum class View { original, wide, full }; // as track::Size
struct Look {
    bool fullscreen = false;
    Size size{1280, 720}; // when not full screen
    Shape shape = Shape::wide;
    Filter filter = Filter::hd;
    View view = View::wide; // the 3D view of the track, which needs Vulkan
    RayTracing rays;        // for that view
    enlarging::Wanted enlarging; // the same
};

// High-definition backgrounds, see scenery.hpp. Without the file, or when it
// cannot be used, the game looks as it always did. "own" is a folder with the
// player's own pictures.
void use_scenery(const std::filesystem::path& file, const std::filesystem::path& own);
bool has_scenery();
// Vulkan draws with the graphics card, see gpu.hpp. Without it the processor
// does. "slow" also accepts a Vulkan that is itself a program, for tests.
enum class Vulkan { on, off, slow };
void use_vulkan(Vulkan wanted); // before open
std::string graphics_card();    // that draws, or empty
bool can_trace_rays();          // whether it has ray tracing
enlarging::Found enlarger();    // whether it has DLSS or FSR
void use_enlargers(const std::filesystem::path& folder); // where they are; before open
// Where Vulkan keeps the shaders compiled for this graphics card.
void keep_shaders(const std::filesystem::path& file); // before open
// Only compiles them, with a window that stays hidden. False without Vulkan.
bool prepare_shaders();
bool open(); // false when that is not possible
void change(const Look& look);
View view(); // which the player may have changed without the menu
Size size();    // of the area to draw on
Size monitor(); // zero when unknown
// How often to call show. With Vulkan more often: it does not wait for the
// drawing, and the game moves its pointer more than 100 times a second.
std::chrono::milliseconds refresh_time();
// Bottom-up rows, 24-bit, 4-byte aligned. In modes with 256 colours also the
// numbers of the colours, top row first, and the palette, or null.
void show(const std::uint8_t* pixels, int width, int height, const std::uint8_t* numbers, const std::uint8_t* palette);
// Instead of that, a frame of a restored film: the 4:3 picture is in the
// middle, and on a wide window more of it shows left and right. The same number
// means the same picture. Bottom-up rows, 24-bit.
void show_film(const std::uint8_t* pixels, int width, int height, std::uint64_t number);
// Shows a picture in the middle, over the darkened game, and the system's
// mouse pointer. Top-down rows of 0xffRRGGBB. Null takes it away.
void show_panel(const std::uint32_t* pixels, int width, int height);
void handle_events(); // passes keyboard and mouse to the menu and to input
}
