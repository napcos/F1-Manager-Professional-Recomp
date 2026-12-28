#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_zero(0x1000,0x100,Access::read_write);
    CpuState c;
    c.set(Register::esp,0x1100);
    c.set(Register::ebp,0xabcdef01);
    c.set(Register::eax,0x1234fe00);
    c.set(Register::ecx,0xffffffff);
    c.eflags=0x8d7;
    // ENTER 132,0 / MOVZX ECX,AH / store CL at [ESP] / MOVZX EAX,[EBP-132] / LEAVE
    if(translated(c,m,1)!=254 || c.get(Register::ecx)!=254 ||
       c.get(Register::esp)!=0x1100 || c.get(Register::ebp)!=0xabcdef01 ||
       m.read32(0x10fc)!=0xabcdef01 || m.read8(0x1078)!=254 || c.eflags!=0x8d7)
        throw std::runtime_error("Incorrect frame or zero extension");
    c.set(Register::esp,0x1000);
    try { translated(c,m,1); }
    catch(const std::runtime_error&) {
        if(c.get(Register::esp)==0x1000 && c.get(Register::ebp)==0xabcdef01) return 0;
    }
    throw std::runtime_error("Failed frame push changed registers");
}
