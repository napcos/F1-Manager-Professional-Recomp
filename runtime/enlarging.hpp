#pragma once
#include <string>

// What the settings and the graphics card's part say to each other about
// enlarging the 3D view, see enlarger.hpp.
namespace enlarging {
enum class Kind { none, dlss, fsr };
enum class State {
    no_card,       // neither is for this one
    other_system,  // there is none for this system
    not_built,     // the program was built without it
    not_installed, // its files are missing
    ready,
    failed,        // the driver or the card refused it
};
struct Found {
    Kind kind = Kind::none;
    State state = State::no_card;
    std::string name{}; // with its version, once it runs
    std::string why{};  // it failed
    State dlss = State::no_card; // when FSR takes its place, what it lacks
};
constexpr int modes = 5; // quality, balanced, performance, ultra performance, native
struct Wanted {
    bool on = false;
    int mode = 0;
    bool operator==(const Wanted& o) const { return on == o.on && mode == o.mode; }
};
}
