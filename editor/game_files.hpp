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
// Names are those of the Italian game. The English one has an E in them, which
// this class takes care of: DATA97_E/TEAMS.DAT for DATA97_I/TEAMS.DAT.
class GameFiles {
public:
    // Throws a message for the user, in Italian, when there is no game.
    explicit GameFiles(const std::filesystem::path& program);

    // Changes to this one go to another place, from where a new game takes
    // them: in its own, the running game has a copy.
    static constexpr const char* history = "SAVE/HISTORY.DAT";

    Bytes read(const std::string& name);     // as the game sees it
    Bytes original(const std::string& name); // from the disc
    Bytes original(const std::string& name, std::uint32_t offset, std::uint32_t size);
    bool changed(const std::string& name) const;
    void write(const std::string& name, const Bytes& contents);
    void restore(const std::string& name);

    bool english() const { return english_; } // the game, whatever the editor speaks
    const std::filesystem::path& folder() const { return folder_; } // of the installation
    std::filesystem::path backgrounds() const { return data_ / "sfondi"; }
    std::filesystem::path large_pictures() const { return data_ / "immagini"; }

private:
    std::filesystem::path folder_, data_;
    std::ifstream program_;
    std::unique_ptr<recomp::Disc> disc_;
    bool english_ = false;

    std::string own_name(std::string name) const;
    std::filesystem::path place(const std::string& name) const; // in f1-data
};

// Writes a file that only gets its name once it is complete.
void write_file(const std::filesystem::path& path, const Bytes& contents);
Bytes read_file(const std::filesystem::path& path);
}
