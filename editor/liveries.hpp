#pragma once
#include "game_files.hpp"
#include "large_pictures.hpp"
#include "picture.hpp"

#include <array>
#include <filesystem>
#include <vector>

namespace editor {
// What the cars look like on the track. Each is one picture, which 3D.RSC has
// as a texture of 512 x 512 pixels: twelve teams have their own, the others one
// in their colour. As with other pictures, a new one is also kept larger.
class Liveries {
public:
    static constexpr int teams = 12, colours = 16, count = teams + colours;

    Liveries(GameFiles& files, const std::filesystem::path& high_definition); // f1-hd.dat, which may be missing

    // Letters on it are the right way round, unlike in the game's file.
    Picture picture(int number) const;
    void set(int number, const Picture& picture); // square, throws a message for the user when it is not
    void restore(int number);
    bool changed(int number) const;
    void save(); // what changed

    // The car with such a picture, turned and seen from above by these angles, on nothing.
    Picture car(const Picture& livery, double turn, double above, int width, int height) const;

private:
    static constexpr int size = 512;
    GameFiles& files_;
    std::filesystem::path high_definition_;
    LargePictures large_;
    Bytes file_, original_;
    bool changed_ = false;
    std::array<std::uint32_t, count> starts_{}; // of the pixels
    Palette palette_{};
    Colours usable_{};
    struct Corner {
        float x, y, z, u, v;
    };
    std::vector<Corner> corners_; // three for each triangle of the car
};
}
