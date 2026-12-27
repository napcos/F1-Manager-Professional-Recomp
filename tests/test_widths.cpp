#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_zero(0x1000,3,Access::read_write);
    for(unsigned count=0;count<64;++count) {
        CpuState c;
        c.set(Register::eax,0xabcd0002u);
        c.set(Register::ebx,0x1000);
        c.set(Register::ecx,0xbeef0000u);
        c.set(Register::edx,3);
        // ADD AH,AL then store AH. Decrement the unaligned word via CX.
        // SHR AH,1 and SAR word [EBX+1],2 precede SHL EDX,CL.
        m.write16(0x1001,static_cast<std::uint16_t>(0x8001+count));
        if(translated(c,m,1)!=0xabcd4102u || m.read8(0x1000)!=0x82 ||
           c.get(Register::ecx)!=0xbeef8000u+count ||
           m.read16(0x1001)!=0xe000u+(count>>2) ||
           c.get(Register::edx)!=(3u<<(count&31)))
            throw std::runtime_error("Partial register or shift mismatch");
    }
}
