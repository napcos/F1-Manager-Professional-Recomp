#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace recomp {
// The converted game, ready to be copied into the runtime's memory. Its
// addresses are the same on every system and in every version of the runtime,
// because saved games are full of them. Only the places that refer to the
// runtime's functions are filled in when the game starts.
struct GameImage {
    // Memory that the runtime keeps free: first the image, then the
    // extended memory of the game.
    static constexpr std::uint32_t start = 0x1010000, end = 0x2000000;
    static constexpr std::uint32_t arena_size = 64u << 20;
    // The code that may be different in each version, see installer/corrections.hpp.
    static constexpr std::uint32_t corrections = 0x12e0000;
    // On Windows, jumps to the runtime's own functions that the game knows the
    // address of. On Linux those functions themselves have fixed addresses.
    static constexpr std::uint32_t entries = 0x12ef000, entry_size = 16;
    static constexpr std::uint32_t data = 0x1300000;

    struct Segment {
        std::uint32_t address;
        std::vector<std::uint8_t> bytes;
    };
    struct Reference {
        std::uint32_t place;    // of a 32-bit value
        std::uint32_t import;   // number of the function
        std::int32_t addend;
        std::uint32_t relative; // 1: distance from the place, 0: address
    };
    std::vector<Segment> segments;
    std::map<std::string, std::uint32_t> symbols;
    std::vector<std::string> imports;
    std::vector<Reference> references;

    std::uint32_t symbol(const std::string& name) const {
        const auto it = symbols.find(name);
        if (it == symbols.end()) throw std::runtime_error("The converted program has no " + name);
        return it->second;
    }

    std::vector<std::uint8_t> write() const {
        std::vector<std::uint8_t> out(mark, mark + 8);
        const auto number = [&](std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> 8 * i));
        };
        const auto bytes = [&](const auto& v) {
            number(static_cast<std::uint32_t>(v.size()));
            out.insert(out.end(), v.begin(), v.end());
        };
        number(static_cast<std::uint32_t>(segments.size()));
        for (const auto& s : segments) number(s.address), bytes(s.bytes);
        number(static_cast<std::uint32_t>(symbols.size()));
        for (const auto& [name, address] : symbols) bytes(name), number(address);
        number(static_cast<std::uint32_t>(imports.size()));
        for (const auto& name : imports) bytes(name);
        number(static_cast<std::uint32_t>(references.size()));
        for (const auto& r : references) number(r.place), number(r.import), number(static_cast<std::uint32_t>(r.addend)), number(r.relative);
        return out;
    }

    static GameImage read(const std::vector<std::uint8_t>& in) {
        std::size_t at = 8;
        const auto need = [&](std::size_t size) {
            if (size > in.size() - at) throw std::runtime_error("The converted game is cut short");
        };
        if (in.size() < 8 || std::memcmp(in.data(), mark, 8) != 0) throw std::runtime_error("The converted game does not fit this version of the program");
        const auto number = [&] {
            need(4);
            std::uint32_t v = 0;
            for (int i = 0; i < 4; ++i) v |= std::uint32_t{in[at++]} << 8 * i;
            return v;
        };
        const auto bytes = [&](auto& v) {
            const auto size = number();
            need(size);
            const auto first = in.begin() + static_cast<std::ptrdiff_t>(at);
            v.assign(first, first + static_cast<std::ptrdiff_t>(size));
            at += size;
        };
        GameImage image;
        for (auto left = number(); left; --left) {
            Segment s{number(), {}};
            bytes(s.bytes);
            if (s.address < start || s.address > end || s.bytes.size() > end - s.address) throw std::runtime_error("The converted game does not fit in memory");
            image.segments.push_back(std::move(s));
        }
        for (auto left = number(); left; --left) {
            std::string name;
            bytes(name);
            image.symbols[name] = number();
        }
        for (auto left = number(); left; --left) bytes(image.imports.emplace_back());
        for (auto left = number(); left; --left) {
            Reference r{number(), number(), static_cast<std::int32_t>(number()), number()};
            if (r.place < start || r.place > end - 4 || r.import >= image.imports.size()) throw std::runtime_error("The converted game is damaged");
            image.references.push_back(r);
        }
        return image;
    }

private:
    static constexpr char mark[9] = "F1IMAGE1";
};
}
