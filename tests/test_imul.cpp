#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_data(0x1000,{0xfe,0xff,3,0,0,0},Access::read_only);
    for(auto x:{0u,1u,0xffffffffu,0x3fffffffu,0x40000000u,0x80000000u}) {
        CpuState c;
        c.set(Register::ebx,0x1000);
        c.set(Register::eax,x);
        c.set(Register::esi,2);
        c.set(Register::ecx,0x1234aaaau);
        // CX = -2 * -3, EDX = 3 * 256, EAX *= ESI.
        const bool overflow=x>=0x40000000u && x<0xc0000000u;
        if(translated(c,m,1)!=2u*x || c.get(Register::ecx)!=0x12340006u ||
           c.get(Register::edx)!=768 || c.get(Register::esi)!=2 ||
           c.has(flag::cf)!=overflow || c.has(flag::of)!=overflow)
            throw std::runtime_error("IMUL destination, extension or overflow mismatch");
    }
}
