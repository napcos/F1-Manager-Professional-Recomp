#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    for(unsigned byte=0;byte<256;++byte) {
        CpuState c;
        c.set(Register::eax,0xabcdef00u|byte);
        c.eflags|=flag::df;
        const auto diff=(byte-0x61u)&255u;
        const auto sum=(diff+0x41u)&255u;
        const auto result=translated(c,m,1);
        if(result!=(0xabcdef00u|sum) || c.get(Register::edx)!=diff ||
           c.has(flag::cf)!=(diff+0x41u>255) || c.has(flag::zf)!=(sum==0) ||
           c.has(flag::sf)!=(sum>=128) || c.has(flag::of)!=(diff<128 && sum>=128) ||
           !c.has(flag::df))
            throw std::runtime_error("AL immediate arithmetic mismatch");
    }
}
