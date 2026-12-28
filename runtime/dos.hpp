#pragma once
class Files;

// Answers the DOS, DPMI and BIOS interrupts the game issues.
namespace dos {
void start(Files& files, bool trace);
}
