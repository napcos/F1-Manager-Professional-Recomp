#include "video.hpp"

#include "cheats.hpp"
#include "films.hpp"
#include "interrupts.hpp"
#include "menu.hpp"
#include "scene.hpp"
#include "state.hpp"
#include "window.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
constexpr std::uint32_t window = 0xa0000, bank_size = 0x10000, memory_size = 32 * bank_size;

struct Mode {
    std::uint16_t number, width, height, bits;
};
constexpr Mode modes[] = {
    {0x100, 640, 400, 8},  {0x101, 640, 480, 8},  {0x103, 800, 600, 8},  {0x105, 1024, 768, 8},
    {0x10d, 320, 200, 15}, {0x10e, 320, 200, 16}, {0x110, 640, 480, 15}, {0x111, 640, 480, 16},
    {0x113, 800, 600, 15}, {0x114, 800, 600, 16}, {0x13, 320, 200, 8},
};

std::vector<std::uint8_t> memory(memory_size);
const Mode* mode = nullptr; // null in text mode
std::uint32_t bank = 0, pitch = 0, first_byte = 0;
std::uint32_t lines = 0; // visible ones; mode 13h can be switched to 400
bool planar = false;     // mode 13h unchained: each address holds 4 pixels
std::uint8_t sequencer[8], graphics[16], crtc[32], loaded[bank_size];
unsigned sequencer_index = 0, graphics_index = 0, crtc_index = 0;
std::uint8_t palette[768] = {};
unsigned palette_read = 0, palette_write = 0;
bool blank = false;
std::string screenshot_path;
bool tracing = false;
using Clock = std::chrono::steady_clock;
Clock::time_point last_refresh, last_screenshot;
bool has_window = false;
std::int64_t last_frame = 0;

const Mode* find_mode(std::uint32_t number) {
    const auto* found = std::find_if(std::begin(modes), std::end(modes), [&](const Mode& m) { return m.number == (number & 0x1ff); });
    return found == std::end(modes) ? nullptr : found;
}

std::uint32_t bytes_per_pixel(const Mode& m) { return (m.bits + 7u) / 8; }

unsigned lowest_plane() {
    unsigned plane = 0;
    while (plane < 3 && !(sequencer[2] >> plane & 1)) ++plane;
    return plane;
}

// In planar modes the window shows one plane. When several are written at
// once, bytes that changed go to all of them.
void save_window() {
    const auto* from = guest_pointer(window);
    if (!planar) {
        std::memcpy(&memory[bank * bank_size], from, bank_size);
        return;
    }
    for (std::uint32_t at = 0; at < bank_size; ++at) {
        if (from[at] == loaded[at]) continue;
        for (unsigned plane = 0; plane < 4; ++plane)
            if (sequencer[2] >> plane & 1) memory[at * 4 + plane] = from[at];
        loaded[at] = from[at];
    }
}

void load_window() {
    if (planar) {
        const auto plane = lowest_plane();
        for (std::uint32_t at = 0; at < bank_size; ++at) loaded[at] = memory[at * 4 + plane];
        std::memcpy(guest_pointer(window), loaded, bank_size);
    } else {
        std::memcpy(guest_pointer(window), &memory[bank * bank_size], bank_size);
    }
}

void select_bank(std::uint32_t wanted) {
    if (wanted == bank) return;
    scene::finish();
    save_window();
    bank = wanted;
    load_window();
}

void set_mode(const Mode* wanted, bool clear) {
    if (tracing) std::fprintf(stderr, "video mode %ux%ux%u\n", wanted ? wanted->width : 80, wanted ? wanted->height : 25, wanted ? wanted->bits : 0);
    save_window();
    mode = wanted;
    pitch = mode ? mode->width * bytes_per_pixel(*mode) : 0;
    first_byte = 0;
    if (clear) std::fill(memory.begin(), memory.end(), std::uint8_t{0});
    bank = 0;
    lines = mode ? mode->height : 0;
    planar = false;
    sequencer[2] = 15;
    sequencer[4] = 14; // chained
    graphics[5] = 0x40;
    graphics[6] = 5;
    crtc[9] = 0x41; // every line twice
    crtc[12] = crtc[13] = 0;
    load_window();
}

