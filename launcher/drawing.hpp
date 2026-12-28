#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// What all pages of the launcher look like.
constexpr std::uint32_t orange = 0xffa81e, white = 0xffffff, grey = 0x8f88a8, lilac = 0xcfc4ff, green = 0x8df29a, red = 0xff6a5e; // as in the game's menu

// Shortens a text in the middle, where paths say least.
std::string shorten(const std::string& text, float size, float room);
std::vector<std::string> wrap(const std::string& text, float size, float room, std::size_t most);
