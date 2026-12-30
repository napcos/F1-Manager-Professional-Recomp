#pragma once
#include "release.hpp"

#include <atomic>
#include <filesystem>
#include <functional>

// Newer versions of this launcher, from the releases that it was compiled with
// the address of (F1_RELEASES_URL in CMake). Only when the player asks for it.
// All of them throw messages for the user, or tools::Cancelled.
namespace update {
// The new launcher starts with this, and then updates the installed games.
constexpr char after_option[] = "--updated";

std::filesystem::path program(); // the file that the player opens

bool is_possible(); // false without an address, or when another launcher does it
std::optional<release::Release> find(const std::atomic<bool>& cancel);

// Puts the new launcher in the place of this one, which stays next to it with
// another name until "clean", because it still runs. Returns its path.
std::filesystem::path install(const release::Release& release, const std::function<void(std::uint64_t, std::uint64_t)>& report, const std::atomic<bool>& cancel);
void undo(); // when the new one does not start
void clean();
}
