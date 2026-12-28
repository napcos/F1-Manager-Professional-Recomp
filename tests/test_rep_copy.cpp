#include "recomp/cpu.hpp"
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_data(0x1000,{1,2,3,4,5,6,7,8,9},Access::read_only);
    m.map_zero(0x2000,9,Access::read_write);
    m.map_zero(0x3000,4,Access::read_write);
    CpuState c;
    c.set_selector(Segment::ds,8);
    c.set_selector(Segment::es,16);
    c.es_window={8,0x1000,8};
    c.alternate_es_window={16,0x2000,8};
    c.set(Register::ecx,2);
    c.set(Register::ebx,0x3000);
    c.eflags|=flag::cf;
    translated(c,m,4);
    if(m.read(0x1000,9)!=m.read(0x2000,9) || !c.has(flag::cf) ||
       m.read32(0x3000)!=1 || c.get(Register::esi)!=9 || c.get(Register::edi)!=9) return 1;
    c.set(Register::ecx,2);
    c.set(Register::esi,4);
    c.set(Register::edi,0);
    try {translated(c,m,5);}
    catch(const std::runtime_error&) {
        return c.get(Register::ecx)==1 && c.get(Register::edi)==4 &&
               c.get(Register::esi)==8 && m.read32(0x3000)==1?0:1;
    }
    return 1;
}
