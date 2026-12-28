#pragma once
#include <filesystem>

// Cheats for the office game. They change the game's own variables, in the
// places the game would write them itself.
namespace cheats {
// What stays in force until it is switched off.
struct Switches {
    bool instant_design = false;     // a design is finished as soon as it is ordered
    bool instant_production = false; // and so is a part
    bool endless_experience = false; // every design has all its experience points, however many are spent
    bool happy_drivers = false;      // motivation of the player's drivers
    bool happy_staff = false;        // motivation of the departments, happiness of the engineers
};

constexpr int most_money = 999'999'999; // the bank has no room for more digits

// Reads the switches from this file; change() writes them to it.
void start(const std::filesystem::path& file);
const Switches& switches();
bool change(const Switches& wanted);

// False before a team is chosen. Without a game the money is 0.
bool in_game();
int money();
void set_money(int amount);

// Does what the switches say, once.
void apply();
// Called from an interrupt source, very often; most calls do nothing.
void keep();
}
