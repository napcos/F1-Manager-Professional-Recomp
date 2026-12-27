#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_zero(0x1000,16,Access::read_write);
    for(auto destination:{0u,0x12345678u,0xffffffffu}) {
        CpuState c;
        c.set_selector(Segment::es,0x20);
        c.set_selector(Segment::ds,0x18);
        c.set(Register::esp,0x1010);
        c.set(Register::ebx,0x1000);
        c.set(Register::ecx,destination);
        m.write8(0x1000,0);
        try {translated(c,m,1);}
        catch(const GuestIndirectCall& call) {
            if(call.target_address==destination && call.next_offset==8 &&
               c.get(Register::esp)==0x100c && c.selector(Segment::es)==0x18 &&
               m.read32(0x100c)==0x20 && m.read8(0x1000)==2) continue;
        }
        throw std::runtime_error("Incorrect register call boundary");
    }
}
