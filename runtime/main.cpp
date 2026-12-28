#include "dos.hpp"
#include "files.hpp"
#include "game.hpp"
#include "guest.hpp"
#include "input.hpp"
#include "interrupts.hpp"
#include "memory.hpp"
#include "menu.hpp"
#include "snapshot.hpp"
#include "sound.hpp"
#include "video.hpp"
#include "window.hpp"

#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
template <class T>
void set(std::uint32_t offset, T value) {
    std::memcpy(game::data + offset, &value, sizeof value);
}

// What the Watcom startup code finds out from DOS before it runs any C code.
void prepare_c_runtime(const std::string& arguments) {
    // In the game's memory, because the game keeps pointers to them.
    const auto text = [](const std::string& s) {
        const auto address = memory::allocate_low(static_cast<std::uint32_t>(s.size()) + 2); // the environment ends with two zeros
        std::memcpy(guest_pointer(address), s.c_str(), s.size() + 1);
        return address;
    };
    const auto command_line = text(arguments), program = text("C:\\F1.EXE"), environment = text("");
    const auto top = guest_address(game::stack);
    set(0x11bec, top); // stack pointer on entry
    set(0x11bf0, top); // end of the program; the heap grows through DPMI
    set(0x11bf4, command_line);
    set(0x11bf8, program);
    set(0x11c00, top);
    set(0x11c04, top);
    set(0x11c1e, std::uint8_t{1}); // DOS/4G
    set(0x11c1f, std::uint8_t{0});
    set(0x11c21, environment);
    set(0x11c27, std::uint8_t{6}); // DOS 6.22
    set(0x11c28, std::uint8_t{22});
}

std::filesystem::path program_path() {
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
#else
    return std::filesystem::read_symlink("/proc/self/exe");
#endif
}
}

int main(int argc, char** argv) {
    const auto program = program_path();
    bool trace = false;
    std::string arguments, screenshot, recording;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--trace")) trace = true;
        else if (!std::strcmp(argv[i], "--screenshot") && i + 1 < argc) screenshot = argv[++i];
        else if (!std::strcmp(argv[i], "--record") && i + 1 < argc) recording = argv[++i];
        else if (!std::strcmp(argv[i], "--no-vulkan")) window::use_vulkan(window::Vulkan::off);
        else if (!std::strcmp(argv[i], "--slow-vulkan")) window::use_vulkan(window::Vulkan::slow);
        else arguments += (arguments.empty() ? "" : " ") + std::string(argv[i]);
    }
    try {
        memory::map_low();
        {
            std::ifstream self(program, std::ios::binary);
            game::load(self);
        }
        // Saved games and other files the game writes go next to the program.
        const auto data = program.parent_path() / "f1-data";
        Files files(program, data);
        snapshot::start(files);
        window::use_scenery(program.parent_path() / "f1-hd.dat", data / "sfondi");
        video::start(screenshot, trace);
        menu::start(data / "menu");
        dos::start(files, trace);
        sound::start(files, recording);
        input::start();
        interrupts::start();
        prepare_c_runtime(arguments);
        GuestStack stack{guest_address(game::stack)};
        guest_call(&stack, game::entry, 0, 0);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
