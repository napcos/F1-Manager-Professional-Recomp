#include "recomp/x86.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace recomp::x86 {
std::vector<Instruction> scan(const std::vector<std::uint8_t>& bytes,
    std::uint32_t base, const Decoder& decoder, std::size_t limit) {
    if (!decoder) throw std::invalid_argument("No instruction decoder");
    if (bytes.size()>std::uint64_t(std::numeric_limits<std::uint32_t>::max())-base+1)
        throw std::runtime_error("Buffer exceeds 32-bit address space");
    std::vector<Instruction> result;
    std::size_t offset=0;
    while (offset<bytes.size()) {
        if (result.size()>=limit) throw std::runtime_error("Instruction limit exceeded");
        const auto available=std::min<std::size_t>(15,bytes.size()-offset);
        auto instruction=decoder(bytes.data()+offset,available);
        if (!instruction || instruction->length==0 || instruction->length>available ||
            instruction->mnemonic.empty())
            throw std::runtime_error("Invalid or truncated instruction at offset "+std::to_string(offset));
        const auto length=instruction->length;
        result.push_back({static_cast<std::uint32_t>(base+offset),std::move(*instruction)});
        offset+=length;
    }
    return result;
}
std::vector<std::uint8_t> parse_hex(const std::string& text) {
    std::vector<std::uint8_t> result;
    int high=-1;
    for (const unsigned char c:text) {
        if (c==' '||c=='\t'||c=='\n'||c=='\r') {
            if (high!=-1) throw std::invalid_argument("Whitespace splits a byte");
            continue;
        }
        int nibble=-1;
        if(c>='0'&&c<='9') nibble=c-'0';
        else if(c>='a'&&c<='f') nibble=c-'a'+10;
        else if(c>='A'&&c<='F') nibble=c-'A'+10;
        if(nibble<0) throw std::invalid_argument("Invalid hexadecimal byte");
        if(high<0) high=nibble;
        else {
            if(result.size()>=1024*1024) throw std::runtime_error("Input exceeds one MiB");
            result.push_back(static_cast<std::uint8_t>((high<<4)|nibble));
            high=-1;
        }
    }
    if(high!=-1) throw std::invalid_argument("Incomplete hexadecimal byte");
    return result;
}
}
