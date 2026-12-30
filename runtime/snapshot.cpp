#include "snapshot.hpp"

#include "recomp/language.hpp"

#include "dos.hpp"
#include "drivers.hpp"
#include "entries.hpp"
#include "files.hpp"
#include "game.hpp"
#include "guest.hpp"
#include "input.hpp"
#include "interrupts.hpp"
#include "memory.hpp"
#include "scene.hpp"
#include "sound.hpp"
#include "sprites.hpp"
#include "state.hpp"
#include "video.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

extern "C" {
void save_fpu(void* state);
void load_fpu(const void* state);
}

namespace fs = std::filesystem;
using recomp::tr;
namespace {
constexpr char magic[8] = {'F', '1', 'M', 'S', 'A', 'V', 'E', '1'};
constexpr std::size_t thumbnail_size = snapshot::thumbnail_width * snapshot::thumbnail_height * 3;

struct Header {
    char magic[8];
    std::uint64_t layout, checksum;
    std::int64_t time;
    std::uint32_t unpacked, packed;
};

Files* files = nullptr;
std::vector<std::uint8_t> original_code, original_data; // before the game ran
std::uint64_t layout = 0;

std::uint64_t hash(const std::uint8_t* p, std::size_t size, std::uint64_t h = 0xcbf29ce484222325) {
    for (std::size_t i = 0; i < size; ++i) h = (h ^ p[i]) * 0x100000001b3;
    return h;
}

// Runs of zeros are left out: number of zeros, number of other bytes, those bytes.
constexpr std::size_t shortest_run = 16;

std::vector<std::uint8_t> pack(const std::vector<std::uint8_t>& in) {
    std::vector<std::uint8_t> out;
    const auto put = [&](std::size_t n) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(n >> (i * 8)));
    };
    for (std::size_t at = 0; at < in.size();) {
        auto start = at;
        while (start < in.size() && !in[start]) ++start;
        auto end = start;
        for (std::size_t zeros = 0, i = start; i < in.size() && zeros < shortest_run; ++i) {
            zeros = in[i] ? 0 : zeros + 1;
            if (in[i]) end = i + 1;
        }
        put(start - at);
        put(end - start);
        out.insert(out.end(), in.begin() + static_cast<std::ptrdiff_t>(start), in.begin() + static_cast<std::ptrdiff_t>(end));
        at = end;
    }
    return out;
}

std::vector<std::uint8_t> unpack(const std::vector<std::uint8_t>& in, std::size_t size) {
    std::vector<std::uint8_t> out(size);
    std::size_t at = 0, to = 0;
    const auto get = [&] {
        if (in.size() - at < 4) throw std::runtime_error("The saved state is cut short");
        std::uint32_t n;
        std::memcpy(&n, &in[at], 4);
        at += 4;
        return std::size_t{n};
    };
    while (to < size) {
        const auto zeros = get(), others = get();
        if (zeros > size - to || others > size - to - zeros || others > in.size() - at || zeros + others == 0)
            throw std::runtime_error("The saved state is damaged");
        to += zeros;
        if (others) std::memcpy(&out[to], &in[at], others);
        to += others;
        at += others;
    }
    return out;
}

// Only what changed matters, and that is mostly zeros.
void changes_state(State& state, std::uint8_t* memory, const std::vector<std::uint8_t>& original) {
    std::vector<std::uint8_t> changes(original.size());
    if (!state.loading())
        for (std::size_t i = 0; i < changes.size(); ++i) changes[i] = memory[i] ^ original[i];
    state.block(changes.data(), changes.size());
    if (state.loading())
        for (std::size_t i = 0; i < changes.size(); ++i) memory[i] = changes[i] ^ original[i];
}

void processor_state(State& state) {
    std::uint8_t fpu[108];
    save_fpu(fpu);
    auto& stack = interrupts::stack();
    state.values(fpu, stack.esp);
    if (state.loading()) load_fpu(fpu);
}

void everything(State& state) {
    files->state(state); // first, as it is the only one that can fail
    changes_state(state, game::code, original_code); // the game keeps variables among its code
    changes_state(state, game::data, original_data); // with the stack at the end
    for (const auto& driver : drivers::data()) changes_state(state, driver.memory, driver.original);
    memory::state(state);
    interrupts::state(state);
    video::state(state);
    input::state(state);
    sound::state(state);
    dos::state(state);
    processor_state(state);
    sprites::state(state); // older saves do not have it
    // Saved games must fit later versions too. So nothing above may change, and
    // what is new goes here, with a value for when state.at_end().
}

