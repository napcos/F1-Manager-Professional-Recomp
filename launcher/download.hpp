#pragma once
#include "edition.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Gets the high-definition graphics and films from the links that this launcher
// was compiled with (F1_HD_ITALIAN_URL, F1_HD_ENGLISH_URL and F1_FILMS_URL in
// CMake). Only when the player asks for it.
namespace download {
const char* link(Edition edition); // empty when it was compiled without
const char* films_link();            // the same for both editions

// Puts the graphics for this edition into the game's folder, unless a file of
// the same size is there already. An older file stays until the new one is
// complete. Tells how many bytes are there, and of how many. Throws a message
// for the user, or tools::Cancelled.
void backgrounds(Edition edition, const std::filesystem::path& folder, const std::function<void(std::uint64_t, std::uint64_t)>& report,
                 const std::atomic<bool>& cancel);
// The same for the films.
void films(const std::filesystem::path& folder, const std::function<void(std::uint64_t, std::uint64_t)>& report, const std::atomic<bool>& cancel);

// What is at any https address, up to this many bytes.
std::vector<std::uint8_t> whole(const std::string& url, std::size_t limit, const std::function<void(std::uint64_t, std::uint64_t)>& report, const std::atomic<bool>& cancel);
}
