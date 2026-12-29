#include "game_memory.hpp"
#include "entries.hpp"
#include "guest.hpp"

#include <cstring>
#include <stdexcept>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#endif

using recomp::GameImage;

extern "C" {
extern std::uint8_t guest_space[], guest_space_end[]; // in entry.asm
extern std::uint32_t guest_int_number, X86_InterruptFlag;
void SR_CheckTimer();
void x86_int();
void x86_in_al_imm();
void x86_in_ax_imm();
void x86_in_eax_imm();
void x86_in_al_dx();
void x86_in_ax_dx();
void x86_in_eax_dx();
void x86_out_imm_al();
void x86_out_imm_ax();
void x86_out_imm_eax();
void x86_out_dx_al();
void x86_out_dx_ax();
void x86_out_dx_eax();
}

namespace {
// What converted code may refer to.
std::uint32_t runtime_address(const std::string& name) {
    static const struct {
        const char* name;
        const void* address;
    } known[] = {
        {"SR_CheckTimer", reinterpret_cast<const void*>(&SR_CheckTimer)},
        {"guest_int_number", &guest_int_number},
        {"X86_InterruptFlag", &X86_InterruptFlag},
#define FUNCTION(name) {#name, reinterpret_cast<const void*>(&name)}
        FUNCTION(x86_int), FUNCTION(x86_in_al_imm), FUNCTION(x86_in_ax_imm), FUNCTION(x86_in_eax_imm), FUNCTION(x86_in_al_dx), FUNCTION(x86_in_ax_dx),
        FUNCTION(x86_in_eax_dx), FUNCTION(x86_out_imm_al), FUNCTION(x86_out_imm_ax), FUNCTION(x86_out_imm_eax), FUNCTION(x86_out_dx_al),
        FUNCTION(x86_out_dx_ax), FUNCTION(x86_out_dx_eax),
#undef FUNCTION
    };
    for (const auto& one : known)
        if (name == one.name) return guest_address(one.address);
    throw std::runtime_error("The converted game needs " + name + ", which this version of the program does not have");
}

// The game keeps variables among its code, so that has to stay writable.
void make_executable() {
    constexpr std::size_t size = GameImage::end - GameImage::start;
    auto* const start = guest_pointer<void>(GameImage::start);
#ifdef _WIN32
    DWORD before;
    const bool done = VirtualProtect(start, size, PAGE_EXECUTE_READWRITE, &before);
#else
    const bool done = mprotect(start, size, PROT_READ | PROT_WRITE | PROT_EXEC) == 0;
#endif
    if (!done) throw std::runtime_error("The system does not allow to run converted code");
}
}

void game::place(const GameImage& image) {
    if (guest_address(guest_space) > GameImage::start || guest_address(guest_space_end) < GameImage::end + GameImage::arena_size)
        throw std::runtime_error("The program was linked without room for the game");
    for (const auto& segment : image.segments) std::memcpy(guest_pointer(segment.address), segment.bytes.data(), segment.bytes.size());
    std::vector<std::uint32_t> addresses;
    for (const auto& name : image.imports) addresses.push_back(runtime_address(name));
    for (const auto& r : image.references) {
        const auto value = addresses[r.import] + static_cast<std::uint32_t>(r.addend) - (r.relative ? r.place : 0);
        std::memcpy(guest_pointer(r.place), &value, sizeof value);
    }
    for (unsigned i = 0; entries::jumps && i < entries::count; ++i) {
        std::uint8_t jump[GameImage::entry_size] = {0xff, 0x25}; // jmp [the 8 bytes after this]
        const auto to = reinterpret_cast<std::uint64_t>(entries::function(i));
        std::memcpy(jump + 6, &to, sizeof to);
        std::memcpy(guest_pointer(entries::address(i)), jump, sizeof jump);
    }
    make_executable();
}
