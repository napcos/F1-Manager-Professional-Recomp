#pragma once
#include "recomp/game_image.hpp"

namespace game {
// Copies an image to its addresses and connects it to the runtime.
void place(const recomp::GameImage& image);
}
