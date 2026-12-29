#pragma once
#include "edition.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

// Gets the high-definition graphics from the releases of this project on
// GitHub. Only when the player asks for it.
namespace download {
struct Release {
    std::string url, version;
    std::uint64_t size = 0;
    std::string hash; // SHA-256, or empty when GitHub does not say
};
const char* file_name(Edition edition); // in a release

// The newest release that has this file, in GitHub's list of them. Not every
// release needs the graphics again. Without one, the address is empty.
Release newest(const std::string& list, const std::string& file);

// Puts the graphics for this edition into the game's folder, unless the newest
// are there already. An older file stays until the new one is complete. Tells
// how many bytes are there, and of how many. Returns the version. Throws a
// message for the user, or tools::Cancelled.
std::string backgrounds(Edition edition, const std::filesystem::path& folder, const std::function<void(std::uint64_t, std::uint64_t)>& report,
                        const std::atomic<bool>& cancel);
}
