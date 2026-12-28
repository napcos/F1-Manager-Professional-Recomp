// The game loads the drivers of its 3D library, 32-bit Windows DLLs kept in
// 3D.RSC, while it runs. SR converts DOS LE programs only, so this puts all
// of them into one: link-drivers <3D.RSC> <drivers.exe>
//
// Object 1 holds the code of all drivers. Object 2 holds a table that the
// runtime reads (see runtime/drivers.cpp), then the data.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
constexpr std::uint32_t page = 4096, code_base = 0x10000, data_base = 0x100000;

std::uint32_t get(const Bytes& b, std::size_t at, unsigned size = 4) {
    if (at > b.size() || size > b.size() - at) throw std::runtime_error("Offset outside the file");
    std::uint32_t v = 0;
    for (unsigned i = 0; i < size; ++i) v |= std::uint32_t(b[at + i]) << (8 * i);
    return v;
}
void put(Bytes& b, std::size_t at, std::uint32_t v, unsigned size = 4) {
    for (unsigned i = 0; i < size; ++i) b.at(at + i) = static_cast<std::uint8_t>(v >> (8 * i));
}
void align(Bytes& b) { b.resize((b.size() + page - 1) / page * page); }

struct Place {
    unsigned object; // 0 for code, 1 for data
    std::uint32_t offset;
};

struct Program {
    Bytes objects[2];
    std::map<std::uint32_t, Place> fixups[2]; // by offset of the pointer
};

struct Section {
    std::uint32_t address, size, file, file_size;
    bool code;
    Place place;
};

struct Driver {
    std::string name;
    std::vector<Section> sections;
    std::uint32_t data = 0, data_size = 0;
    std::vector<std::uint32_t> exports, imports; // addresses within the DLL

    Place find(std::uint32_t address) const {
        for (const auto& s : sections)
            if (address >= s.address && address - s.address < s.size) return {s.place.object, s.place.offset + address - s.address};
        throw std::runtime_error("Address outside the driver " + name);
    }
};

// Reads the DLL whose PE header is at pe, as laid out in memory.
Driver add_driver(const Bytes& file, std::size_t pe, Program& program) {
    std::size_t start = pe;
    while (start && !(file[start] == 'M' && file[start + 1] == 'Z' && get(file, start + 0x3c) == pe - start)) --start;
    const auto optional = pe + 24, table = optional + get(file, pe + 20, 2);
    const auto base = get(file, optional + 28), image_size = get(file, optional + 56);
    if (image_size > (1u << 20)) throw std::runtime_error("Driver too large");
    Bytes image(image_size + 16); // spare room so that reads near the end stay inside
    Driver driver;
    align(program.objects[1]);
    driver.data = static_cast<std::uint32_t>(program.objects[1].size());
    for (unsigned i = 0; i < get(file, pe + 6, 2); ++i) {
        const auto at = table + 40 * i;
        const std::string name(reinterpret_cast<const char*>(&file.at(at)), strnlen(reinterpret_cast<const char*>(&file.at(at)), 8));
        Section s{get(file, at + 12), std::max(get(file, at + 8), get(file, at + 16)), get(file, at + 20), get(file, at + 16),
                  (get(file, at + 36) & 0x20) != 0, {}};
        if (s.address > image_size || s.size > image_size - s.address || start + s.file + s.file_size > file.size())
            throw std::runtime_error("Invalid section " + name);
        std::copy_n(file.begin() + static_cast<std::ptrdiff_t>(start + s.file), s.file_size, image.begin() + s.address);
        if (name == ".edata" || name == ".reloc") continue; // for the loader only
        auto& object = program.objects[s.code ? 0 : 1];
        align(object);
        s.place = {s.code ? 0u : 1u, static_cast<std::uint32_t>(object.size())};
        object.insert(object.end(), image.begin() + s.address, image.begin() + s.address + s.size);
        driver.sections.push_back(s);
    }
    driver.data_size = static_cast<std::uint32_t>(program.objects[1].size()) - driver.data;

    const auto directory = [&](unsigned number) { return get(file, optional + 96 + 8 * number); };
    const auto exports = directory(0);
    if (!exports) throw std::runtime_error("Driver without exports");
    driver.name = reinterpret_cast<const char*>(&image.at(get(image, exports + 12)));
    for (unsigned i = 0; i < get(image, exports + 20); ++i)
        if (const auto address = get(image, get(image, exports + 28) + 4 * i)) driver.exports.push_back(address);
    if (const auto imports = directory(1))
        for (auto at = imports; get(image, at + 12); at += 20)
            for (unsigned i = 0; get(image, get(image, at) + 4 * i); ++i) driver.imports.push_back(get(image, at + 16) + 4 * i);

    const auto relocations = directory(5), end = relocations + get(file, optional + 96 + 8 * 5 + 4);
    for (auto block = relocations; block < end && get(image, block + 4); block += get(image, block + 4))
        for (auto at = block + 8; at < block + get(image, block + 4); at += 2) {
            const auto entry = get(image, at, 2);
            if (entry >> 12 == 0) continue; // padding
            if (entry >> 12 != 3) throw std::runtime_error("Unsupported relocation");
            const auto address = get(image, block) + (entry & 0xfff);
            const auto source = driver.find(address);
            program.fixups[source.object][source.offset] = driver.find(get(image, address) - base);
        }
    return driver;
}

