#include "cheats.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
std::uint8_t guest_data[0x14e9f0]; // stands in for the data of the game
}

namespace {
void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "Failed: %s\n", what);
    std::exit(1);
}

std::int32_t& at(std::uint32_t address) { return *reinterpret_cast<std::int32_t*>(guest_data + (address - 0x180000)); }
std::int32_t& design(int number, std::uint32_t field) { return at(0x202c8c + static_cast<std::uint32_t>(number) * 0x94 + field); }
std::int32_t& part(int number, std::uint32_t field) { return at(0x22d26c + static_cast<std::uint32_t>(number) * 0x7c + field); }
std::int32_t& driver(int number, std::uint32_t field) { return at(0x224d4c + static_cast<std::uint32_t>(number) * 0x238 + field); }
}

int main() {
    const auto file = std::filesystem::temp_directory_path() / "f1-cheats-test" / "trucchi.txt";
    std::filesystem::remove_all(file.parent_path());
    cheats::start(file);

    check(!cheats::in_game(), "no game before a team is chosen");
    cheats::set_money(5);
    check(at(0x21ee30) == 0, "no money without a game");

    // The second player, who has team 3, has the first turn.
    at(0x1aba7c) = 1;
    at(0x1b4970) = 2;
    at(0x298430) = 3;
    check(cheats::in_game(), "a game");
    cheats::set_money(1'234'567);
    check(cheats::money() == 1'234'567 && at(0x21ee30 + 3 * 0x4bc) == 1'234'567, "exact amount of money");

    design(1, 0) = 14, design(1, 0x08) = 1, design(1, 0x84) = 40, design(1, 0x88) = 30;
    design(2, 0) = 15, design(2, 0x0c) = 1;
    design(4, 0x84) = 7; // after the end of the list
    at(0x2825f0) = 2;
    part(1, 0) = 1, part(1, 0x0c) = 19; // in the shop
    part(2, 0) = 14, part(2, 0x0c) = 17, part(2, 0x08) = 1;
    at(0x283dd8) = 2;
    driver(5, 0x5c) = 3, driver(5, 0xc0) = 20;
    driver(6, 0x5c) = 4, driver(6, 0xc0) = 20;

    cheats::apply();
    check(design(2, 0x08) == 0 && part(2, 0x0c) == 17 && driver(5, 0xc0) == 20, "nothing happens with everything off");

    check(cheats::change({true, true, true, true, true}), "settings are written");
    check(design(2, 0x08) == 1 && design(2, 0x0c) == 0 && at(0x2825f0) == 0, "designs are finished");
    check(part(2, 0x0c) == 14 && part(2, 0x08) == 0 && at(0x283dd8) == 0, "parts are finished");
    check(part(1, 0x0c) == 19, "parts in the shop stay there");
    check(design(1, 0x84) == 160 && design(1, 0x88) == 0 && design(2, 0x84) == 160, "all experience");
    check(design(4, 0x84) == 7, "the list ends at an empty record");
    check(driver(5, 0xc0) == 100 && driver(6, 0xc0) == 20, "only the player's drivers");
    check(at(0x21f0d0 + 3 * 0x4bc + 4 * 0x48) == 100 && at(0x21f0d4 + 3 * 0x4bc) == 100 && at(0x21f0d8 + 3 * 0x4bc) == 0, "staff");

    design(1, 0x88) = 160;
    cheats::apply();
    check(design(1, 0x88) == 0, "experience comes back when it is all used");
    design(1, 0x88) = 160;
    at(0x2bf0c8) = 1;
    cheats::apply();
    check(design(1, 0x88) == 160, "the chief designer's finished designs are left alone");

    at(0x2bf0c8) = 0;

    // Parts are finished far into the list, but not when it is nearly full:
    // the game would write past its end.
    for (int i = 1; i <= 800; ++i) part(i, 0) = 1;
    part(800, 0x0c) = 17;
    cheats::apply();
    check(part(800, 0x0c) == 14, "a long list of parts");
    for (int i = 1; i <= 900; ++i) part(i, 0) = 1;
    part(900, 0x0c) = 17;
    for (int i = 1; i <= 350; ++i) design(i, 0) = 14;
    design(350, 0x08) = 0;
    cheats::apply();
    check(part(900, 0x0c) == 17 && design(350, 0x08) == 0 && design(350, 0x84) == 0, "lists that are nearly full are left alone");

    cheats::start(file);
    check(cheats::switches().instant_design && cheats::switches().happy_staff, "settings are read back");
    std::filesystem::remove_all(file.parent_path());
}
