#include "drivers.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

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
    while (driver->name[0] && std::strcmp(driver->name, name) != 0) driver = driver->next();
    if (!driver->name[0]) {
        std::fprintf(stderr, "Unsupported 3D driver %s\n", name);
        std::exit(3);
    }

    // A driver starts with fresh data each time it is loaded.
    static std::map<std::string, std::vector<std::uint8_t>> fresh;
    auto* data = guest_pointer(driver->data);
    const auto& original = fresh.try_emplace(driver->name, data, data + driver->data_size).first->second;
    std::memcpy(data, original.data(), original.size());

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