// Table entry of each driver: name (16 bytes), number of exports and imports,
// address and size of its data. Then for each export and import its address
// in the DLL and in the converted program. An empty name ends the table.
Bytes make_table(const std::vector<Driver>& drivers, Program& program) {
    Bytes table;
    const auto add = [&](std::uint32_t v) {
        table.resize(table.size() + 4);
        put(table, table.size() - 4, v);
    };
    const auto add_pointer = [&](Place to) {
        program.fixups[1][static_cast<std::uint32_t>(table.size())] = to;
        add(0);
    };
    for (const auto& driver : drivers) {
        if (driver.name.size() > 15) throw std::runtime_error("Driver name too long");
        const auto at = table.size();
        table.resize(at + 16);
        std::copy(driver.name.begin(), driver.name.end(), table.begin() + static_cast<std::ptrdiff_t>(at));
        add(static_cast<std::uint32_t>(driver.exports.size()));
        add(static_cast<std::uint32_t>(driver.imports.size()));
        add_pointer({1, driver.data});
        add(driver.data_size);
        for (const auto* list : {&driver.exports, &driver.imports})
            for (const auto address : *list) {
                add(address);
                add_pointer(driver.find(address));
            }
    }
    table.resize(table.size() + 16);
    return table;
}

Bytes make_le(Program& program, std::uint32_t entry) {
    constexpr std::uint32_t le = 0x80, objects = 0xc4, map = objects + 48;
    std::uint32_t pages[2];
    for (int i = 0; i < 2; ++i) {
        align(program.objects[i]);
        pages[i] = static_cast<std::uint32_t>(program.objects[i].size() / page);
    }
    const auto count = pages[0] + pages[1], fixup_pages = map + 4 * count, records = fixup_pages + 4 * (count + 1);
    Bytes fixups, starts;
    for (int i = 0; i < 2; ++i)
        for (std::uint32_t number = 0; number < pages[i]; ++number) {
            starts.resize(starts.size() + 4);
            put(starts, starts.size() - 4, static_cast<std::uint32_t>(fixups.size()));
            const auto last = program.fixups[i].lower_bound((number + 1) * page);
            for (auto it = program.fixups[i].lower_bound(number * page); it != last; ++it) {
                const auto at = fixups.size();
                fixups.resize(at + 9);
                fixups[at] = 7;       // 32-bit offset
                fixups[at + 1] = 16;  // to a 32-bit offset
                put(fixups, at + 2, it->first % page, 2);
                fixups[at + 4] = static_cast<std::uint8_t>(it->second.object + 1);
                put(fixups, at + 5, it->second.offset);
            }
        }
    starts.resize(starts.size() + 4);
    put(starts, starts.size() - 4, static_cast<std::uint32_t>(fixups.size()));

    Bytes out(le + records);
    out.insert(out.end(), fixups.begin(), fixups.end());
    align(out);
    const auto data = static_cast<std::uint32_t>(out.size());
    out[0] = 'M'; out[1] = 'Z'; out[0x18] = 0x40;
    put(out, 0x3c, le);
    out[le] = 'L'; out[le + 1] = 'E';
    // The stack pointer only gives the table a place: SR names what it points to.
    const std::uint32_t header[][2] = {
        {0x14, count}, {0x18, 1}, {0x1c, entry}, {0x20, 2}, {0x24, 0}, {0x28, page}, {0x2c, page},
        {0x40, objects}, {0x44, 2}, {0x48, map}, {0x68, fixup_pages}, {0x6c, records}, {0x80, data}};
    for (const auto& field : header) put(out, le + field[0], field[1]);
    const std::uint32_t table[] = {pages[0] * page, code_base, 0x2045, 1, pages[0], 0,
                                   pages[1] * page, data_base, 0x2043, pages[0] + 1, pages[1], 0};
    for (unsigned i = 0; i < 12; ++i) put(out, le + objects + 4 * i, table[i]);
    for (std::uint32_t i = 0; i < count; ++i) {
        out[le + map + 4 * i + 1] = static_cast<std::uint8_t>((i + 1) >> 8);
        out[le + map + 4 * i + 2] = static_cast<std::uint8_t>(i + 1);
    }
    std::copy(starts.begin(), starts.end(), out.begin() + le + fixup_pages);
    for (const auto& object : program.objects) out.insert(out.end(), object.begin(), object.end());
    return out;
}
}

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: link-drivers <3D.RSC> <drivers.exe>\n";
        return 2;
    }
    try {
        std::ifstream in(argv[1], std::ios::binary);
        const Bytes file{std::istreambuf_iterator<char>(in), {}};
        if (!in) throw std::runtime_error("Cannot read " + std::string(argv[1]));
        Program program;
        std::vector<Driver> drivers;
        program.objects[1].resize(page); // for the table
        const std::uint8_t signature[] = {'P', 'E', 0, 0, 0x4c, 1};
        for (auto at = file.begin(); (at = std::search(at, file.end(), std::begin(signature), std::end(signature))) != file.end(); ++at)
            drivers.push_back(add_driver(file, static_cast<std::size_t>(at - file.begin()), program));
        if (drivers.empty()) throw std::runtime_error("No drivers found");
        const auto table = make_table(drivers, program);
        if (table.size() > page) throw std::runtime_error("Too many drivers");
        std::copy(table.begin(), table.end(), program.objects[1].begin());
        // SR needs an entry point: any function will do.
        std::uint32_t entry = 0;
        for (const auto& driver : drivers)
            for (const auto address : driver.exports)
                if (const auto place = driver.find(address); place.object == 0) entry = place.offset;
        const auto out = make_le(program, entry);
        std::ofstream file_out(argv[2], std::ios::binary);
        file_out.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
        if (!file_out.flush()) throw std::runtime_error("Cannot write " + std::string(argv[2]));
        for (const auto& driver : drivers)
            std::cout << driver.name << ": " << driver.exports.size() << " exports, " << driver.imports.size() << " imports\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
