#include "input.hpp"

#include "interrupts.hpp"
#include "state.hpp"

#include <algorithm>
#include <deque>
#include <set>
#include <utility>

namespace {
struct Presses {
    std::uint32_t count = 0;
    int x = 0, y = 0;
};
int x = 0, y = 0, left = 0, top = 0, right = 639, bottom = 199, moved_x = 0, moved_y = 0;
unsigned buttons = 0;
Presses pressed[2], released[2];
std::uint32_t handler = 0, wanted_events = 0, events = 0;
std::deque<std::uint8_t> keys; // bytes the keyboard has sent
std::uint8_t key = 0;
std::set<std::pair<unsigned, bool>> held; // scan code, extended

// The game's own routine, called with the events that happened since.
bool next_event(interrupts::Call& call) {
    const auto happened = events & wanted_events;
    events = 0;
    if (!happened || !handler) return false;
    call.target = handler;
    call.eax = happened;
    call.ebx = buttons;
    call.ecx = static_cast<std::uint32_t>(x);
    call.edx = static_cast<std::uint32_t>(y);
    call.esi = static_cast<std::uint32_t>(moved_x);
    call.edi = static_cast<std::uint32_t>(moved_y);
    call.far_return = 1;
    return true;
}

void place(int new_x, int new_y) {
    x = std::clamp(new_x, left, right);
    y = std::clamp(new_y, top, bottom);
}

constexpr unsigned keyboard_vector = 9;
bool next_key(interrupts::Call& call) {
    if (keys.empty()) return false;
    key = keys.front();
    keys.pop_front();
    call.target = interrupts::vector(keyboard_vector);
    return true;
}

int coordinate(std::uint32_t r) { return static_cast<std::int16_t>(word(r)); }

void report(Registers& r, Presses& p) {
    set_word(r.eax, buttons);
    set_word(r.ebx, p.count);
    set_word(r.ecx, static_cast<std::uint32_t>(p.x));
    set_word(r.edx, static_cast<std::uint32_t>(p.y));
    p.count = 0;
}
}

void input::start() {
    interrupts::add_source(next_key);
    interrupts::add_source(next_event);
}

void input::press_key(unsigned scan_code, bool extended, bool down) {
    if (down) held.insert({scan_code, extended});
    else if (!held.erase({scan_code, extended})) return; // its press went to the menu
    if (extended) keys.push_back(0xe0);
    keys.push_back(static_cast<std::uint8_t>(scan_code | (down ? 0 : 0x80)));
}

void input::release_all() {
    for (const auto& [scan_code, extended] : std::set(held)) press_key(scan_code, extended, false);
    for (const unsigned button : {0u, 1u}) press_button(button, false);
}

void input::state(State& state) {
    state.values(x, y, left, top, right, bottom, moved_x, moved_y, buttons, pressed, released, handler, wanted_events, events, key);
    std::string waiting(keys.begin(), keys.end());
    state.text(waiting);
    keys.assign(waiting.begin(), waiting.end());
}

bool input::read_port(std::uint32_t port, std::uint32_t& value) {
    if (port == 0x60) value = key;
    else if (port == 0x61 || port == 0x64) value = 0;
    else return false;
    return true;
}

bool input::write_port(std::uint32_t port) { return port == 0x60 || port == 0x61 || port == 0x64; }

void input::move_mouse(int new_x, int new_y, int width, int height) {
    // The range the game asked for covers the whole picture.
    new_x = left + new_x * (right - left) / std::max(width - 1, 1);
    new_y = top + new_y * (bottom - top) / std::max(height - 1, 1);
    if (new_x == x && new_y == y) return;
    moved_x += new_x - x;
    moved_y += new_y - y;
    place(new_x, new_y);
    events |= 1;
}

void input::press_button(unsigned button, bool down) {
    if (button > 1 || (buttons >> button & 1) == static_cast<unsigned>(down)) return;
    buttons ^= 1u << button;
    auto& p = (down ? pressed : released)[button];
    ++p.count;
    p.x = x;
    p.y = y;
    events |= (down ? 2u : 4u) << button * 2;
}

bool input::mouse_call(Registers& r) {
    switch (word(r.eax)) {
    case 0x0000: // present, two buttons
        left = top = 0;
        right = 639;
        bottom = 199;
        place(320, 100);
        handler = 0;
        set_word(r.eax, 0xffff);
        set_word(r.ebx, 2);
        return true;
    case 0x0001: case 0x0002: // cursor on, off: the game draws its own
    case 0x000f: case 0x001a: // sensitivity
        return true;
    case 0x0003:
        set_word(r.ebx, buttons);
        set_word(r.ecx, static_cast<std::uint32_t>(x));
        set_word(r.edx, static_cast<std::uint32_t>(y));
        return true;
    case 0x0004:
        place(coordinate(r.ecx), coordinate(r.edx));
        return true;
    case 0x0005: case 0x0006:
        report(r, (word(r.eax) == 5 ? pressed : released)[r.ebx & 1]);
        return true;
    case 0x0007:
        left = std::min(coordinate(r.ecx), coordinate(r.edx));
        right = std::max(coordinate(r.ecx), coordinate(r.edx));
        place(x, y);
        return true;
    case 0x0008:
        top = std::min(coordinate(r.ecx), coordinate(r.edx));
        bottom = std::max(coordinate(r.ecx), coordinate(r.edx));
        place(x, y);
        return true;
    case 0x000b:
        set_word(r.ecx, static_cast<std::uint32_t>(moved_x));
        set_word(r.edx, static_cast<std::uint32_t>(moved_y));
        moved_x = moved_y = 0;
        return true;
    case 0x000c:
        wanted_events = word(r.ecx);
        handler = r.edx;
        return true;
    }
    return false;
}