bool read_header(std::ifstream& in, Header& header, std::vector<std::uint8_t>& thumbnail) {
    thumbnail.resize(thumbnail_size);
    return in.read(reinterpret_cast<char*>(&header), sizeof header) &&
           in.read(reinterpret_cast<char*>(thumbnail.data()), static_cast<std::streamsize>(thumbnail.size())) &&
           !std::memcmp(header.magic, magic, sizeof magic);
}
}

void snapshot::start(Files& source) {
    files = &source;
    original_code.assign(game::code, game::code_end);
    original_data.assign(game::data, game::stack);
    // Saved memory is full of addresses, so it only fits a build that has
    // everything the game can point to in the same place. The data has
    // pointers to most functions, so it changes when the code moves.
    const std::uint32_t places[] = {guest_address(game::code), guest_address(game::code_end), guest_address(game::data), guest_address(game::stack),
                                    memory::arena_address(), entries::call_return(), entries::interrupt_return(), entries::default_interrupt()};
    layout = hash(reinterpret_cast<const std::uint8_t*>(places), sizeof places);
    layout = hash(original_data.data(), original_data.size(), layout);
    for (const auto& driver : drivers::data()) {
        const auto place = guest_address(driver.memory);
        layout = hash(reinterpret_cast<const std::uint8_t*>(&place), sizeof place, layout);
        layout = hash(driver.original.data(), driver.original.size(), layout);
    }
}

snapshot::Info snapshot::inspect(const fs::path& path) {
    Info info;
    std::ifstream in(path, std::ios::binary);
    if (!in) return info;
    info.exists = true;
    Header header;
    if (!read_header(in, header, info.thumbnail)) {
        info.thumbnail.clear();
        return info;
    }
    info.time = static_cast<std::time_t>(header.time);
    info.usable = header.layout == layout;
    return info;
}

std::string snapshot::save(const fs::path& path) {
    try {
        scene::narrow(); // for versions that cannot widen it
        State state;
        everything(state);
        const auto packed = pack(state.bytes());
        Header header{};
        std::memcpy(header.magic, magic, sizeof magic);
        header.layout = layout;
        header.checksum = hash(packed.data(), packed.size());
        header.time = std::time(nullptr);
        header.unpacked = static_cast<std::uint32_t>(state.bytes().size());
        header.packed = static_cast<std::uint32_t>(packed.size());
        const auto thumbnail = video::thumbnail(thumbnail_width, thumbnail_height);

        // An older save in this place stays until the new one is complete.
        fs::create_directories(path.parent_path());
        auto unfinished = path;
        unfinished += ".new";
        std::ofstream out(unfinished, std::ios::binary);
        out.write(reinterpret_cast<const char*>(&header), sizeof header);
        out.write(reinterpret_cast<const char*>(thumbnail.data()), static_cast<std::streamsize>(thumbnail.size()));
        out.write(reinterpret_cast<const char*>(packed.data()), static_cast<std::streamsize>(packed.size()));
        out.close();
        if (!out) {
            std::error_code ignored;
            fs::remove(unfinished, ignored);
            return tr("Impossibile scrivere il salvataggio: disco pieno?", "Cannot write the saved game: disk full?");
        }
        fs::rename(unfinished, path);
        return {};
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Cannot save: %s\n", e.what());
        return tr("Salvataggio non riuscito", "Saving failed");
    }
}

std::string snapshot::load(const fs::path& path) {
    try {
        std::ifstream in(path, std::ios::binary);
        Header header;
        std::vector<std::uint8_t> thumbnail;
        if (!read_header(in, header, thumbnail)) return tr("Il salvataggio non si può leggere", "The saved game cannot be read");
        if (header.layout != layout) return tr("Salvataggio fatto con una versione diversa del programma", "Saved with a different version of the program");
        std::error_code error;
        if (fs::file_size(path, error) != sizeof header + thumbnail.size() + header.packed) return tr("Il salvataggio è danneggiato", "The saved game is damaged");
        std::vector<std::uint8_t> packed(header.packed);
        in.read(reinterpret_cast<char*>(packed.data()), static_cast<std::streamsize>(packed.size()));
        if (!in || hash(packed.data(), packed.size()) != header.checksum) return tr("Il salvataggio è danneggiato", "The saved game is damaged");
        State state(unpack(packed, header.unpacked));
        everything(state);
        return {};
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Cannot load: %s\n", e.what());
        return tr("Caricamento non riuscito", "Loading failed");
    }
}
