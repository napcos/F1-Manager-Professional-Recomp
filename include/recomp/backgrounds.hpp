#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>

namespace recomp {
// Backgrounds that the player made. The editor of the launcher puts them in
// f1-data/sfondi and the game shows them instead of those in f1-hd.dat. Each
// is named after the checksum of the game's own picture, so they still fit
// when f1-hd.dat changes:
//   89abcdef.png           the picture; any size, and what does not fit into
//                          856:480 is cut off at the edges
//   89abcdef-squadra.png   keeps the areas in the team's colour of f1-hd.dat;
//                          must have the size of the picture there
// JPEG files end in .jpg.
struct OwnBackground {
    static constexpr int width = 856, height = 480;

    static std::uint32_t checksum(const std::uint8_t* data, std::size_t size) { // CRC-32
        static const auto table = [] {
            std::array<std::uint32_t, 256> all{};
            for (std::uint32_t i = 0; i < 256; ++i) {
                auto value = i;
                for (int bit = 0; bit < 8; ++bit) value = value >> 1 ^ (value & 1 ? 0xedb88320u : 0);
                all[i] = value;
            }
            return all;
        }();
        std::uint32_t sum = 0xffffffff;
        for (std::size_t i = 0; i < size; ++i) sum = sum >> 8 ^ table[(sum ^ data[i]) & 255];
        return ~sum;
    }

    static std::filesystem::path name(std::uint32_t picture, bool team, bool jpeg) {
        char text[32];
        std::snprintf(text, sizeof text, "%08x%s%s", static_cast<unsigned>(picture), team ? "-squadra" : "", jpeg ? ".jpg" : ".png");
        return text;
    }

    std::filesystem::path file; // empty: there is none
    bool team = false;

    static OwnBackground find(const std::filesystem::path& folder, std::uint32_t picture) {
        std::error_code error;
        for (const bool team : {false, true})
            for (const bool jpeg : {false, true})
                if (const auto file = folder / name(picture, team, jpeg); std::filesystem::is_regular_file(file, error)) return {file, team};
        return {};
    }
};
}
