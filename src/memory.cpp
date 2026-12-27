#include "recomp/memory.hpp"
#include <algorithm>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace recomp {
namespace {
constexpr std::uint64_t address_limit = std::uint64_t{1}<<32;
void check_range(Address32 address,std::size_t length) {
    if (length>address_limit-address) throw std::runtime_error("Guest address range wraps");
}
}
void GuestMemory::validate_mapping(Address32 base,std::size_t length) const {
    if (!length) throw std::invalid_argument("Empty memory mapping");
    check_range(base,length);
    if (length>budget_-allocated_) throw std::runtime_error("Guest memory budget exceeded");
    const auto next=regions_.lower_bound(base);
    const auto end=std::uint64_t(base)+length;
    if (next!=regions_.end() && std::uint64_t(next->first)<end)
        throw std::runtime_error("Overlapping memory mapping");
    if (next!=regions_.begin()) {
        const auto prev=std::prev(next);
        if (std::uint64_t(prev->first)+prev->second.bytes.size()>base)
            throw std::runtime_error("Overlapping memory mapping");
    }
}
void GuestMemory::map_zero(Address32 base,std::size_t length,Access access) {
    validate_mapping(base,length);
    regions_.emplace(base,Region{std::vector<std::uint8_t>(length,0),access});
    allocated_+=length;
}
void GuestMemory::map_data(Address32 base,std::vector<std::uint8_t> data,Access access) {
    const auto length=data.size();
    validate_mapping(base,length);
    regions_.emplace(base,Region{std::move(data),access});
    allocated_+=length;
}
void GuestMemory::unmap(Address32 base) {
    auto it=regions_.find(base);
    if (it==regions_.end()) throw std::runtime_error("Unknown memory mapping");
    allocated_-=it->second.bytes.size();
    regions_.erase(it);
}
void GuestMemory::validate_access(Address32 address,std::size_t length,bool writing) const {
    check_range(address,length);
    std::uint64_t pos=address;
    auto remaining=length;
    while (remaining) {
        auto it=regions_.upper_bound(static_cast<Address32>(pos));
        if (it==regions_.begin()) throw std::runtime_error("Unmapped guest address");
        --it;
        const auto offset=pos-it->first;
        if (offset>=it->second.bytes.size()) throw std::runtime_error("Unmapped guest address");
        if (writing && it->second.access!=Access::read_write)
            throw std::runtime_error("Write to read-only guest memory");
        const auto n=std::min<std::size_t>(remaining,it->second.bytes.size()-offset);
        pos+=n; remaining-=n;
    }
}
std::vector<std::uint8_t> GuestMemory::read(Address32 address,std::size_t length) const {
    validate_access(address,length,false);
    std::vector<std::uint8_t> out(length);
    std::size_t copied=0;
    while (copied<length) {
        const auto pos=std::uint64_t(address)+copied;
        auto it=std::prev(regions_.upper_bound(static_cast<Address32>(pos)));
        const auto off=pos-it->first;
        const auto n=std::min<std::size_t>(length-copied,it->second.bytes.size()-off);
        std::copy_n(it->second.bytes.begin()+static_cast<std::ptrdiff_t>(off),
                    n,out.begin()+static_cast<std::ptrdiff_t>(copied));
        copied+=n;
    }
    return out;
}
void GuestMemory::write(Address32 address,const std::vector<std::uint8_t>& data) {
    // Preflight every region, so a failed multi-region write is atomic.
    validate_access(address,data.size(),true);
    std::size_t copied=0;
    while (copied<data.size()) {
        const auto pos=std::uint64_t(address)+copied;
        auto it=std::prev(regions_.upper_bound(static_cast<Address32>(pos)));
        const auto off=pos-it->first;
        const auto n=std::min<std::size_t>(data.size()-copied,it->second.bytes.size()-off);
        std::copy_n(data.begin()+static_cast<std::ptrdiff_t>(copied),n,
                    it->second.bytes.begin()+static_cast<std::ptrdiff_t>(off));
        copied+=n;
    }
}
std::uint8_t GuestMemory::read8(Address32 a) const {return read(a,1)[0];}
std::uint16_t GuestMemory::read16(Address32 a) const {
    const auto b=read(a,2);
    return static_cast<std::uint16_t>(std::uint16_t(b[0])|(std::uint16_t(b[1])<<8));
}
std::uint32_t GuestMemory::read32(Address32 a) const {
    const auto b=read(a,4);
    return std::uint32_t(b[0])|(std::uint32_t(b[1])<<8)|
           (std::uint32_t(b[2])<<16)|(std::uint32_t(b[3])<<24);
}
void GuestMemory::write8(Address32 a,std::uint8_t v) {write(a,{v});}
void GuestMemory::write16(Address32 a,std::uint16_t v) {
    write(a,{static_cast<std::uint8_t>(v),static_cast<std::uint8_t>(v>>8)});
}
void GuestMemory::write32(Address32 a,std::uint32_t v) {
    write(a,{static_cast<std::uint8_t>(v),static_cast<std::uint8_t>(v>>8),
             static_cast<std::uint8_t>(v>>16),static_cast<std::uint8_t>(v>>24)});
}
}
