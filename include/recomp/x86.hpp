#pragma once
#include "recomp/host.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace recomp::x86 {
struct Decoded {
    std::size_t length;
    std::string mnemonic;
};
struct Instruction {
    std::uint32_t address;
    Decoded decoded;
};
using Decoder = std::function<std::optional<Decoded>(const std::uint8_t*, std::size_t)>;

// Linear analysis of an explicitly selected byte buffer, not code discovery.
std::vector<Instruction> scan(const std::vector<std::uint8_t>& bytes,
    std::uint32_t base, const Decoder& decoder, std::size_t limit=100000);
// Parse whitespace-separated or contiguous hexadecimal bytes.
std::vector<std::uint8_t> parse_hex(const std::string& text);
// Available only when linked with the optional Zydis 4 backend.
Decoder make_zydis32_decoder();
}
