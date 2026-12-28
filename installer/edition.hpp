#pragma once
#include "disc_source.hpp"

#include <cstdint>
#include <vector>

// The game was sold as a separate disc for each language. They differ in F1.EXE,
// so each needs hints of its own, and share 3D.RSC. Only these are supported.
enum class Edition { italian, english };

struct Game { // what the conversion needs from the disc
    Edition edition;
    std::vector<std::uint8_t> program, resources;
};

// Finds out which edition a disc has. Throws a message for the user, in
// Italian, when it has another language or another version.
Game recognize(DiscSource& disc);

const char* hints_of(Edition edition); // the folder in "hints"
