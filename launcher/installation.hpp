#pragma once
#include "install.hpp"

// What the launcher's window and its command line both do.
namespace installation {
// Installs the game that this launcher carries the runtime for.
void run(const std::filesystem::path& disc, const std::filesystem::path& backgrounds, const std::filesystem::path& films, const std::filesystem::path& folder,
         const std::function<void(install::Progress)>& report, const std::atomic<bool>& cancel);

// Another launcher, such as RecompLauncher, can keep everything in a folder of
// its own, which it names in RECOMPLAUNCHER_DATA. Empty without one.
std::filesystem::path data_folder();
std::filesystem::path game_folder(); // in that folder, or empty
}
