#include "canvas.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

extern "C" const unsigned char menu_font[]; // font.asm

namespace {
const stbtt_fontinfo& font() {
    static const stbtt_fontinfo info = [] {
        stbtt_fontinfo f;
        if (!stbtt_InitFont(&f, menu_font, 0)) throw std::runtime_error("The font of the menu is damaged");
        return f;
    }();
    return info;
}

// "size" is the height of capital letters.
float font_scale(float size) {
    static const float capital = [] {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetCodepointBox(&font(), 'H', &x0, &y0, &x1, &y1);
        return static_cast<float>(y1);
    }();
    return size / capital;
}

std::vector<int> characters(const std::string& text) {
    std::vector<int> out;
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x80) out.push_back(byte);
        else if (byte >= 0xc0) out.push_back(byte & (byte >= 0xe0 ? 0x0f : 0x1f));
        else if (!out.empty()) out.back() = out.back() << 6 | (byte & 0x3f);
    }
    return out;
}

float advance(int character, int next) {
    int width, bearing;
    stbtt_GetCodepointHMetrics(&font(), character, &width, &bearing);
    return static_cast<float>(width + (next ? stbtt_GetCodepointKernAdvance(&font(), character, next) : 0));
}

int channel(std::uint32_t colour, int shift) { return static_cast<int>(colour >> shift & 255); }

std::uint32_t mix(std::uint32_t from, std::uint32_t to, float amount) {
    std::uint32_t out = 0xff000000;
    for (const int shift : {0, 8, 16}) {
        const auto a = static_cast<float>(channel(from, shift)), b = static_cast<float>(channel(to, shift));
        out |= static_cast<std::uint32_t>(std::lround(a + (b - a) * amount)) << shift;
    }
    return out;
}
}

Canvas::Canvas(int width, int height, float scale)
    : width_(width), height_(height), scale_(scale), pixels_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0xff000000) {}

void Canvas::blend(int x, int y, std::uint32_t colour, float amount) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_ || amount <= 0) return;
    auto& pixel = pixels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x)];
    pixel = mix(pixel, colour, std::min(amount, 1.0f));
}

void Canvas::fill(const Box& box, std::uint32_t top, std::uint32_t bottom, float radius) {
    const float left = box.x * scale_, up = box.y * scale_, w = box.w * scale_, h = box.h * scale_, r = radius * scale_;
    for (int y = static_cast<int>(up); static_cast<float>(y) < up + h; ++y) {
        const auto colour = mix(top, bottom, std::clamp((static_cast<float>(y) - up) / h, 0.0f, 1.0f));
        for (int x = static_cast<int>(left); static_cast<float>(x) < left + w; ++x) {
            // Distance of the pixel's centre to the outline, negative inside.
            const float dx = std::fabs(static_cast<float>(x) + 0.5f - left - w / 2) - w / 2 + r;
            const float dy = std::fabs(static_cast<float>(y) + 0.5f - up - h / 2) - h / 2 + r;
            const float distance = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) + std::min(std::max(dx, dy), 0.0f) - r;
            blend(x, y, colour, 0.5f - distance);
        }
    }
}

float Canvas::text_width(const std::string& text, float size) {
    const auto all = characters(text);
    float width = 0;
    for (std::size_t i = 0; i < all.size(); ++i) width += advance(all[i], i + 1 < all.size() ? all[i + 1] : 0);
    return width * font_scale(size);
}

float Canvas::text(const std::string& text, float x, float y, float size, std::uint32_t colour) {
    const auto all = characters(text);
    const float scale = font_scale(size) * scale_;
    const int baseline = static_cast<int>(std::lround((y + size / 2) * scale_));
    float pen = x * scale_;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const float whole = std::floor(pen);
        int w = 0, h = 0, left = 0, top = 0;
        auto* glyph = stbtt_GetCodepointBitmapSubpixel(&font(), scale, scale, pen - whole, 0, all[i], &w, &h, &left, &top);
        for (int v = 0; v < h; ++v)
            for (int u = 0; u < w; ++u)
                blend(static_cast<int>(whole) + left + u, baseline + top + v, colour, static_cast<float>(glyph[v * w + u]) / 255.0f);
        stbtt_FreeBitmap(glyph, nullptr);
        pen += advance(all[i], i + 1 < all.size() ? all[i + 1] : 0) * scale;
    }
    return pen / scale_ - x;
}

void Canvas::picture(const std::vector<std::uint8_t>& bgr, int width, int height, const Box& box) {
    const float left = box.x * scale_, up = box.y * scale_, w = box.w * scale_, h = box.h * scale_;
    const auto at = [&](int x, int y, int c) {
        x = std::clamp(x, 0, width - 1), y = std::clamp(y, 0, height - 1);
        return static_cast<float>(bgr[static_cast<std::size_t>((y * width + x) * 3 + c)]);
    };
    for (int y = static_cast<int>(up); static_cast<float>(y) < up + h; ++y) {
        for (int x = static_cast<int>(left); static_cast<float>(x) < left + w; ++x) {
            const float u = (static_cast<float>(x) + 0.5f - left) * static_cast<float>(width) / w - 0.5f;
            const float v = (static_cast<float>(y) + 0.5f - up) * static_cast<float>(height) / h - 0.5f;
            const float fx = std::floor(u), fy = std::floor(v), ax = u - fx, ay = v - fy;
            const int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
            std::uint32_t colour = 0;
            for (int c = 0; c < 3; ++c) {
                const float value = (at(x0, y0, c) * (1 - ax) + at(x0 + 1, y0, c) * ax) * (1 - ay) +
                                    (at(x0, y0 + 1, c) * (1 - ax) + at(x0 + 1, y0 + 1, c) * ax) * ay;
                colour |= static_cast<std::uint32_t>(std::clamp(value, 0.0f, 255.0f)) << (c * 8);
            }
            blend(x, y, colour, 1);
        }
    }
}
