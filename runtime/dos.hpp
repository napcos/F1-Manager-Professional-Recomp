#pragma once
class Files;
class State;

// Answers the DOS, DPMI and BIOS interrupts the game issues.
namespace dos {
void start(Files& files, bool trace);
void state(State& state);
}
