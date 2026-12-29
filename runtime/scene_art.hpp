#pragma once
#include "scene.hpp"
#include "sprites.hpp"

#include <array>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

// Makes what the graphics card needs of the textures of a Scene: pixels in all
// sizes down to one. High-definition ones come from the same files as other
// large images, on a thread of its own because that takes a while.
class SceneArt {
public:
    struct Levels {
        int width = 0, height = 0;                    // of the first one, the next ones have half of that
        std::vector<std::vector<std::uint8_t>> sizes; // red, green, blue, cover
    };
    using Palette = std::array<std::array<float, 3>, 256>; // 0 to 1

    explicit SceneArt(std::shared_ptr<const SpriteArt> art); // may be null
    ~SceneArt();

    static Levels plain(const SceneTexture& texture, const Palette& palette);

    // The large one of a texture, or null.
    const SpriteArt::Look* find(const SceneTexture& texture) const;
    // Asks for that. "take" returns it some time later, with its checksum. Of
    // more than "most" bytes only the smaller sizes are kept.
    void order(const SceneTexture& texture, std::size_t most);
    bool take(std::uint64_t& checksum, Levels& levels);
    bool waiting() const { return ordered_ != 0; }

private:
    struct Order {
        std::uint64_t checksum;
        std::uint16_t art;
        std::size_t most;
    };
    std::shared_ptr<const SpriteArt> art_;
    std::size_t ordered_ = 0; // and not taken yet
    std::mutex mutex_;
    std::condition_variable changed_;
    std::deque<Order> orders_;
    std::deque<std::pair<std::uint64_t, Levels>> done_;
    bool stopping_ = false;
    std::thread thread_;

    void run();
};
