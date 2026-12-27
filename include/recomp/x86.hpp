#pragma once
#include "recomp/host.hpp"
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace recomp::x86 {
enum class Flow { next, conditional, jump, call, ret, stop };
struct Decoded {
    std::size_t length;
    std::string mnemonic;
    Flow flow=Flow::next;
    std::optional<std::int32_t> displacement=std::nullopt;
    bool wrap16=false;
};
struct Instruction {
    std::uint32_t address;
    Decoded decoded;
};
using Decoder = std::function<std::optional<Decoded>(const std::uint8_t*, std::size_t)>;
enum class EdgeKind { fallthrough, branch, call };
struct Edge { EdgeKind kind; std::optional<std::uint32_t> target; };
struct Block {
    std::uint32_t address;
    std::vector<Instruction> instructions;
    std::vector<Edge> edges;
};
std::vector<Block> analyze(const std::vector<std::uint8_t>& bytes,
    std::uint32_t base, const Decoder& decoder, std::size_t limit=100000);

// Linear analysis of an explicitly selected byte buffer, not code discovery.
std::vector<Instruction> scan(const std::vector<std::uint8_t>& bytes,
    std::uint32_t base, const Decoder& decoder, std::size_t limit=100000);
// Parse whitespace-separated or contiguous hexadecimal bytes.
std::vector<std::uint8_t> parse_hex(const std::string& text);
// Available only when linked with the optional Zydis 4 backend.
Decoder make_zydis32_decoder();
}
