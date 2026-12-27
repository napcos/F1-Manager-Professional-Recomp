#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    for(auto x:{0u,1u,0x80000000u,0xffffffffu}) {
        CpuState c;
        c.set(Register::eax,x);
        c.set(Register::ebx,0xfffffffeu);
        c.set(Register::ecx,0xffffffffu);
        const auto product=std::uint64_t{x}*0xfffffffeu;
        if(translated(c,m,1)!=product/0xffffffffu ||
           c.get(Register::edx)!=product%0xffffffffu)
            throw std::runtime_error("Incorrect EDX:EAX division");
    }
}
