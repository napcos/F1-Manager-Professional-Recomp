#pragma once
#include <cstdint>
#include <vector>

// Resizes a picture, blending neighbouring pixels. The Windows function for
// this can take longer than a frame under Wine.
class Stretcher {
public:
    // From 24-bit rows with 4-byte alignment to 32-bit ones, in the same order.
    // The result is valid until the next call.
    const std::vector<std::uint32_t>& run(const std::uint8_t* pixels, int width, int height, int to_width, int to_height);

private:
    struct Row {
        int number = -1;
        std::vector<std::uint8_t> pixels; // already as wide as the result
    };
    std::vector<std::uint32_t> result_;
    Row rows_[2];
};
