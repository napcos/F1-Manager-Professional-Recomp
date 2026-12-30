#include "crash.hpp"
#include "dos.hpp"
#include "files.hpp"
#include "films.hpp"
#include "game.hpp"
#include "guest.hpp"
#include "input.hpp"
#include "interrupts.hpp"
#include "memory.hpp"
#include "menu.hpp"
#include "new_editor.hpp"
#include "scene.hpp"
#include "seasons.hpp"
#include "snapshot.hpp"
#include "sound.hpp"
#include "sprites.hpp"
#include "video.hpp"
#include "window.hpp"

#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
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
    std::memcpy(game::c_runtime + offset, &value, sizeof value);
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
    set(0x00, top); // stack pointer on entry
    set(0x04, top); // end of the program; the heap grows through DPMI
    set(0x08, command_line);
    set(0x0c, program);
    set(0x14, top);
    set(0x18, top);
    set(0x32, std::uint8_t{1}); // DOS/4G
    set(0x33, std::uint8_t{0});
    set(0x35, environment);
    set(0x3b, std::uint8_t{6}); // DOS 6.22
    set(0x3c, std::uint8_t{22});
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
    crash::report_failures();
    const auto program = program_path();
    bool trace = false, only_shaders = false;
    std::string arguments, screenshot, recording;
    menu::Wanted wanted;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--trace")) trace = true;
        else if (!std::strcmp(argv[i], "--screenshot") && i + 1 < argc) screenshot = argv[++i];
        else if (!std::strcmp(argv[i], "--record") && i + 1 < argc) recording = argv[++i];
        else if (!std::strcmp(argv[i], "--no-vulkan")) window::use_vulkan(window::Vulkan::off);
        else if (!std::strcmp(argv[i], "--slow-vulkan")) window::use_vulkan(window::Vulkan::slow);
        else if (!std::strcmp(argv[i], "--prepare-shaders")) only_shaders = true;
        else if (!std::strcmp(argv[i], "--full-screen")) wanted.fullscreen = true;
        else if (!std::strcmp(argv[i], "--window")) wanted.fullscreen = false;
        else if (!std::strcmp(argv[i], "--shape=wide")) wanted.shape = window::Shape::wide;
        else if (!std::strcmp(argv[i], "--shape=original")) wanted.shape = window::Shape::original;
        else if (!std::strcmp(argv[i], "--shape=stretched")) wanted.shape = window::Shape::stretched;
        else if (!std::strcmp(argv[i], "--filter=hd")) wanted.filter = window::Filter::hd;
        else if (!std::strcmp(argv[i], "--filter=soft")) wanted.filter = window::Filter::smooth;
        else if (!std::strcmp(argv[i], "--filter=none")) wanted.filter = window::Filter::none;
        else arguments += (arguments.empty() ? "" : " ") + std::string(argv[i]);
    }
    // Saved games and other files the game writes go next to the program.
    const auto data = program.parent_path() / "f1-data";
    window::keep_shaders(data / "shaders.bin");
    window::use_enlargers(std::filesystem::absolute(program).parent_path() / "upscaling");
    // For the launcher, after it installed the game.
    if (only_shaders) return window::prepare_shaders() ? 0 : 3;
    try {
        memory::map_low();
        {
            std::ifstream self(program, std::ios::binary);
            game::load(self);
        }
        Files files(program, data);
        sprites::start(std::make_shared<SpriteArt>(program.parent_path() / "f1-hd.dat", data / "immagini"));
        scene::start(files);
        snapshot::start(files);
        window::use_scenery(program.parent_path() / "f1-hd.dat", data / "sfondi");
        films::start(program.parent_path() / "f1-film.dat");
        video::start(screenshot, trace);
        menu::start(data / "menu", wanted);
        dos::start(files, trace);
        new_editor::start(program, data);
        seasons::start(files);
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
