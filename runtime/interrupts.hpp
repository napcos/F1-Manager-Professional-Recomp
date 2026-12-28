#pragma once
#include "guest.hpp"

class State;

// Interrupt vectors, the timer chip that raises IRQ 0 and the interrupt
// controller. Handlers run when converted code reaches SR_CheckTimer.
namespace interrupts {
struct Call {
    std::uint32_t target, eax, ebx, ecx, edx, esi, edi;
    std::uint32_t far_return; // 1 when the handler ends with a far return
};

void start();
// Asked for work after the timer; returns true when it filled in a call.
void add_source(bool (*source)(Call&));
// Called whenever a handler could run, also between two in a row.
void before_each(void (*work)());
std::uint32_t vector(unsigned number); // protected mode
void set_vector(unsigned number, std::uint32_t handler);
std::uint32_t real_vector(unsigned number); // segment << 16 | offset
void set_real_vector(unsigned number, std::uint32_t handler);
GuestStack& stack(); // for sources: the game's registers are on top
void state(State& state);
bool read_port(std::uint32_t port, std::uint32_t& value);
bool write_port(std::uint32_t port, std::uint32_t value);
}
