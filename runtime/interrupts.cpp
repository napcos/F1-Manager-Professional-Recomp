#include "interrupts.hpp"
#include "state.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

extern "C" {
void SR_CheckTimer();
void interrupt_check_idle();     // returns at once
void interrupt_check_pending();  // calls next_interrupt and the handlers
void guest_default_interrupt();
extern std::atomic<void (*)()> interrupt_check;
std::uint32_t X86_InterruptFlag = 1;
}

std::atomic<void (*)()> interrupt_check{interrupt_check_idle};

namespace {
using Clock = std::chrono::steady_clock;
constexpr double pit_frequency = 1193181.8;
constexpr unsigned timer_vector = 8;

std::uint32_t vectors[256], real_vectors[256];
std::uint32_t divisor = 65536;
unsigned latch_byte = 0, write_byte = 0, written = 0;
std::uint32_t latched = 0;
Clock::time_point next_tick;
bool servicing = false;
GuestStack* current_stack = nullptr;
std::vector<bool (*)(interrupts::Call&)> sources;
void (*work_before)() = [] {};

Clock::duration period() {
    return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(divisor / pit_frequency));
}

bool timer_due() {
    const auto now = Clock::now();
    if (now < next_tick) return false;
    // After a long pause, catch up on a little of it instead of all of it.
    next_tick = std::max(next_tick + period(), now - 4 * period());
    return true;
}
}

// Returns the handler to run now, or null. The check that calls this repeats
// it with finished set after each handler.
extern "C" const interrupts::Call* next_interrupt(std::uint32_t finished, GuestStack* stack) noexcept {
    static interrupts::Call call;
    if (finished) {
        servicing = false;
        X86_InterruptFlag = 1;
    }
    if (servicing || !X86_InterruptFlag) return nullptr;
    current_stack = stack;
    work_before();
    call = {};
    if (timer_due()) call.target = vectors[timer_vector];
    else if (std::none_of(sources.begin(), sources.end(), [](auto source) { return source(call); })) return nullptr;
    stack->esp -= call.far_return * 4; // room for the code segment
    servicing = true;
    X86_InterruptFlag = 0;
    return &call;
}

void interrupts::before_each(void (*work)()) { work_before = work; }
void interrupts::add_source(bool (*source)(Call&)) { sources.push_back(source); }

void interrupts::start() {
    for (auto& v : vectors) v = guest_address(reinterpret_cast<const void*>(&guest_default_interrupt));
    next_tick = Clock::now() + period();
    // Converted code only looks at one pointer. This thread redirects it from
    // time to time, so that the clock is not read on every backward jump.
#ifdef _WIN32
    timeBeginPeriod(1); // sleeps last 16 ms otherwise
#endif
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            interrupt_check = interrupt_check_pending;
        }
    }).detach();
}

std::uint32_t interrupts::vector(unsigned number) { return vectors[number & 255]; }
void interrupts::set_vector(unsigned number, std::uint32_t handler) { vectors[number & 255] = handler; }
std::uint32_t interrupts::real_vector(unsigned number) { return real_vectors[number & 255]; }
void interrupts::set_real_vector(unsigned number, std::uint32_t handler) { real_vectors[number & 255] = handler; }

GuestStack& interrupts::stack() { return *current_stack; }

void interrupts::state(State& state) {
    state.values(vectors, real_vectors, divisor, latch_byte, write_byte, written, latched);
    if (state.loading()) next_tick = Clock::now() + period();
}

bool interrupts::read_port(std::uint32_t port, std::uint32_t& value) {
    if (port == 0x21 || port == 0xa1) {
        value = 0;
        return true;
    }
    if (port != 0x40) return false;
    if (latch_byte == 0) {
        const auto left = std::chrono::duration<double>(next_tick - Clock::now()).count() * pit_frequency;
        latched = static_cast<std::uint32_t>(std::clamp(left, 0.0, divisor - 1.0));
    }
    value = latched >> (latch_byte * 8) & 0xff;
    latch_byte ^= 1;
    return true;
}

bool interrupts::write_port(std::uint32_t port, std::uint32_t value) {
    switch (port) {
    case 0x20: case 0x21: case 0xa0: case 0xa1:
        return true;
    case 0x43:
        latch_byte = write_byte = 0;
        return (value & 0xc0) == 0; // only counter 0 exists
    case 0x40:
        written = write_byte ? written | (value & 0xff) << 8 : value & 0xff;
        write_byte ^= 1;
        if (!write_byte) {
            divisor = written ? written : 65536;
            next_tick = Clock::now() + period();
        }
        return true;
    }
    return false;
}