void put16(std::uint8_t* p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>(v);
    p[1] = static_cast<std::uint8_t>(v >> 8);
}
void put32(std::uint8_t* p, std::uint32_t v) {
    put16(p, v);
    put16(p + 2, v >> 16);
}

void controller_info(std::uint8_t* info, std::uint32_t segment) {
    std::memset(info, 0, 256);
    std::memcpy(info, "VESA", 4);
    put16(info + 4, 0x0102);
    // The strings and the mode list sit in the reserved part of the block.
    put32(info + 6, segment << 16 | 0x60);
    std::memcpy(info + 0x60, "F1 runtime", 11);
    put32(info + 14, segment << 16 | 0x80);
    put16(info + 18, memory_size / bank_size);
    auto* list = info + 0x80;
    for (const auto& m : modes) {
        if (m.number < 0x100) continue;
        put16(list, m.number);
        list += 2;
    }
    put16(list, 0xffff);
}

void mode_info(const Mode& m, std::uint8_t* info) {
    std::memset(info, 0, 256);
    const auto line = m.width * bytes_per_pixel(m);
    put16(info, 0x1b); // supported, colour, graphics
    info[2] = 7;       // window A: movable, readable, writable
    put16(info + 4, bank_size / 1024);
    put16(info + 6, bank_size / 1024);
    put16(info + 8, window >> 4);
    put16(info + 16, line);
    put16(info + 18, m.width);
    put16(info + 20, m.height);
    info[22] = 8;
    info[23] = 16;
    info[24] = 1;
    info[25] = static_cast<std::uint8_t>(m.bits);
    info[26] = 1;
    info[27] = m.bits > 8 ? 6 : 4;
    info[29] = static_cast<std::uint8_t>(memory_size / (line * m.height) - 1);
    info[30] = 1;
    if (m.bits > 8) {
        const std::uint8_t masks[] = {5, static_cast<std::uint8_t>(m.bits - 5), static_cast<std::uint8_t>(m.bits - 10), 5, 5, 0,
                                      static_cast<std::uint8_t>(16 - m.bits), static_cast<std::uint8_t>(m.bits == 15 ? 15 : 0)};
        std::memcpy(info + 31, masks, sizeof masks);
    }
}

// The visible picture as bottom-up 24-bit rows, the layout of a BMP file.
std::vector<std::uint8_t> picture() {
    save_window();
    const std::uint32_t row = (mode->width * 3u + 3) & ~3u;
    std::vector<std::uint8_t> out(row * lines);
    if (blank) return out;
    const auto size = bytes_per_pixel(*mode);
    std::uint8_t colours[256][3];
    for (std::size_t i = 0; i < 256; ++i)
        for (std::size_t c = 0; c < 3; ++c) colours[i][c] = static_cast<std::uint8_t>(palette[i * 3 + 2 - c] * 255 / 63);
    for (std::uint32_t y = 0; y < lines; ++y) {
        auto* to = &out[(lines - 1 - y) * row];
        for (std::uint32_t x = 0; x < mode->width; ++x, to += 3) {
            const auto at = (first_byte + y * pitch + x * size) % memory_size;
            if (size == 1) {
                const auto* colour = colours[memory[at]];
                to[0] = colour[0], to[1] = colour[1], to[2] = colour[2];
            } else {
                const unsigned v = memory[at] | memory[at + 1] << 8;
                const unsigned green = mode->bits == 16 ? (v >> 5 & 63) * 255 / 63 : (v >> 5 & 31) * 255 / 31;
                to[0] = static_cast<std::uint8_t>((v & 31) * 255 / 31);
                to[1] = static_cast<std::uint8_t>(green);
                to[2] = static_cast<std::uint8_t>((v >> (mode->bits - 5) & 31) * 255 / 31);
            }
        }
    }
    return out;
}

void write_screenshot(const std::vector<std::uint8_t>& pixels) {
    std::uint8_t header[54] = {'B', 'M'};
    put32(header + 2, static_cast<std::uint32_t>(sizeof header + pixels.size()));
    put32(header + 10, sizeof header);
    put32(header + 14, 40);
    put32(header + 18, mode->width);
    put32(header + 22, lines);
    put16(header + 26, 1);
    put16(header + 28, 24);
    if (auto* f = std::fopen(screenshot_path.c_str(), "wb")) {
        std::fwrite(header, 1, sizeof header, f);
        std::fwrite(pixels.data(), 1, pixels.size(), f);
        std::fclose(f);
    }
}

