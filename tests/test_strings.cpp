#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
void check(bool ok) {if(!ok) throw std::runtime_error("String transfer mismatch");}
int main() {
    GuestMemory m;
    m.map_data(0x1000,{1,2,3,4},Access::read_only);
    m.map_zero(0x2000,6,Access::read_write);
    CpuState c;
    c.es_window={8,0x1000,3};
    c.alternate_es_window={16,0x2000,5};
    c.set_selector(Segment::ds,8);
    c.set_selector(Segment::es,16);
    c.set(Register::ecx,3);
    c.set(Register::eax,7);
    c.eflags|=flag::cf;
    translated(c,m,6);
    check(m.read(0x2000,6)==std::vector<std::uint8_t>{1,2,3,4,7,7});
    check(c.get(Register::edi)==6 && c.get(Register::esi)==4 && c.has(flag::cf));
    c.set(Register::edi,5);
    c.set(Register::esi,3);
    c.set(Register::ecx,5);
    c.eflags|=flag::df;
    bool fault=false;
    try {translated(c,m,9);} catch(const std::runtime_error&) {fault=true;}
    check(fault && c.get(Register::ecx)==1 && c.get(Register::edi)==1);
    check(c.get(Register::esi)==0xffffffffu && m.read32(0x2002)==0x04030201);
    c.set_selector(Segment::ds,16);
    c.set(Register::edi,1);
    c.set(Register::esi,0);
    c.set(Register::ecx,4);
    c.eflags&=~flag::df;
    std::size_t budget=3;
    fault=false;
    try {string_store(c,m,budget,true,true);} catch(const std::runtime_error&) {fault=true;}
    check(fault && c.get(Register::ecx)==1 && m.read32(0x2000)==0x01010101);
}
