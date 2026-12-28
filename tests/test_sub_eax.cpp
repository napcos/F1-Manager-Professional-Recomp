#include "recomp/cpu.hpp"
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    CpuState c;
    GuestMemory m;
    for(auto x:{0u,149u,150u,151u,0x80000000u,0xffffffffu}) {
        c.set(Register::eax,x);
        c.eflags|=flag::df;
        if(translated(c,m,1)!=x-150u || c.has(flag::cf)!=(x<150u) ||
           c.has(flag::of)!=(x==0x80000000u) || c.has(flag::zf)!=(x==150u) ||
           !c.has(flag::df)) return 1;
    }
}