void refresh() {
    const auto now = Clock::now();
    if (!mode || now - last_refresh < ::window::refresh_time()) return;
    last_refresh = now;
    const bool save = !screenshot_path.empty() && now - last_screenshot >= std::chrono::milliseconds(500);
    if (!has_window && !save) return;
    const auto pixels = picture();
    if (has_window) {
        // For replacing films and backgrounds, which the game shows in these modes only.
        std::vector<std::uint8_t> numbers;
        const bool may_be_film = mode->number == 0x13 && planar && lines == 200 && !blank;
        if (may_be_film || (mode->number == 0x101 && !blank)) {
            for (std::uint32_t y = 0; y < lines; ++y) {
                const auto row = memory.begin() + (first_byte + y * pitch) % (memory_size - mode->width);
                numbers.insert(numbers.end(), row, row + mode->width);
            }
        }
        const auto film = may_be_film ? films::find(numbers.data(), palette) : films::Picture{};
        if (film.pixels) window::show_film(film.pixels, film.width, film.height, film.number);
        else window::show(pixels.data(), mode->width, static_cast<int>(lines), numbers.empty() || may_be_film ? nullptr : numbers.data(), palette);
    }
    if (!save) return;
    last_screenshot = now;
    write_screenshot(pixels);
}
}

void video::start(const std::string& screenshot, bool trace) {
    screenshot_path = screenshot;
    tracing = trace;
    has_window = window::open();
    if (!has_window && screenshot.empty()) std::exit(1); // nobody would see the game
    interrupts::add_source([](interrupts::Call&) {
        window::handle_events();
        menu::run_if_open();
        cheats::keep();
        refresh();
        return false;
    });
}

bool video::real_bios_call(std::uint32_t& eax, std::uint32_t& ebx, std::uint32_t& ecx, std::uint32_t& edx, std::uint32_t buffer) {
    const auto done = [&](bool ok = true) {
        set_word(eax, ok ? 0x004f : 0x014f);
        return true;
    };
    if (high(eax) != 0x4f) {
        switch (high(eax)) {
        case 0x00:
            if (const auto* m = find_mode(low(eax) & 0x7f)) set_mode(m, !(low(eax) & 0x80));
            else if ((low(eax) & 0x7f) == 3) set_mode(nullptr, true);
            else return false;
            return true;
        case 0x12:
            if (low(ebx) != 0x36) return false;
            blank = low(eax) & 1; // stop or resume showing the picture
            eax = (eax & ~0xffu) | 0x12;
            return true;
        case 0x0f:
            set_word(eax, 80 << 8 | (mode && mode->number == 0x13 ? 0x13 : 3));
            ebx &= 0xffff00ff;
            return true;
        }
        return false;
    }
    switch (low(eax)) {
    case 0x00:
        controller_info(guest_pointer(buffer), buffer >> 4);
        return done();
    case 0x01: {
        const auto* m = find_mode(ecx);
        if (m) mode_info(*m, guest_pointer(buffer));
        return done(m);
    }
    case 0x02: {
        const auto* m = find_mode(ebx);
        if (!m && (ebx & 0x7fff) != 3) return done(false);
        set_mode(m, !(ebx & 0x8000));
        return done();
    }
    case 0x03:
        set_word(ebx, mode ? mode->number : 3);
        return done();
    case 0x05:
        if (high(ebx) == 1) set_word(edx, bank);
        else if (word(edx) >= memory_size / bank_size) return done(false);
        else select_bank(word(edx));
        return done();
    case 0x06:
        if (!mode) return done(false);
        if (low(ebx) == 0) pitch = std::max<std::uint32_t>(word(ecx), mode->width) * bytes_per_pixel(*mode);
        set_word(ebx, pitch);
        set_word(ecx, pitch / bytes_per_pixel(*mode));
        set_word(edx, std::min<std::uint32_t>(memory_size / pitch, 0xffff));
        return done();
    case 0x07:
        if (!mode) return done(false);
        if (low(ebx) == 1) {
            set_word(ecx, first_byte % pitch / bytes_per_pixel(*mode));
            set_word(edx, first_byte / pitch);
        } else {
            first_byte = word(edx) * pitch + word(ecx) * bytes_per_pixel(*mode);
        }
        return done();
    }
    return false;
}

