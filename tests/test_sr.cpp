#include "guest.hpp"
#include <iostream>

extern "C" void fixture_entry();
extern "C" std::uint8_t stack_start;

int main() {
    GuestStack stack{guest_address(&stack_start)};
    const auto top = stack.esp;
    const auto result = guest_call(&stack, guest_address(reinterpret_cast<const void*>(&fixture_entry)), 0, 0);
    if (result != 29 * 3 + 15 || stack.esp != top) {
        std::cerr << "Got " << result << ", stack moved by " << static_cast<std::int32_t>(stack.esp - top) << "\n";
        return 1;
    }
}
