#include "crash.hpp"

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <initializer_list>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
extern "C" IMAGE_DOS_HEADER __ImageBase;
#else
#include <csignal>
#include <sys/uio.h>
#include <ucontext.h>
#include <unistd.h>
#endif

namespace {
struct State {
    std::uint64_t at, address;
    std::uint64_t ax, bx, cx, dx, si, di, bp, stack; // the game's stack pointer is r11
};

// The stack pointer itself may be what is wrong.
bool read(std::uint64_t address, void* to, std::size_t size) {
#ifdef _WIN32
    SIZE_T done = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), to, size, &done) && done == size;
#else
    const iovec here{to, size}, there{reinterpret_cast<void*>(address), size};
    return process_vm_readv(getpid(), &here, 1, &there, 1, 0) == static_cast<ssize_t>(size);
#endif
}

void write(const char* what, const State& s) {
    std::fprintf(stderr, "F1 Manager Professional " F1_VERSION " failed: %s at %" PRIx64 ", address %" PRIx64 "\n", what, s.at, s.address);
    std::fprintf(stderr, "eax=%08" PRIx64 " ebx=%08" PRIx64 " ecx=%08" PRIx64 " edx=%08" PRIx64 " esi=%08" PRIx64 " edi=%08" PRIx64 " ebp=%08" PRIx64 " esp=%08" PRIx64 "\n",
                 s.ax, s.bx, s.cx, s.dx, s.si, s.di, s.bp, s.stack);
    for (unsigned line = 0; line < 16; ++line) {
        std::uint32_t words[8];
        const auto from = (s.stack & 0xffffffffu) + line * sizeof words;
        if (!read(from, words, sizeof words)) break;
        std::fprintf(stderr, "%08" PRIx64 ":", from);
        for (const auto word : words) std::fprintf(stderr, " %08" PRIx32, word);
        std::fputc('\n', stderr);
    }
    std::fflush(stderr);
}

#ifdef _WIN32
// Converted code has no unwind data, so Windows may not find a handler that
// is called last. This one is called first, and must leave alone what graphics
// drivers raise and handle themselves.
LONG CALLBACK handle(EXCEPTION_POINTERS* exception) {
    const auto& record = *exception->ExceptionRecord;
    const auto code = record.ExceptionCode;
    const bool access = code == EXCEPTION_ACCESS_VIOLATION;
    if (!access && code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_PRIV_INSTRUCTION) return EXCEPTION_CONTINUE_SEARCH;
    const auto& c = *exception->ContextRecord;
    const auto base = reinterpret_cast<std::uint64_t>(&__ImageBase);
    const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + static_cast<std::uint64_t>(__ImageBase.e_lfanew));
    if (c.Rip < base || c.Rip - base >= headers->OptionalHeader.SizeOfImage) return EXCEPTION_CONTINUE_SEARCH;
    static LONG reported = 0;
    if (InterlockedExchange(&reported, 1)) return EXCEPTION_CONTINUE_SEARCH;
    write(access ? "bad memory access" : "bad instruction",
          {c.Rip, access ? record.ExceptionInformation[1] : 0, c.Rax, c.Rbx, c.Rcx, c.Rdx, c.Rsi, c.Rdi, c.Rbp, c.R11});
    return EXCEPTION_CONTINUE_SEARCH;
}
#else
void handle(int number, siginfo_t* info, void* context) {
    const auto& r = static_cast<ucontext_t*>(context)->uc_mcontext.gregs;
    const auto value = [&](int which) { return static_cast<std::uint64_t>(r[which]); };
    write(number == SIGILL ? "bad instruction" : "bad memory access",
          {value(REG_RIP), reinterpret_cast<std::uint64_t>(info->si_addr), value(REG_RAX), value(REG_RBX), value(REG_RCX), value(REG_RDX),
           value(REG_RSI), value(REG_RDI), value(REG_RBP), value(REG_R11)});
    // The signal's default action is back: on return it fails again and ends the program.
}
#endif
}

void crash::report_failures() {
#ifdef _WIN32
    AddVectoredExceptionHandler(0, handle);
#else
    struct sigaction action {};
    action.sa_sigaction = handle;
    action.sa_flags = SA_SIGINFO | SA_RESETHAND;
    for (const int number : {SIGSEGV, SIGBUS, SIGILL}) sigaction(number, &action, nullptr);
#endif
}