std::vector<std::uint8_t> video::thumbnail(int width, int height) {
    std::vector<std::uint8_t> small(static_cast<std::size_t>(width * height * 3));
    if (!mode) return small;
    const auto full = picture();
    const int from_width = mode->width, from_height = static_cast<int>(lines), row = (from_width * 3 + 3) & ~3;
    for (int y = 0; y < height; ++y) {
        const int top = y * from_height / height, bottom = std::max(top + 1, (y + 1) * from_height / height);
        for (int x = 0; x < width; ++x) {
            const int left = x * from_width / width, right = std::max(left + 1, (x + 1) * from_width / width);
            for (int c = 0; c < 3; ++c) {
                int sum = 0;
                for (int v = top; v < bottom; ++v)
                    for (int u = left; u < right; ++u) sum += full[static_cast<std::size_t>((from_height - 1 - v) * row + u * 3 + c)];
                small[static_cast<std::size_t>((y * width + x) * 3 + c)] = static_cast<std::uint8_t>(sum / ((bottom - top) * (right - left)));
            }
        }
    }
    return small;
}

void video::state(State& state) {
    std::uint32_t number = mode ? mode->number : 0;
    state.values(number, bank, pitch, first_byte, lines, planar, sequencer, graphics, crtc, loaded, sequencer_index, graphics_index,
                 crtc_index, palette, palette_read, palette_write, blank);
    state.block(memory.data(), memory.size());
    if (state.loading()) mode = number ? find_mode(number) : nullptr;
}

bool video::bios_call(Registers& r) { return real_bios_call(r.eax, r.ebx, r.ecx, r.edx, r.edi); }

bool video::read_port(std::uint32_t port, std::uint32_t& value) {
    switch (port) {
    case 0x3c4: value = sequencer_index; return true;
    case 0x3c5: value = sequencer[sequencer_index]; return true;
    case 0x3ce: value = graphics_index; return true;
    case 0x3cf: value = graphics[graphics_index]; return true;
    case 0x3d4: value = crtc_index; return true;
    case 0x3d5: value = crtc[crtc_index]; return true;
    case 0x3c9:
        value = palette[palette_read];
        palette_read = (palette_read + 1) % sizeof palette;
        return true;
    case 0x3da: { // vertical retrace: the last 1.2 ms of every 70 Hz frame
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count() - 13000;
        const auto frame = us / 14286;
        // One that began since the last read still counts, or a slow window
        // system would make the game miss most of them.
        value = us % 14286 < 1286 || frame != last_frame ? 9 : 0;
        last_frame = frame;
        return true;
    }
    }
    return false;
}

bool video::write_port(std::uint32_t port, std::uint32_t size, std::uint32_t value) {
    if (size == 2) return write_port(port, 1, value & 0xff) && write_port(port + 1, 1, value >> 8 & 0xff);
    const auto byte = static_cast<std::uint8_t>(value);
    switch (port) {
    case 0x3c4: sequencer_index = value & 7; return true;
    case 0x3ce: graphics_index = value & 15; return true;
    case 0x3d4: crtc_index = value & 31; return true;
    case 0x3c5:
        if (sequencer[sequencer_index] == byte) return true;
        save_window();
        sequencer[sequencer_index] = byte;
        planar = mode && mode->number == 0x13 && !(sequencer[4] & 8);
        load_window();
        return true;
    case 0x3cf:
        graphics[graphics_index] = byte;
        if (graphics_index == 5 && value & 3) std::fprintf(stderr, "VGA write mode %u is not emulated\n", value & 3);
        return true;
    case 0x3d5:
        crtc[crtc_index] = byte;
        if (!mode || mode->number != 0x13) return true;
        lines = crtc[9] & 0x1f ? 200 : 400;
        first_byte = (crtc[12] << 8 | crtc[13]) * 4u;
        return true;
    case 0x3c6: return true;
    case 0x3c7: palette_read = (value & 0xff) * 3; return true;
    case 0x3c8: palette_write = (value & 0xff) * 3; return true;
    case 0x3c9:
        palette[palette_write] = value & 63;
        palette_write = (palette_write + 1) % sizeof palette;
        return true;
    }
    return false;
}
