#include "recomp/cpu.hpp"
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_data(0x1000,{1,2,3,4,5,6,7,8},Access::read_only);
    m.map_zero(0x2000,8,Access::read_write);
    CpuState c;
    c.set_selector(Segment::ds,8);
    c.set_selector(Segment::es,16);
    c.es_window={8,0x1000,7};
    c.alternate_es_window={16,0x2000,7};
    c.set(Register::ecx,9);
    c.set(Register::esi,4);
    c.set(Register::edi,4);
    c.eflags|=flag::df;
    translated(c,m,1);
    if(c.get(Register::ecx)!=9 || c.get(Register::esi)!=0 || c.get(Register::edi)!=0 ||
       m.read32(0x2000)!=0 || m.read32(0x2004)!=0x08070605) return 1;
    c.eflags&=~flag::df;
    c.set(Register::ecx,0);
    translated(c,m,1);
    if(m.read(0x2000,8)!=m.read(0x1000,8) || c.get(Register::ecx)) return 1;
    c.alternate_es_window.limit=6;
    try { translated(c,m,1); }
    catch(const std::runtime_error&) {
        return c.get(Register::esi)==4 && c.get(Register::edi)==4?0:1;
    }
    return 1;
}
