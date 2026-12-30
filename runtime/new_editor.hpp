#pragma once
#include <filesystem>
#include <string>

// The launcher's editor instead of the game's own, which can do less.
namespace new_editor {
void start(const std::filesystem::path& program, const std::filesystem::path& data);
// The game opened a file. With the first one of its editor this ends the game
// and has the launcher show its editor. Without a launcher the old one opens.
void opened(const std::string& name);
}
