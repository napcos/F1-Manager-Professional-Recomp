#pragma once
#include <cstddef>

namespace recomp {
// The results of the seasons before the game starts: one record for each, in
// order, which begins with the year. The editor writes them and the runtime
// takes the first year of the game from them.
struct History {
    static constexpr std::size_t season = 0x3348;
    static constexpr int first_year = 1900, last_year = 2198;
    // In f1-data, or on the disc.
    static constexpr const char* of_this_game = "/SAVE/HISTORY.DAT";
    static constexpr const char* for_new_games = "/STORICO/HISTORY.DAT";
};

// What a race gives to the first ten drivers, as 32-bit numbers. The disc has
// no such file: without one it is what the game itself gives.
struct Points {
    static constexpr int places = 10, most = 99;
    static constexpr int original[places] = {10, 6, 4, 3, 2, 1};
    static constexpr const char* of_this_game = "/SAVE/PUNTI.DAT";
    static constexpr const char* for_new_games = "/STORICO/PUNTI.DAT";
};
}
