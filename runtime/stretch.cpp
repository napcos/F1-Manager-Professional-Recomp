#include "stretch.hpp"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace {
// Where the middle of a pixel of the result falls between two of the original.
struct Place {
    int first, second;
    unsigned share; // of the second one, out of 256
};

Place place(int at, int size, int to_size) {
    const auto middle = (2 * static_cast<std::int64_t>(at) + 1) * size * 128 / to_size - 128;
    const auto position = static_cast<int>(std::clamp<std::int64_t>(middle, 0, (size - 1) * 256));
    const int first = position / 256;
    return {first, std::min(first + 1, size - 1), static_cast<unsigned>(position % 256)};
}

std::uint8_t blend(std::uint8_t a, std::uint8_t b, unsigned share) {
    return static_cast<std::uint8_t>((a * (256 - share) + b * share) >> 8);
}
}

const std::vector<std::uint32_t>& Stretcher::run(const std::uint8_t* pixels, int width, int height, int to_width, int to_height) {
    const auto columns = static_cast<std::size_t>(to_width), bytes = columns * 4;
    result_.resize(columns * static_cast<std::size_t>(to_height));
    std::vector<Place> across(columns);
    for (int x = 0; x < to_width; ++x) across[static_cast<std::size_t>(x)] = place(x, width, to_width);
    for (auto& row : rows_) {
        row.number = -1;
        row.pixels.assign(bytes, 0);
    }
    const auto widen = [&](Row& row, int number) {
        if (row.number == number) return;
        row.number = number;
        const auto* from = pixels + static_cast<std::ptrdiff_t>(number) * ((width * 3 + 3) & ~3);
        auto* to = row.pixels.data();
        for (const auto& p : across) {
            for (int c = 0; c < 3; ++c) to[c] = blend(from[p.first * 3 + c], from[p.second * 3 + c], p.share);
            to += 4;
        }
    };
    for (int y = 0; y < to_height; ++y) {
        const auto down = place(y, height, to_height);
        if (rows_[1].number == down.first) std::swap(rows_[0], rows_[1]);
        widen(rows_[0], down.first);
        widen(rows_[1], down.second);
        const auto *a = rows_[0].pixels.data(), *b = rows_[1].pixels.data();
        auto* to = reinterpret_cast<std::uint8_t*>(&result_[static_cast<std::size_t>(y) * columns]);
        for (std::size_t i = 0; i < bytes; ++i) to[i] = blend(a[i], b[i], down.share);
    }
    return result_;
}
