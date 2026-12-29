#pragma once
#include "picture.hpp"
#include "recomp/large_images.hpp"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace editor {
// The player's photos and logos as the game shows them in high definition:
// larger than its own images and with all colours. There is one file for each
// owner of pictures, such as "pilota-12", see recomp/large_images.hpp.
class LargePictures {
public:
    explicit LargePictures(std::filesystem::path folder) : folder_(std::move(folder)) {}

    // "picture" is shown in place of the image of the game with these numbers.
    // It has "scale" times its size.
    static constexpr int scale = recomp::LargeImages::scale;
    struct Entry {
        std::uint64_t checksums[2]; // of the image, when it is drawn with its places of number 0 and without
        recomp::LargeImages::Look look;
        Picture picture;
    };
    static Entry entry(const std::uint8_t* numbers, int width, int height, const Palette& palette, Picture picture);

    void set(const std::string& owner, std::vector<Entry> entries) { waiting_[owner] = std::move(entries); }
    void remove(const std::string& owner) { waiting_[owner] = {}; }
    bool has(const std::string& owner) const;
    // The picture for an image of the game, when the owner has one.
    std::optional<Picture> find(const std::string& owner, const std::uint8_t* numbers, int width, int height) const;

    // The same for any file with large pictures, such as f1-hd.dat. Without one, nothing.
    static std::optional<Picture> find_in(const std::filesystem::path& file, const std::uint8_t* numbers, int width, int height);

    void save();       // what changed
    void remove_all(); // at once

private:
    std::filesystem::path folder_;
    std::map<std::string, std::vector<Entry>> waiting_; // not saved yet; empty: to be removed

    std::filesystem::path file(const std::string& owner) const { return folder_ / (owner + ".dat"); }
};
}
