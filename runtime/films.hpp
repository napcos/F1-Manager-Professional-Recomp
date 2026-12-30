#pragma once
#include <cstdint>
#include <filesystem>
#include <string>

// Restored films. The game goes on playing those of the disc, with their
// sound: each frame that it shows is looked up in f1-film.dat (made by
// tools/films/pack.py), which has the restored one. So skipping, pausing and
// saved games need nothing from here.
namespace films {
// Without the file, or when it cannot be used, the films look as on the disc.
void start(const std::filesystem::path& file);
// The game opens this file. When it is a film, its beginning is prepared.
void opened(const std::string& name);

struct Picture {
    const std::uint8_t* pixels = nullptr; // bottom-up rows, 24-bit; null: show what the game drew
    int width = 0, height = 0;            // 4:3 in the middle, and more left and right of it
    std::uint64_t number = 0;             // another one for each picture
};
// For what the game shows in its mode of 320x200: the numbers of the colours,
// top row first, and the palette. Valid until the next call.
Picture find(const std::uint8_t* numbers, const std::uint8_t* palette);
}
