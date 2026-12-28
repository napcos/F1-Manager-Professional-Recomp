#pragma once
#include "guest.hpp"

// Mouse state, as the INT 33h driver reports it.
namespace input {
bool mouse_call(Registers& r); // false when not handled
void move_mouse(int x, int y, int width, int height); // position within a picture of this size
void press_button(unsigned button, bool down); // 0 left, 1 right
}
