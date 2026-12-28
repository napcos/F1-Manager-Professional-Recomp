#pragma once
#include "recomp/game_image.hpp"
#include "recomp/le.hpp"

#include <atomic>
#include <filesystem>
#include <iosfwd>
#include <map>
#include <string>
#include <vector>

// Turns the game's 32-bit DOS code into 64-bit code.
using TextFiles = std::map<std::string, std::string>; // name, contents

// Rewrites the branches in what SR wrote.
void near_jumps(std::istream& in, std::ostream& out);
// Makes one DOS program of the drivers in 3D.RSC.
recomp::Bytes link_drivers(const recomp::Bytes& resources);

// Converts a DOS LE program and assembles the result into an ELF64 object.
// "hints" are SR's files, "includes" the macros its output needs. The work
// folder must exist and be empty.
recomp::Bytes convert(const recomp::Bytes& program, const TextFiles& hints, const TextFiles& includes, const std::filesystem::path& work,
                      const std::atomic<bool>& cancel);

// Puts objects at the addresses where the runtime expects the game.
recomp::GameImage link(const std::vector<recomp::Bytes>& objects);

// All of it, for the game: F1.EXE, 3D.RSC, and the hints for each.
recomp::GameImage convert_game(const recomp::Bytes& program, const recomp::Bytes& resources, const TextFiles& program_hints,
                               const TextFiles& driver_hints, const TextFiles& includes, const std::filesystem::path& work,
                               const std::atomic<bool>& cancel);
