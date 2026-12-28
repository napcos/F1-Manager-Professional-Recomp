#include "dos.hpp"
#include "files.hpp"
#include "guest.hpp"
#include "input.hpp"
#include "interrupts.hpp"
#include "memory.hpp"
#include "sound.hpp"
#include "video.hpp"

#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>

extern "C" void guest_crt_start();
extern "C" std::uint8_t guest_data[];
extern "C" std::uint8_t stack_start;

namespace {
template <class T>
void set(std::uint32_t offset, T value) {
    std::memcpy(guest_data + offset, &value, sizeof value);
}

// What the Watcom startup code finds out from DOS before it runs any C code.
void prepare_c_runtime(const std::string& arguments) {
    static char command_line[128], program[] = "C:\\F1.EXE", environment[] = "\0";
    std::snprintf(command_line, sizeof command_line, "%s", arguments.c_str());
    const auto top = guest_address(&stack_start);
    set(0x11bec, top); // stack pointer on entry
    set(0x11bf0, top); // end of the program; the heap grows through DPMI
    set(0x11bf4, guest_address(command_line));
    set(0x11bf8, guest_address(program));
    set(0x11c00, top);
    set(0x11c04, top);
    set(0x11c1e, std::uint8_t{1}); // DOS/4G
    set(0x11c1f, std::uint8_t{0});
    set(0x11c21, guest_address(environment));
    set(0x11c27, std::uint8_t{6}); // DOS 6.22
    set(0x11c28, std::uint8_t{22});
}
}

int main(int argc, char** argv) {
    // Saved games and other files the game writes go next to this program, and
    // an ISO there is used when none is given.
    const auto folder = std::filesystem::absolute(argv[0]).parent_path();
    bool trace = false;
    std::string iso, arguments, screenshot, recording;
    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--trace")) trace = true;
        else if (!std::strcmp(argv[i], "--screenshot") && i + 1 < argc) screenshot = argv[++i];
        else if (!std::strcmp(argv[i], "--record") && i + 1 < argc) recording = argv[++i];
        else if (iso.empty()) iso = argv[i];
        else arguments += (arguments.empty() ? "" : " ") + std::string(argv[i]);
    }
    if (iso.empty()) {
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error))
            if (entry.path().extension() == ".iso" || entry.path().extension() == ".ISO") iso = entry.path().string();
    }
    if (iso.empty()) {
        std::fprintf(stderr, "Usage: f1 [--trace] [--screenshot file.bmp] [--record file.wav] <game.iso> [game options]\n");
        return 2;
    }
    try {
        Files files(iso, folder / "f1-data");
        memory::map_low();
        video::start(screenshot, trace);
        dos::start(files, trace);
        sound::start(files, recording);
        input::start();
        interrupts::start();
        prepare_c_runtime(arguments);
        GuestStack stack{guest_address(&stack_start)};
        guest_call(&stack, guest_address(reinterpret_cast<const void*>(&guest_crt_start)), 0, 0);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
