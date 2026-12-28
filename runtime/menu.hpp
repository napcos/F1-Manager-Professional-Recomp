#pragma once
#include <filesystem>

// The menu of this program, drawn over the game: screen settings, saved games
// and the way out. The game stands still while it is open.
namespace menu {
// Settings and saved games are kept in this folder. Applies the settings.
void start(const std::filesystem::path& folder);
// Called from an interrupt source. Returns when the player closes the menu.
void run_if_open();

// Events from the window. They return true when the game must not see them.
// Coordinates are pixels of the window.
bool take_key(unsigned scan_code, bool extended, bool down);
bool take_mouse(int x, int y);
bool take_button(bool right, bool down, int x, int y);
}
