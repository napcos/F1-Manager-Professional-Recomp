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
