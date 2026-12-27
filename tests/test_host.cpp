#include "recomp/host.hpp"
#include <cstdint>
#include <iostream>

int main() {
    static_assert(sizeof(std::uint32_t) == 4, "Expected 32-bit guest address storage");
    static_assert(sizeof(std::uintptr_t) == 8, "Expected 64-bit native pointer storage");
    std::cout << "Host: " << recomp::host_architecture << "\n"
              << "Native pointer width: " << recomp::host_pointer_bits << " bits\n"
              << "Guest address storage: " << sizeof(std::uint32_t)*8 << " bits\n";
    return recomp::host_pointer_bits == 64 ? 0 : 1;
}
