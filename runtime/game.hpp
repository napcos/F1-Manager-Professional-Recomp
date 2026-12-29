#pragma once
#include <cstdint>
#include <istream>

// The converted game. It is not linked with the runtime but attached to the
// program, so one runtime, built in advance, fits any conversion.
namespace game {
// Copies it to its place in memory. Throws when the program has none.
void load(std::istream& program);

extern std::uint8_t *code, *code_end;
extern std::uint8_t *data, *stack; // the stack begins at the end of the data
// Some of the game's variables. Each edition has its data at other addresses, but
// what is near these, or follows "turn", is at the same distance from them.
extern std::uint8_t *c_runtime, *sliders, *turn;
// Its functions that draw images, see draw.cpp.
extern std::uint8_t *draw_normal, *draw_coloured, *draw_clipped, *draw_solid, *draw_ahead, *draw_ahead_too, *draw_ready, *draw_part;
extern const std::uint8_t* drivers; // table made by link_drivers
extern std::uint32_t entry;
}
