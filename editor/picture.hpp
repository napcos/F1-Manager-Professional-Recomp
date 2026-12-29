#pragma once
#include "game_files.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace editor {
// Top-down rows of red, green, blue and how opaque.
struct Picture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels;

    Picture() = default;
    Picture(int w, int h) : width(w), height(h), pixels(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4) {}
    std::uint8_t* at(int x, int y) { return &pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4]; }
    const std::uint8_t* at(int x, int y) const { return const_cast<Picture*>(this)->at(x, y); }
};

// PNG, JPEG, BMP, TGA and GIF. Throws a message for the user.
Picture decode_picture(const Bytes& file);
Bytes encode_png(const Picture& picture);

Picture resized(const Picture& picture, int width, int height);
// The same with half the size, much faster.
Picture halved(const Picture& picture);
// The middle part with this shape; "up" is how much of what is cut off goes at the top.
Picture cropped(const Picture& picture, double shape, double up = 0.5);
// Without empty edges.
Picture trimmed(const Picture& picture);
// Without the white, or the grey squares that stand for "nothing", around what
// a picture shows. Those with empty places or something else at the edge stay.
Picture without_background(const Picture& picture);
// With white behind it.
Picture flattened(const Picture& picture);
// Each empty place with the colours nearby.
Picture filled(const Picture& picture);
// Made wider or higher, with the colour of its edge, until its shape is between these two.
Picture padded(const Picture& picture, double narrowest, double widest);

using Palette = std::array<std::array<std::uint8_t, 3>, 256>;
using Colours = std::array<bool, 256>; // which of a palette may be used
// The numbers of the nearest colours, mixed by dots.
std::vector<std::uint8_t> to_palette(const Picture& picture, const Palette& palette, const Colours& usable, double light = 1);
}
