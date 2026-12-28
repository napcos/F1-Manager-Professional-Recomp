#pragma once
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

class Files;

// Saved games that hold the whole machine: the game's memory and the state of
// the runtime. They work anywhere, also where the game itself cannot save.
//
// save and load may only be called from an interrupt source, where the game's
// registers are on its own stack.
namespace snapshot {
constexpr int thumbnail_width = 160, thumbnail_height = 120;

struct Info {
    bool exists = false, usable = false; // not usable: made by a build whose addresses differ, or damaged
    std::time_t time = 0;
    std::vector<std::uint8_t> thumbnail; // top-down rows, 3 bytes per pixel: blue, green, red
};

// Remembers the game's memory as it is before the game runs.
void start(Files& files);
Info inspect(const std::filesystem::path& path);
// Both return an empty string, or what went wrong, for the person playing.
// When load fails, the game goes on as if nothing had happened.
std::string save(const std::filesystem::path& path);
std::string load(const std::filesystem::path& path);
}
