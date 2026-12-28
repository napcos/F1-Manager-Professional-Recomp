#pragma once
#include "disc_source.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Makes a playable game of the user's disc. Messages of exceptions that the
// user can do something about are in Italian.
namespace install {
struct Request {
    std::filesystem::path disc;
    std::filesystem::path backgrounds; // f1-hd.dat, may be empty
    std::filesystem::path folder;
    const std::uint8_t* runtime; // the program without the game
    std::uint64_t runtime_size;
};
enum class Step { check, convert, write, music, backgrounds };
struct Progress {
    Step step;
    float done; // 0 to 1; negative when unknown
};

#ifdef _WIN32
constexpr char program_name[] = "f1.exe";
#else
constexpr char program_name[] = "f1";
#endif

// Checks that a disc has a supported edition of the game: Italian or English.
void check_disc(DiscSource& disc);
void check_backgrounds(const std::filesystem::path& file);

// Writes the program with the game inside.
void write_program(DiscSource& disc, const std::uint8_t* runtime, std::uint64_t runtime_size, const std::filesystem::path& to,
                   const std::function<void(Progress)>& report, const std::atomic<bool>& cancel);

// Everything. An older version of the game stays as it was until the new one
// is complete, and the user's saved games are not touched. Returns the program.
std::filesystem::path run(const Request& request, const std::function<void(Progress)>& report, const std::atomic<bool>& cancel);
}
