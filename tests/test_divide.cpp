#include "divide.hpp"

#include <cstdio>
#include <initializer_list>
#include <limits>

namespace {
unsigned length(std::initializer_list<std::uint8_t> code) {
    std::uint8_t bytes[16] = {};
    unsigned i = 0;
    for (const auto b : code) bytes[i++] = b;
    return divide::length(bytes);
}
}

int main() {
    if (length({0xf7, 0xfb}) != 2) return 1;                                     // idiv ebx
    if (length({0x41, 0xf6, 0xf0}) != 3) return 2;                               // div r8b
    if (length({0x67, 0xf7, 0x7d, 0xfc}) != 4) return 3;                         // idiv dword [ebp-4]
    if (length({0x67, 0xf7, 0xb5, 0x50, 0xfe, 0xff, 0xff}) != 7) return 4;       // div dword [ebp-0x1b0]
    if (length({0xf7, 0x3c, 0x25, 1, 2, 3, 4}) != 7) return 5;                   // idiv dword [0x04030201]
    if (length({0xf7, 0x3d, 1, 2, 3, 4}) != 6) return 6;                         // idiv dword [rip+0x04030201]
    if (length({0x67, 0x41, 0xf7, 0x7b, 0x18}) != 5) return 7;                   // idiv dword [r11d+0x18]
    if (length({0x67, 0x41, 0xf7, 0x7c, 0x24, 0x18}) != 6) return 8;             // idiv dword [r12d+0x18]
    if (length({0xf7, 0xe3}) || length({0xf7, 0xc3}) || length({0x90})) return 9; // mul, test, nop

    divide::skip_failures(true);
    volatile int one = 1, zero = 0, least = std::numeric_limits<int>::min(), minus_one = -1, result = 0;
    result = one / zero;
    result = least / minus_one;
    std::printf("divide tests passed (%d)\n", result);
}
