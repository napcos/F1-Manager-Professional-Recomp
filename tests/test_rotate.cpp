#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_zero(0x1000,1,Access::read_write);
    for(unsigned count=0;count<64;++count) {
        CpuState c;
        c.set(Register::ebx,0x1000);
        c.set(Register::eax,0xabcd8000u);
        c.set(Register::edx,0x12340002u);
        c.set(Register::ecx,count);
        const auto x=0x80000005u;
        c.set(Register::esi,x);
        c.eflags|=flag::zf;
        m.write8(0x1000,0x81);
        // ROL supplies CF to RCL AH, which supplies CF to RCR DX.
        // ROR ESI,CL preserves the last carry when the masked count is zero.
        const unsigned n=count&31;
        const auto expected=(x>>n)|(x<<((32-n)&31));
        if(translated(c,m,1)!=0xabcd0100u || m.read8(0x1000)!=3 ||
           c.get(Register::edx)!=0x12348001u || c.get(Register::esi)!=expected ||
           c.has(flag::cf)!=(n!=0 && (expected>>31)!=0) || !c.has(flag::zf))
            throw std::runtime_error("Rotate or carry mismatch");
    }
}
