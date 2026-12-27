#pragma once
#include "recomp/host.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace recomp {
using Address32 = std::uint32_t;
enum class Access { read_only, read_write };

// Sparse, checked 32-bit logical address space backed by ordinary x64 memory.
// It never casts a guest address to a native pointer or maps executable memory.
class GuestMemory {
public:
    explicit GuestMemory(std::size_t budget=256u*1024u*1024u) : budget_(budget) {}
    GuestMemory(const GuestMemory&) = delete;
    GuestMemory& operator=(const GuestMemory&) = delete;
    void map_zero(Address32 base, std::size_t length, Access access);
    void map_data(Address32 base, std::vector<std::uint8_t> data, Access access);
    void unmap(Address32 base);
    std::size_t allocated() const noexcept { return allocated_; }
    std::vector<std::uint8_t> read(Address32 address, std::size_t length) const;
    void write(Address32 address, const std::vector<std::uint8_t>& data);
    std::uint8_t read8(Address32 address) const;
    std::uint16_t read16(Address32 address) const;
    std::uint32_t read32(Address32 address) const;
    void write8(Address32 address, std::uint8_t value);
    void write16(Address32 address, std::uint16_t value);
    void write32(Address32 address, std::uint32_t value);
private:
    struct Region {
        std::vector<std::uint8_t> bytes;
        Access access;
    };
    using Regions=std::map<Address32,Region>;
    Regions regions_;
    std::size_t budget_;
    std::size_t allocated_=0;
    void validate_mapping(Address32 base, std::size_t length) const;
    void validate_access(Address32 address, std::size_t length, bool writing) const;
};
}
