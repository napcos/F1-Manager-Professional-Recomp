#pragma once
#include "picture.hpp"
#include "recomp/language.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace editor {
// The large backgrounds: those of f1-hd.dat, and the player's own in front of
// them (see recomp/backgrounds.hpp). Changes are written at once.
class Backgrounds {
public:
    Backgrounds(const std::filesystem::path& file, const std::filesystem::path& folder); // the file may be missing

    int count() const { return static_cast<int>(entries_.size()); }
    std::string name(int number) const;
    bool changed(int number) const;
    bool has_film(int number) const { return entries_[static_cast<std::size_t>(number)].film; }

    Picture picture(int number) const; // as the game will show it
    // The files as they are, for the player to change.
    void export_to(int number, const std::filesystem::path& file) const;
    const char* extension(int number) const; // of that
    // Throws a message for the user when the file is no picture.
    void replace(int number, const std::filesystem::path& file);
    void restore(int number);

    // Areas in the colour of the team: whether the original has them, and
    // whether the player's own keeps them. That needs the original's size.
    bool has_team(int number) const { return entries_[static_cast<std::size_t>(number)].team_size != 0; }
    bool can_keep_team(int number) const;
    bool keeps_team(int number) const;
    void keep_team(int number, bool keep);

private:
    struct Entry {
        std::uint32_t art_offset, art_size, team_offset, team_size;
        std::uint32_t checksum;
        recomp::Text name; // null: not known
        std::uint32_t number;
        std::size_t order;
        bool film;
    };
    std::filesystem::path file_, folder_;
    std::vector<Entry> entries_;

    Bytes read(std::uint32_t offset, std::uint32_t size) const;
    Picture original(const Entry& entry) const;
    bool like_original(const Entry& entry, const Picture& picture) const;
};
}
