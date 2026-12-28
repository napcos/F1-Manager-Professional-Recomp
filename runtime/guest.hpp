#pragma once
#include <cstdint>

// Converted code keeps 32-bit pointers, so everything it touches must live
// below 4 GiB. The executable is linked at a low fixed address for this.
struct GuestStack {
    std::uint32_t esp;
};

extern "C" std::uint32_t guest_call(GuestStack* stack, std::uint32_t target,
                                    std::uint32_t eax, std::uint32_t edx);

inline std::uint32_t guest_address(const void* p) {
    return static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(p));
}

template <class T = std::uint8_t>
T* guest_pointer(std::uint32_t address) {
    return reinterpret_cast<T*>(static_cast<std::uintptr_t>(address));
}

// Registers as x86_int saves them on the guest stack.
struct Registers {
    std::uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax, flags;

    void carry(bool set) { flags = set ? flags | 1u : flags & ~1u; }
};

inline std::uint8_t low(std::uint32_t r) { return static_cast<std::uint8_t>(r); }
inline std::uint8_t high(std::uint32_t r) { return static_cast<std::uint8_t>(r >> 8); }
inline std::uint16_t word(std::uint32_t r) { return static_cast<std::uint16_t>(r); }
inline void set_word(std::uint32_t& r, std::uint32_t value) { r = (r & 0xffff0000u) | (value & 0xffffu); }
