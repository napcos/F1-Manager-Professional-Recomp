#pragma once

// Guest binaries may use 32-bit addresses. The tools themselves must use the
// native x86-64 ABI, never i386, x32, or ARM64EC.
#if defined(_M_ARM64EC) || (!defined(__x86_64__) && !defined(_M_X64))
#error "Recomp requires an x86-64 compiler target"
#endif

static_assert(sizeof(void*) == 8, "Recomp requires 64-bit host pointers");
static_assert(sizeof(unsigned long long) == 8, "Recomp requires 64-bit integer support");

namespace recomp {
inline constexpr const char* host_architecture = "x86-64";
inline constexpr unsigned host_pointer_bits = sizeof(void*) * 8;
}
