#pragma once
#include <cstdint>

// The 3D library of the races divides without checking for zero. It expects
// the exception handler it installs to skip the failed division, which leaves
// the registers as they were.
namespace divide {
void skip_failures(bool skip);
// Length of a DIV or IDIV instruction, 0 for any other instruction.
unsigned length(const std::uint8_t* code);
}
