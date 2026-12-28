#pragma once
#include "recomp/disc.hpp"

#include <cstdint>
#include <filesystem>
#include <istream>
#include <memory>
#include <string>
#include <vector>

// The user's copy of the game's CD: an ISO file, which has only the data, or a
// BIN file with its CUE sheet, which also has the music. An installed game works
// too, because it has the ISO image inside.
class DiscSource {
public:
    // Any of the files: of a BIN and its CUE it finds the other. Throws a
    // message for the user, in Italian, when the disc cannot be used.
    explicit DiscSource(const std::filesystem::path& file);
    ~DiscSource();
    DiscSource(const DiscSource&) = delete;
    DiscSource& operator=(const DiscSource&) = delete;

    // The data track as an ISO image.
    std::istream& image() { return *image_; }
    std::uint64_t image_size() const { return image_size_; }
    std::vector<std::uint8_t> read(const std::string& name); // a file on the disc
    bool has(const std::string& name) const;

    struct Audio {
        int number; // of the track on the CD
        std::filesystem::path file;
        std::uint64_t offset, size; // of 16-bit stereo samples at 44100 Hz
    };
    const std::vector<Audio>& audio() const { return audio_; }

    // Lets go of the file with the data, which Windows does not replace while it
    // is open. Nothing can be read afterwards.
    void close();

private:
    std::unique_ptr<std::streambuf> sectors_;
    std::unique_ptr<std::istream> image_;
    std::uint64_t image_size_ = 0;
    std::unique_ptr<recomp::Disc> disc_;
    std::vector<Audio> audio_;

    void open_data(const std::filesystem::path& file, std::uint64_t offset, std::uint64_t size);
    void open_sheet(const std::filesystem::path& sheet);
};
