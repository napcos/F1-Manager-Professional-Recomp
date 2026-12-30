#include "dos.hpp"

#include "films.hpp"

#include "divide.hpp"
#include "drivers.hpp"
#include "files.hpp"
#include "guest.hpp"
#include "input.hpp"
#include "interrupts.hpp"
#include "memory.hpp"
#include "new_editor.hpp"
#include "scene.hpp"
#include "seasons.hpp"
#include "sound.hpp"
#include "state.hpp"
#include "video.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <thread>
#include <vector>

namespace {
Files* files = nullptr;
bool tracing = false;

[[noreturn]] void unsupported(unsigned number, const Registers& r) {
    std::fprintf(stderr, "Unsupported interrupt %02Xh: eax=%08X ebx=%08X ecx=%08X edx=%08X esi=%08X edi=%08X, called from %08X\n",
                 number, r.eax, r.ebx, r.ecx, r.edx, r.esi, r.edi, *(&r.flags + 1));
    std::exit(3);
}

void finish(Registers& r, int error, std::uint32_t value) {
    r.carry(error != 0);
    r.eax = error ? static_cast<std::uint32_t>(error) : value;
}

// Find first and find next. The search itself is kept here; its number goes in
// the part of the result block that DOS reserves for itself.
std::uint32_t transfer_area = 0;
struct Search {
    std::string folder;
    std::vector<std::string> names;
    std::size_t next = 0;
};
std::vector<Search> searches;

int find_file(const char* pattern) {
    auto* block = guest_pointer(transfer_area);
    std::uint32_t number;
    if (pattern) {
        const std::string path = pattern;
        number = static_cast<std::uint32_t>(searches.size());
        searches.push_back({path.substr(0, path.find_last_of("\\:") + 1), files->match(path), 0});
        std::memcpy(block, &number, 4);
    }
    std::memcpy(&number, block, 4);
    constexpr int no_more = 18;
    if (number >= searches.size()) return no_more;
    auto& search = searches[number];
    if (search.next == search.names.size()) return no_more;
    const auto& name = search.names[search.next++];
    const std::uint32_t size = files->size(search.folder + name), time = 0x24fb0000; // 27.7.1998
    block[21] = 0x20; // archive
    std::memcpy(block + 22, &time, 4);
    std::memcpy(block + 26, &size, 4);
    std::snprintf(reinterpret_cast<char*>(block + 30), 13, "%s", name.c_str());
    return 0;
}

void dos_call(Registers& r) {
    const auto name = [&] { return std::string(guest_pointer<char>(r.edx)); };
    const int handle = word(r.ebx);
    switch (high(r.eax)) {
    case 0x19: // current drive: C
        r.eax = (r.eax & ~0xffu) | 2;
        return;
    case 0x1a:
        transfer_area = r.edx;
        return;
    case 0x4e:
        return finish(r, find_file(guest_pointer<char>(r.edx)), 0);
    case 0x4f:
        return finish(r, find_file(nullptr), 0);
    case 0x25:
        return interrupts::set_vector(low(r.eax), r.edx);
    case 0x2a: {
        const auto now = std::time(nullptr);
        const auto* t = std::localtime(&now);
        set_word(r.ecx, static_cast<std::uint32_t>(t->tm_year + 1900));
        set_word(r.edx, static_cast<std::uint32_t>((t->tm_mon + 1) << 8 | t->tm_mday));
        r.eax = (r.eax & ~0xffu) | static_cast<std::uint32_t>(t->tm_wday);
        return;
    }
    case 0x2c: {
        const auto now = std::chrono::system_clock::now();
        const auto seconds = std::chrono::system_clock::to_time_t(now);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000;
        const auto* t = std::localtime(&seconds);
        set_word(r.ecx, static_cast<std::uint32_t>(t->tm_hour << 8 | t->tm_min));
        set_word(r.edx, static_cast<std::uint32_t>(t->tm_sec << 8) | static_cast<std::uint32_t>(ms / 10));
        return;
    }
    case 0x30: // version 6.22
        r.eax = 0x1606;
        r.ebx = r.ecx = 0;
        return;
    case 0x35:
        r.ebx = interrupts::vector(low(r.eax));
        return;
    case 0x0e: // select drive: they all have the same files
        r.eax = (r.eax & ~0xffu) | 5;
        return;
    case 0x3b:
        return finish(r, files->change_directory(name()), 0);
    case 0x47: {
        auto directory = files->directory();
        std::replace(directory.begin(), directory.end(), '/', '\\');
        std::memcpy(guest_pointer(r.esi), directory.c_str(), directory.size() + 1);
        return r.carry(false);
    }
    case 0x3c: {
        int created = 0;
        const int error = files->create(name(), created);
        return finish(r, error, static_cast<std::uint32_t>(created));
    }
    case 0x3d: {
        int opened = 0;
        const int error = files->open(name(), (low(r.eax) & 3) != 0, opened);
        if (tracing) std::fprintf(stderr, "open %s: %d\n", name().c_str(), error);
        if (!error) films::opened(name());
        if (!error) new_editor::opened(name());
        return finish(r, error, static_cast<std::uint32_t>(opened));
    }
    case 0x3e:
        return finish(r, handle < 5 ? 0 : files->close(handle), 0);
    case 0x3f: {
        std::uint32_t done = 0;
        const int error = handle < 5 ? 0 : files->read(handle, guest_pointer(r.edx), r.ecx, done);
        return finish(r, error, done);
    }
    case 0x40: {
        std::uint32_t done = r.ecx;
        if (handle == 1 || handle == 2) {
            std::fwrite(guest_pointer(r.edx), 1, r.ecx, handle == 1 ? stdout : stderr);
            return finish(r, 0, done);
        }
        const int error = files->write(handle, guest_pointer(r.edx), r.ecx, done);
        return finish(r, error, done);
    }
    case 0x41:
        return finish(r, files->remove(name()), 0);
    case 0x42: {
        std::uint32_t position = 0;
        const auto offset = static_cast<std::int32_t>(word(r.ecx) << 16 | word(r.edx));
        const int error = files->seek(handle, offset, low(r.eax), position);
        finish(r, error, position & 0xffff);
        if (!error) set_word(r.edx, position >> 16);
        return;
    }
    case 0x43: // attributes; the disc is reported as writable because writes are redirected
        if (low(r.eax) == 0) {
            const bool found = files->exists(name());
            finish(r, found ? 0 : 2, r.eax);
            if (found) set_word(r.ecx, 0x20);
            return;
        }
        return finish(r, 0, 0);
    case 0x44:
        if (low(r.eax) == 0) { // device information
            r.carry(false);
            r.edx = handle < 5 ? 0x80d3 : 0;
            return;
        }
        break;
    case 0x4c:
        std::fflush(stdout);
        std::exit(low(r.eax));
    default:
        break;
    }
    unsupported(0x21, r);
}

// Register block for DPMI 0300h, which runs a real-mode interrupt.
#pragma pack(push, 1)
struct RealRegisters {
    std::uint32_t edi, esi, ebp, reserved, ebx, edx, ecx, eax;
    std::uint16_t flags, es, ds, fs, gs, ip, cs, sp, ss;
};
#pragma pack(pop)

std::uint32_t minute_second_frame(std::uint32_t sector) {
    sector += 150;
    return sector / 4500 << 16 | sector / 75 % 60 << 8 | sector % 75;
}

// CD-ROM device driver request. The image has a single data track.
void disc_request(std::uint8_t* request) {
    constexpr std::uint16_t done = 0x0100;
    std::uint16_t status = done;
    if (tracing) std::fprintf(stderr, "cd request %u\n", request[2]);
    if (request[2] == 3) {
        std::uint16_t offset, segment;
        std::memcpy(&offset, request + 14, 2);
        std::memcpy(&segment, request + 16, 2);
        auto* block = guest_pointer(segment * 16u + offset);
        if (tracing) std::fprintf(stderr, "cd query %u\n", block[0]);
        const auto put = [&](int at, std::uint32_t value) { std::memcpy(block + at, &value, 4); };
        const auto sectors = files->disc_sectors();
        switch (block[0]) {
        case 1: put(2, 0); break;                          // head location
        case 6: put(1, 0x00000210); break;                 // door closed, disc present
        case 7: block[2] = 0; block[3] = 8; break;         // sector size 2048
        case 8: put(1, sectors); break;                    // volume size
        case 9: block[1] = 1; break;                       // disc not changed
        case 10: block[1] = block[2] = 1; put(3, minute_second_frame(sectors)); break;
        case 11: put(2, minute_second_frame(0)); block[6] = 0x41; break; // data track
        case 12: std::memset(block + 1, 0, 10); break;     // position
        case 15: std::memset(block + 1, 0, 10); break;     // audio is not playing
        default:
            std::fprintf(stderr, "Unsupported CD-ROM query %u\n", block[0]);
            std::exit(3);
        }
    }
    std::memcpy(request + 3, &status, 2);
}

void real_mode_call(Registers& r) {
    auto& real = *guest_pointer<RealRegisters>(r.edi);
    if (tracing) std::fprintf(stderr, "real int %02X eax=%08X ebx=%08X ecx=%08X edx=%08X es=%04X\n", low(r.ebx), real.eax, real.ebx, real.ecx, real.edx, real.es);
    r.carry(false);
    if (low(r.ebx) == 0x2f && word(real.eax) == 0x1510)
        return disc_request(guest_pointer(real.es * 16u + word(real.ebx)));
    if (low(r.ebx) == 0x10 && video::real_bios_call(real.eax, real.ebx, real.ecx, real.edx, real.es * 16u + word(real.edi)))
        return;
    if (low(r.ebx) == 0x66) {
        // The sound library puts the vector inside the driver it loaded.
        sound::Call call{word(real.eax), word(real.ebx), word(real.ecx), word(real.edx), word(real.esi), word(real.edi)};
        if (sound::driver_call(word(interrupts::real_vector(0x66) >> 16), call)) {
            set_word(real.eax, call.ax);
            set_word(real.ebx, call.bx);
            set_word(real.ecx, call.cx);
            set_word(real.edx, call.dx);
            return;
        }
    }
    std::fprintf(stderr, "Unsupported real-mode interrupt %02Xh: eax=%08X ebx=%08X ecx=%08X edx=%08X\n", low(r.ebx), real.eax, real.ebx, real.ecx, real.edx);
    std::exit(3);
}

std::uint32_t divide_handler = 0;
void dpmi_call(Registers& r) {
    r.carry(false);
    switch (word(r.eax)) {
    case 0x0006: // segment base: everything is flat
        r.ecx = r.edx = 0;
        return;
    case 0x0000: // new selectors describe the same flat memory as the null one
    case 0x000a:
        set_word(r.eax, 0);
        return;
    case 0x0007:
        if (word(r.ecx) || word(r.edx)) break;
        return;
    case 0x0001:
    case 0x0008:
        return;
    case 0x0002: // real-mode segment to selector
        return;
    case 0x0100: { // DOS memory
        const auto address = memory::allocate_low(word(r.ebx) * 16u);
        r.carry(!address);
        set_word(r.eax, address ? address >> 4 : 8);
        // The segment doubles as selector; see the far copy in hints/f1.
        set_word(address ? r.edx : r.ebx, address >> 4);
        return;
    }
    case 0x0101:
        return r.carry(!memory::release_low(word(r.edx) * 16u));
    case 0x0200:
        set_word(r.ecx, interrupts::real_vector(low(r.ebx)) >> 16);
        set_word(r.edx, interrupts::real_vector(low(r.ebx)));
        return;
    case 0x0201:
        return interrupts::set_real_vector(low(r.ebx), word(r.ecx) << 16 | word(r.edx));
    case 0x0202: // exception handler; 0 stands for the system's own
        set_word(r.ecx, 0);
        r.edx = low(r.ebx) == 0 ? divide_handler : 0;
        return;
    case 0x0203:
        // Only the 3D library sets one, to skip failed divisions. Its code
        // expects the stack of a DOS exception, so the runtime does the work.
        if (low(r.ebx) != 0) break;
        divide_handler = r.edx;
        return divide::skip_failures(divide_handler != 0);
    case 0x0204:
        set_word(r.ecx, 0);
        r.edx = interrupts::vector(low(r.ebx));
        return;
    case 0x0205:
        return interrupts::set_vector(low(r.ebx), r.edx);
    case 0x0300:
        return real_mode_call(r);
    case 0x0400:
        set_word(r.eax, 0x005a);
        set_word(r.ebx, 5);
        r.ecx = (r.ecx & ~0xffu) | 5;
        set_word(r.edx, 0x0870);
        return;
    case 0x0500: {
        auto* info = guest_pointer<std::uint32_t>(r.edi);
        std::memset(info, 0xff, 48);
        const auto free = memory::largest_free();
        info[0] = free;
        info[1] = info[2] = info[4] = info[5] = info[6] = free / 4096;
        return;
    }
    case 0x0501: {
        const auto address = memory::allocate(word(r.ebx) << 16 | word(r.ecx));
        r.carry(!address);
        if (!address) return set_word(r.eax, 0x8012);
        set_word(r.ebx, address >> 16);
        set_word(r.ecx, address);
        set_word(r.esi, address >> 16);
        set_word(r.edi, address);
        return;
    }
    case 0x0502:
        r.carry(!memory::release(word(r.esi) << 16 | word(r.edi)));
        return;
    case 0x0600: // lock and unlock: nothing is ever swapped out
    case 0x0601:
        return;
    default:
        break;
    }
    unsupported(0x31, r);
}

// Not real interrupts: the replacement for the C library's delay() in
// hints/f1 uses them. The original timed a loop of DOS calls.
using Clock = std::chrono::steady_clock;
Clock::time_point delay_end;
void delay_call(std::uint32_t number, Registers& r) {
    if (number == 0x100) {
        delay_end = Clock::now() + std::chrono::milliseconds(r.eax);
        return;
    }
    r.eax = Clock::now() < delay_end;
    if (r.eax) std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

void multiplex_call(Registers& r) {
    switch (word(r.eax)) {
    case 0x1500:
        set_word(r.ebx, 1);
        set_word(r.ecx, 3);
        return;
    case 0x1684: // Windows device driver entry point: none
        r.edi = 0;
        return;
    default:
        unsupported(0x2f, r);
    }
}
}

void dos::start(Files& source, bool trace) {
    files = &source;
    tracing = trace;
}

void dos::state(State& state) {
    state.values(transfer_area, divide_handler);
    if (state.loading()) divide::skip_failures(divide_handler != 0);
    searches.resize(state.count(searches.size()));
    for (auto& search : searches) {
        auto next = static_cast<std::uint32_t>(search.next);
        state.text(search.folder);
        state.values(next);
        search.next = next;
        search.names.resize(state.count(search.names.size()));
        for (auto& name : search.names) state.text(name);
    }
    std::int64_t left = std::chrono::duration_cast<std::chrono::milliseconds>(delay_end - Clock::now()).count();
    state.values(left);
    if (state.loading()) delay_end = Clock::now() + std::chrono::milliseconds(left);
}

// noexcept: an exception cannot unwind through converted code.
extern "C" void X86_InterruptProcedure(std::uint32_t number, std::uint32_t frame) noexcept {
    auto& r = *guest_pointer<Registers>(frame);
    if (tracing && number != 0x101 && high(r.eax) != 0x2c && word(r.eax) != 0x4f05) std::fprintf(stderr, "int %02X eax=%08X ebx=%08X ecx=%08X edx=%08X\n", number, r.eax, r.ebx, r.ecx, r.edx);
    if (number == 0x21) return dos_call(r);
    if (number == 0x100 || number == 0x101) return delay_call(number, r);
    if (number == 0x102) return drivers::loaded(r.eax, r.edx); // not a real one either
    if (number >= seasons::of_new_games && number <= seasons::points) return seasons::call(number, r);
    if (number == scene::camera_call) return scene::camera_chosen();
    if (number == 0x31) return dpmi_call(r);
    if (number == 0x33 && input::mouse_call(r)) return;
    if (number == 0x10 && video::bios_call(r)) return;
    if (number == 0x2f) return multiplex_call(r);
    unsupported(number, r);
}

extern "C" std::uint32_t X86_InPortProcedure(std::uint32_t port, std::uint32_t size) {
    std::uint32_t value = 0;
    if (video::read_port(port, value) || input::read_port(port, value) || interrupts::read_port(port, value) || sound::read_port(port, value)) return value;
    std::fprintf(stderr, "Unsupported read of port %03X (%u bytes)\n", port, size);
    std::exit(3);
}

extern "C" void X86_OutPortProcedure(std::uint32_t port, std::uint32_t size, std::uint32_t value) {
    if (video::write_port(port, size, value) || input::write_port(port) || interrupts::write_port(port, value) || sound::write_port(port, value)) return;
    std::fprintf(stderr, "Unsupported write of %X to port %03X (%u bytes)\n", value, port, size);
    std::exit(3);
}
