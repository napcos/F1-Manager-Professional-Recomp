#pragma once
#include "guest.hpp"

class State;

// The mouse, as the INT 33h driver reports it, and the keyboard controller.
namespace input {
bool mouse_call(Registers& r); // false when not handled
void move_mouse(int x, int y, int width, int height); // position within a picture of this size
void press_button(unsigned button, bool down); // 0 left, 1 right
void press_key(unsigned scan_code, bool extended, bool down);
bool read_port(std::uint32_t port, std::uint32_t& value);
bool write_port(std::uint32_t port);
void start();
void release_all(); // as if every key and button were let go
void state(State& state);
}
