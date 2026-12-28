#pragma once
#include "recomp/disc.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace editor {
using Bytes = std::vector<std::uint8_t>;

// The files of an installed game: those of the disc, which is a part of the
// program, and in front of them those in f1-data, where changes go.
class GameFiles {
public:
    // Throws a message for the user, in Italian, when there is no game.
    explicit GameFiles(const std::filesystem::path& program);

    Bytes read(const std::string& name);     // as the game sees it
    Bytes original(const std::string& name); // from the disc
    Bytes original(const std::string& name, std::uint32_t offset, std::uint32_t size);
    bool changed(const std::string& name) const;
    void write(const std::string& name, const Bytes& contents);
    void restore(const std::string& name);

    const std::filesystem::path& folder() const { return folder_; } // of the installation
    std::filesystem::path backgrounds() const { return data_ / "sfondi"; }

private:
    std::filesystem::path folder_, data_;
    std::ifstream program_;
    std::unique_ptr<recomp::Disc> disc_;
};

// Writes a file that only gets its name once it is complete.
void write_file(const std::filesystem::path& path, const Bytes& contents);
Bytes read_file(const std::filesystem::path& path);
}
