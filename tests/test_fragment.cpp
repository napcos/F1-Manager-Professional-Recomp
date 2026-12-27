#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    for(unsigned x:{0u,1u}) {
        CpuState c;
        c.eflags|=flag::interrupt_enable;
        c.set(Register::eax,x);
        try {translated(c,m,1); throw std::runtime_error("Expected branch");}
        catch(const GuestBranch& b) {
            if(b.target_offset!=(x?14u:7u) || c.has(flag::interrupt_enable) ||
               c.has(flag::zf)!=(x==0) || c.get(Register::eax)!=x)
                throw std::runtime_error("Wrong fragment exit");
        }
    }
}
