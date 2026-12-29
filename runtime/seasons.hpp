#pragma once
#include <cstdint>

class Files;
struct Registers;

// The year in which the game starts. The original always starts in 1997 and
// has the results of the two seasons before in SAVE/HISTORY.DAT. The launcher's
// editor can write another such file, for new games: they start in the year
// after its last season. The points of a race are such a file as well.
namespace seasons {
void start(Files& files);

// Not real interrupts: hints/f1 replaces the years in the game's code by these.
enum Call : std::uint32_t {
    of_new_games = 0x103, // eax: their first season
    new_game = 0x104,     // the same, and one starts now
    first = 0x105,        // eax: the first season of the running game
    oldest = 0x106,       // eax: the first one that there are results of
    name_last = 0x107,    // eax: a text that names the season before the first one
    save = 0x108,         // eax: the number of the game's own saved game, which is being written
    load = 0x109,         // the same, being read
    points = 0x10A,       // eax: four times the place, from 0, in a race; then its points
};
void call(std::uint32_t number, Registers& registers);
}
