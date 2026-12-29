#pragma once
#include "scenery.hpp"
#include "sprites.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

// For computers without Vulkan; gpu.hpp does the same with the graphics card.
// Enlarges the game's picture on threads of its own, so that the game does not
// wait for it. It first smooths out the dots with which the game mixes colours
// from its palette of 256, then enlarges along edges instead of across them,
// and sharpens. The last two steps follow AMD's FidelityFX Super Resolution 1.
class Upscaler {
public:
    explicit Upscaler(std::shared_ptr<SpriteArt> sprites = nullptr); // large images, if any
    ~Upscaler();

    // What the game shows as numbers of colours, for replacing its background.
    struct Indexed {
        const std::uint8_t *pixels, *palette; // as for Scenery::look
        Scenery::Pointer pointer;
        std::shared_ptr<const std::vector<DrawnSprite>> drawn = nullptr; // see sprites::drawn
    };
    // Hands over a picture, 24-bit rows aligned to 4 bytes, and the size wanted.
    // One that has not been started yet is dropped. With a wing, the result is
    // that much wider on both sides; the scenery, if any, fills it.
    void submit(const std::uint8_t* pixels, int width, int height, int wanted_width, int wanted_height, int wing = 0,
                Scenery* scenery = nullptr, const Indexed* indexed = nullptr);

    // Calls "use" when there are new rows since the last time, with the whole
    // finished picture, 0x??RRGGBB in the same order of rows, and which rows are new.
    struct Result {
        const std::uint32_t* pixels;
        int width, height, first_row, last_row; // last_row is not included
        int wing;
    };
    bool collect(const std::function<void(const Result&)>& use);
    void wait(); // until everything handed over is finished

private:
    struct Work;
    std::unique_ptr<Work> work_;
};
