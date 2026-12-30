#pragma once

#include <string>
#include <vector>

// The launcher without its window, for other launchers and scripts:
//   f1-launcher --prepare --folder=<folder> [--game=<disc>] [--backgrounds=<f1-hd.dat> | --download-backgrounds]
//               [--films=<f1-film.dat> | --download-films] [--download-dlss] [--download-fsr]
//   f1-launcher --play --folder=<folder> [options of the game]
// Without a disc, --prepare makes the game again from the one in the folder.
// The folder may be left out when RECOMPLAUNCHER_DATA is set.
namespace command_line {
constexpr int not_installed = 20; // exit code of --play

// Those after the program's name in UTF-8, which main does not get on Windows.
std::vector<std::string> arguments(int argc, char** argv);

// Returns false when the window is wanted, or the exit code in "code".
bool run(int argc, char** argv, int& code);
}
