#include "game_memory.hpp"
#include "guest.hpp"

#include <fstream>
#include <iostream>
#include <iterator>

// The runtime's answers to INT and ports, which the fixture does not use.
extern "C" {
void X86_InterruptProcedure() {}
void X86_InPortProcedure() {}
void X86_OutPortProcedure() {}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream in(argv[1], std::ios::binary);
    const auto image = recomp::GameImage::read({std::istreambuf_iterator<char>(in), {}});
    game::place(image);
    GuestStack stack{image.symbol("stack_start")};
    const auto top = stack.esp;
    const auto result = guest_call(&stack, image.symbol("fixture_entry"), 0, 0);
    if (result != 29 * 3 + 21 || stack.esp != top) {
        std::cerr << "Got " << result << ", stack moved by " << static_cast<std::int32_t>(stack.esp - top) << "\n";
        return 1;
    }
}
