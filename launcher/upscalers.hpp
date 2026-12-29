#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// NVIDIA DLSS and AMD FSR 4, which enlarge a small picture of the 3D view with
// the graphics card's help. They are not ours and not in this launcher: a
// player who wants them gets them from their makers, into a folder of the game.
namespace upscalers {
struct File {
    const char* name;
    const char* url;
    std::uint64_t size;
    const char* hash; // SHA-256, so that it is the file we know
};
struct Upscaler {
    const char* id;
    const char* name;
    const char* maker;
    const char* cards_italian;
    const char* cards_english;
    std::vector<File> files; // the last one is the license
    std::uint64_t size() const;
};
const std::vector<Upscaler>& all(); // those for this system

std::filesystem::path folder(const Upscaler& upscaler, const std::filesystem::path& game);
bool installed(const Upscaler& upscaler, const std::filesystem::path& game); // all files, complete

// Tells how many bytes are there, and of how many. Throws a message for the
// user, or tools::Cancelled; nothing of it is left then.
void install(const Upscaler& upscaler, const std::filesystem::path& game, const std::function<void(std::uint64_t, std::uint64_t)>& report,
             const std::atomic<bool>& cancel);
void remove(const Upscaler& upscaler, const std::filesystem::path& game);
}
