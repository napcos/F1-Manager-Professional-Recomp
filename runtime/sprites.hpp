#pragma once
#include "recomp/large_images.hpp"
#include "scenery.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <unordered_map>
#include <vector>

class State;

// High-definition letters, buttons and other small images ("sprites"), which
// come from f1-hd.dat, and the photos and logos that the player chose in the
// editor of the launcher: see recomp/large_images.hpp.
//
// The game draws every one with a few functions, which the runtime replaces: see
// sprites::start. So it knows which image went where, but not what became of it
// afterwards: the game also copies parts of its pictures around and draws other
// things on top. That is why each image counts only where the finished picture
// still has its pixels. There it is taken out, so that what was behind it
// appears again, and SpriteLayer puts the large one in its place.
class SpriteArt {
public:
    static constexpr int scale = recomp::LargeImages::scale;
    using Look = recomp::LargeImages::Look;

    // "own" is the folder with the player's files. Both may be missing.
    explicit SpriteArt(const std::filesystem::path& file, const std::filesystem::path& own = {});

    // Those of an image with this checksum, or null.
    const std::vector<Look>* find(std::uint64_t checksum) const;
    static std::uint64_t checksum(int width, int height, bool solid, const std::vector<std::uint8_t>& pixels) {
        return recomp::LargeImages::checksum(width, height, solid, pixels.data(), pixels.size());
    }

    struct Pixels {
        int width = 0, height = 0;         // of one frame
        std::vector<std::uint8_t> colours; // red, green, blue, cover, frames below each other
        std::vector<std::uint8_t> team;    // how dark the team's colour is and how much it covers, or empty; of a texture only the latter counts
    };
    const Pixels& pixels(std::uint16_t art); // read when first used
    Pixels read(std::uint16_t art) const;    // the same, not kept; any thread may do this

private:
    struct Part {
        std::uint32_t offset, size;
    };
    struct Art {
        std::array<Part, 2> parts;
        std::size_t file;
    };
    std::vector<std::filesystem::path> files_;
    std::vector<Art> arts_;
    std::vector<std::unique_ptr<Pixels>> pixels_;
    std::unordered_map<std::uint64_t, std::vector<Look>> looks_;

    void add(const std::filesystem::path& file);
};

// An image that the game drew.
struct Sprite {
    std::uint64_t checksum = 0;
    int width = 0, height = 0;
    bool solid = false;                       // whether pixels with number 0 count too
    std::vector<std::uint8_t> pixels;         // numbers of colours
    std::vector<std::uint32_t> borders;       // pairs of pixels next to each other, the first with a colour and the other without
    const std::vector<SpriteArt::Look>* looks = nullptr;
};
struct DrawnSprite {
    std::shared_ptr<const Sprite> sprite;
    std::shared_ptr<const std::vector<std::uint8_t>> behind; // what was there before
    int x = 0, y = 0;
    int colour = -1;         // instead of those of the image, or -1
    std::uint32_t order = 0; // grows with each one drawn
};

namespace sprites {
// Takes the place of the game's functions for images. Must come after
// game::load and before snapshot::start.
void start(std::shared_ptr<SpriteArt> art);
std::shared_ptr<SpriteArt> art(); // null without any
// What the game has drawn, oldest first. The same pointer as long as nothing changes.
std::shared_ptr<const std::vector<DrawnSprite>> drawn();
void state(State& state);
}

// Finds the images in a picture of the game and draws the large ones. Each
// thread that draws needs its own.
class SpriteLayer {
public:
    static constexpr int scale = SpriteArt::scale, wing = Scenery::wing;
    static constexpr int width = (Scenery::game_width + 2 * wing) * scale, height = Scenery::game_height * scale;
    static constexpr int tile = 8, tiles_across = (Scenery::game_width + 2 * wing) / tile, tiles_down = Scenery::game_height / tile; // in pixels of the game

    explicit SpriteLayer(std::shared_ptr<SpriteArt> art) : art_(std::move(art)) {}

    // Takes the images out of a picture (see Scenery::look) and draws the large
    // ones instead. "drawn" may be null for none.
    void look(std::vector<std::uint8_t>& numbers, const std::uint8_t* palette, const Scenery::Pointer& pointer,
              const std::shared_ptr<const std::vector<DrawnSprite>>& drawn);
    bool any() const { return any_; }
    // Rows of red, green and blue times cover, and cover, from the top left. Empty before the first image.
    const std::vector<std::uint8_t>& pixels() const { return pixels_; }
    // 1 for each tile that the last "look" changed, and for each that has something.
    const std::vector<std::uint8_t>& changed() const { return changed_; }
    const std::vector<std::uint8_t>& used() const { return used_; }
    // For each square of Scenery::cell pixels, whether an image other than the pointer is there.
    const std::vector<std::uint8_t>& busy() const { return busy_; }
    // Puts row y, from the top, of a finished picture with this place behind the images.
    void blend(std::uint32_t* row, int y, const Scenery::Place& place) const;

private:
    struct Shown {
        const DrawnSprite* drawn;
        const SpriteArt::Look* look;
        std::vector<std::uint8_t> visible; // for each pixel of the image
        int x, y, frame;
        float light;
        std::uint64_t signature;
    };
    void draw(const Shown& shown, const std::vector<std::uint8_t>& tiles);

    std::shared_ptr<SpriteArt> art_;
    std::vector<std::uint8_t> pixels_, changed_, used_, busy_;
    std::vector<std::uint64_t> signatures_; // of what each tile shows
    std::array<std::array<float, 3>, 256> palette_{};
    bool any_ = false;
};
