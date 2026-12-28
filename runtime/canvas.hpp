#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Box {
    float x, y, w, h;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// A picture to draw on, in units that are "scale" pixels large, so that shapes
// and text are sharp at any size. Colours are 0xRRGGBB.
class Canvas {
public:
    Canvas(int width, int height, float scale);
    const std::uint32_t* pixels() const { return pixels_.data(); }
    int width() const { return width_; }
    int height() const { return height_; }

    // Filled, with a colour that changes from top to bottom.
    void fill(const Box& box, std::uint32_t top, std::uint32_t bottom, float radius = 0);
    // Text is UTF-8; y is the middle of the capital letters. Returns the width.
    float text(const std::string& text, float x, float y, float size, std::uint32_t colour);
    static float text_width(const std::string& text, float size);
    // Top-down rows, 3 bytes per pixel: blue, green, red.
    void picture(const std::vector<std::uint8_t>& bgr, int width, int height, const Box& box);

private:
    int width_, height_;
    float scale_;
    std::vector<std::uint32_t> pixels_;

    void blend(int x, int y, std::uint32_t colour, float amount);
};
