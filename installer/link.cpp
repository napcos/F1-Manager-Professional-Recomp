// A linker for just one kind of input: the ELF64 objects that NASM makes of
// SR's output.
#include "convert.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace {
using recomp::Bytes;
using recomp::GameImage;

template <class T>
T get(const Bytes& b, std::uint64_t at) {
    if (at > b.size() || sizeof(T) > b.size() - at) throw std::runtime_error("The assembled object is damaged");
    T value;
    std::memcpy(&value, b.data() + at, sizeof value);
    return value;
}

std::string text(const Bytes& b, std::uint64_t at) {
    std::string out;
    while (const char c = static_cast<char>(get<std::uint8_t>(b, at++))) out += c;
    return out;
}

struct Header { // of a section
    std::uint32_t name, type;
    std::uint64_t flags, address, offset, size;
    std::uint32_t link, info;
    std::uint64_t alignment, entry_size;
};
struct Symbol {
    std::uint32_t name;
    std::uint8_t info, other;
    std::uint16_t section;
    std::uint64_t value, size;
};
struct Relocation {
    std::uint64_t offset;
    std::uint32_t type, symbol;
    std::int64_t addend;
};
constexpr std::uint32_t with_contents = 1, symbol_table = 2, with_relocations = 4; // types of section
constexpr std::uint16_t special_sections = 0xff00;

// Where SR's sections go. The game's own come first in each. Changing these
// numbers makes existing saved games unusable.
struct Area {
    const char* name;
    std::uint32_t start, next, end;
};
}

GameImage link(const std::vector<Bytes>& objects) {
    Area areas[] = {{"cseg01", 0x1010000, 0x1010000, GameImage::corrections}, // code
                    {"corrections", GameImage::corrections, GameImage::corrections, GameImage::entries},
                    {"cseg02", 0x12f0000, 0x12f0000, 0x1300000},
                    {"dseg03", GameImage::data, GameImage::data, 0x1480000}, // data of the game, with the stack at the end
                    {"dseg02", 0x1480000, 0x1480000, GameImage::end}}; // data of the drivers
    GameImage image;
    for (const auto& object : objects) {
        const std::uint8_t start[] = {0x7f, 'E', 'L', 'F', 2, 1};
        if (object.size() < 64 || !std::equal(std::begin(start), std::end(start), object.begin())) throw std::runtime_error("Not an ELF64 object");
        const auto table = get<std::uint64_t>(object, 40);
        const auto count = get<std::uint16_t>(object, 60);
        const auto header = [&](std::uint32_t number) {
            if (number >= count) throw std::runtime_error("The assembled object is damaged");
            return get<Header>(object, table + number * sizeof(Header));
        };
        const auto names = header(get<std::uint16_t>(object, 62));

        // Place the sections.
        std::vector<std::uint32_t> addresses(count);
        std::vector<std::size_t> segments(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto section = header(i);
            if (section.type != with_contents || !section.size) continue;
            const auto name = text(object, names.offset + section.name);
            const auto area = std::find_if(std::begin(areas), std::end(areas), [&](const Area& a) { return name == a.name; });
            if (area == std::end(areas)) throw std::runtime_error("Unexpected section " + name);
            const auto mask = static_cast<std::uint32_t>(std::max<std::uint64_t>(section.alignment, 1)) - 1;
            const auto address = (area->next + mask) & ~mask;
            if (address > area->end || section.size > area->end - address) throw std::runtime_error("Section " + name + " is too large");
            if (section.offset > object.size() || section.size > object.size() - section.offset) throw std::runtime_error("The assembled object is damaged");
            const auto first = object.begin() + static_cast<std::ptrdiff_t>(section.offset);
            addresses[i] = address;
            segments[i] = image.segments.size();
            image.segments.push_back({address, {first, first + static_cast<std::ptrdiff_t>(section.size)}});
            area->next = address + static_cast<std::uint32_t>(section.size);
        }

        for (std::uint32_t i = 0; i < count; ++i) {
            const auto section = header(i);
            if (section.type != symbol_table) continue;
            const auto strings = header(section.link);
            for (std::uint64_t number = section.info; number < section.size / sizeof(Symbol); ++number) { // the global ones
                const auto symbol = get<Symbol>(object, section.offset + number * sizeof(Symbol));
                if (symbol.section && symbol.section < count && addresses[symbol.section])
                    image.symbols[text(object, strings.offset + symbol.name)] = addresses[symbol.section] + static_cast<std::uint32_t>(symbol.value);
            }
        }

        for (std::uint32_t i = 0; i < count; ++i) {
            const auto section = header(i);
            if (section.type != with_relocations || section.info >= count || !addresses[section.info]) continue;
            const auto symbols = header(section.link), strings = header(symbols.link);
            auto& segment = image.segments[segments[section.info]];
            for (std::uint64_t at = section.offset; at < section.offset + section.size; at += sizeof(Relocation)) {
                const auto relocation = get<Relocation>(object, at);
                // R_X86_64_PC32, R_X86_64_32, R_X86_64_32S
                if (relocation.type != 2 && relocation.type != 10 && relocation.type != 11) throw std::runtime_error("Unexpected relocation");
                const bool relative = relocation.type == 2;
                const auto symbol = get<Symbol>(object, symbols.offset + std::uint64_t{relocation.symbol} * sizeof(Symbol));
                if (segment.bytes.size() < 4 || relocation.offset > segment.bytes.size() - 4) throw std::runtime_error("The assembled object is damaged");
                const auto place = segment.address + static_cast<std::uint32_t>(relocation.offset);
                const auto addend = static_cast<std::int32_t>(relocation.addend);
                if (!symbol.section) {
                    const auto name = text(object, strings.offset + symbol.name);
                    auto it = std::find(image.imports.begin(), image.imports.end(), name);
                    if (it == image.imports.end()) it = image.imports.insert(it, name);
                    image.references.push_back({place, static_cast<std::uint32_t>(it - image.imports.begin()), addend, relative});
                    continue;
                }
                if (symbol.section >= special_sections || symbol.section >= count || !addresses[symbol.section])
                    throw std::runtime_error("Relocation to an unexpected section");
                const auto value = addresses[symbol.section] + static_cast<std::uint32_t>(symbol.value) + static_cast<std::uint32_t>(addend) - (relative ? place : 0);
                std::memcpy(segment.bytes.data() + relocation.offset, &value, sizeof value);
            }
        }
    }
    return image;
}
