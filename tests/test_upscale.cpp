#include "upscale.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {
std::vector<std::uint32_t> latest;
int updated_rows = 0;

void enlarge(Upscaler& upscaler, const std::vector<std::uint8_t>& picture, int width, int height, int to_width, int to_height) {
    upscaler.submit(picture.data(), width, height, to_width, to_height);
    upscaler.wait();
    updated_rows = 0;
    upscaler.collect([&](const Upscaler::Result& r) {
        latest.assign(r.pixels, r.pixels + r.width * r.height);
        updated_rows = r.last_row - r.first_row;
    });
}
}

int main() {
    constexpr int width = 64, height = 48, row = width * 3;
    Upscaler upscaler;
    std::vector<std::uint8_t> picture(row * height);

    // One colour stays that colour, at any size.
    for (std::size_t i = 0; i < picture.size(); ++i) picture[i] = static_cast<std::uint8_t>(i % 3 == 0 ? 200 : i % 3 == 1 ? 100 : 30);
    enlarge(upscaler, picture, width, height, 211, 97);
    if (latest.size() != 211 * 97 || std::any_of(latest.begin(), latest.end(), [](auto p) { return (p & 0xffffff) != 0x1e64c8; })) return 1;

    // The same picture again is no work.
    enlarge(upscaler, picture, width, height, 211, 97);
    if (updated_rows) return 2;

    // Redoing only the rows that changed gives the same as doing everything.
    std::srand(1);
    for (auto& value : picture) value = static_cast<std::uint8_t>(std::rand());
    enlarge(upscaler, picture, width, height, 211, 97);
    for (const int changed : {0, 20, height - 1}) {
        for (int i = 0; i < row; ++i) picture[static_cast<std::size_t>(changed * row + i)] = static_cast<std::uint8_t>(std::rand());
        enlarge(upscaler, picture, width, height, 211, 97);
        if (!updated_rows || updated_rows > 40) return 3;
        const auto partly = latest;
        Upscaler fresh;
        enlarge(fresh, picture, width, height, 211, 97);
        if (partly != latest) return 4;
    }
    std::puts("upscale tests passed");
}
