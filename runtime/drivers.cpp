#include "drivers.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

// Made by tools/link_drivers.cpp, which describes it.
extern "C" const std::uint8_t driver_table[];

namespace {
struct Address {
    std::uint32_t loaded, converted; // from the start of the loaded driver; in this program
};
struct Driver {
    char name[16];
    std::uint32_t exports, imports, data, data_size;

    const Address* addresses() const { return reinterpret_cast<const Address*>(this + 1); }
    const Driver* next() const { return reinterpret_cast<const Driver*>(addresses() + exports + imports); }
};

std::uint32_t& value(std::uint32_t address) { return *guest_pointer<std::uint32_t>(address); }
}

void drivers::loaded(std::uint32_t image, std::uint32_t base) {
    const char* name = guest_pointer<char>(value(image + 0x08));
    const auto* driver = reinterpret_cast<const Driver*>(driver_table);
    std::size_t number = 0;
    for (; driver->name[0] && std::strcmp(driver->name, name) != 0; ++number) driver = driver->next();
    if (!driver->name[0]) {
        std::fprintf(stderr, "Unsupported 3D driver %s\n", name);
        std::exit(3);
    }

    // A driver starts with fresh data each time it is loaded.
    const auto& [memory, original] = data()[number];
    std::memcpy(memory, original.data(), original.size());

    const auto* exported = driver->addresses();
    const auto* imported = exported + driver->exports;
    for (std::uint32_t i = 0; i < driver->imports; ++i) value(imported[i].converted) = value(base + imported[i].loaded);

    const auto count = value(image + 0x18), functions = value(image + 0x1c);
    for (std::uint32_t i = 0; i < count; ++i) {
        auto& function = value(functions + 4 * i);
        for (std::uint32_t k = 0; k < driver->exports; ++k) {
            if (function - base != exported[k].loaded) continue;
            function = exported[k].converted;
            break;
        }
    }
}

const std::vector<drivers::Data>& drivers::data() {
    static const auto all = [] {
        std::vector<Data> found;
        for (const auto* driver = reinterpret_cast<const Driver*>(driver_table); driver->name[0]; driver = driver->next()) {
            auto* memory = guest_pointer(driver->data);
            found.push_back({memory, {memory, memory + driver->data_size}});
        }
        return found;
    }();
    return all;
}
