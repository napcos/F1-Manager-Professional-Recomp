#include "divide.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <ucontext.h>
#endif

unsigned divide::length(const std::uint8_t* code) {
    const auto* at = code;
    // Operand size, address size, segment overrides and REX.
    while (*at == 0x66 || *at == 0x67 || *at == 0x2e || *at == 0x36 || *at == 0x3e || *at == 0x26 || *at == 0x64 || *at == 0x65) ++at;
    if ((*at & 0xf0) == 0x40) ++at;
    if (*at != 0xf6 && *at != 0xf7) return 0;
    const unsigned operand = at[1], mode = operand >> 6;
    if ((operand & 0x30) != 0x30) return 0; // the same opcodes hold TEST, NOT, NEG, MUL
    unsigned base = operand & 7;
    at += 2;
    if (mode != 3 && base == 4) base = *at++ & 7;
    if (mode == 1) at += 1;
    else if (mode == 2 || (mode == 0 && base == 5)) at += 4;
    return static_cast<unsigned>(at - code);
}

#ifdef _WIN32
namespace {
LONG CALLBACK handle(EXCEPTION_POINTERS* exception) {
    const auto code = exception->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != EXCEPTION_INT_OVERFLOW) return EXCEPTION_CONTINUE_SEARCH;
    auto& next = exception->ContextRecord->Rip;
    const auto skipped = divide::length(reinterpret_cast<const std::uint8_t*>(next));
    next += skipped;
    return skipped ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}
}

void divide::skip_failures(bool skip) {
    static void* installed = nullptr;
    if (skip && !installed) installed = AddVectoredExceptionHandler(1, handle);
    if (!skip && installed) {
        RemoveVectoredExceptionHandler(installed);
        installed = nullptr;
    }
}
#else
namespace {
void handle(int, siginfo_t*, void* context) {
    auto& next = static_cast<ucontext_t*>(context)->uc_mcontext.gregs[REG_RIP];
    const auto skipped = divide::length(reinterpret_cast<const std::uint8_t*>(next));
    next += skipped;
    if (!skipped) std::signal(SIGFPE, SIG_DFL); // fails again on return, and ends the program
}
}

void divide::skip_failures(bool skip) {
    struct sigaction action {};
    if (skip) {
        action.sa_sigaction = handle;
        action.sa_flags = SA_SIGINFO;
    } else {
        action.sa_handler = SIG_DFL;
    }
    sigaction(SIGFPE, &action, nullptr);
}
#endif
