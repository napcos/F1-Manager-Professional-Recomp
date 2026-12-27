#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
void check(bool value) {if(!value) throw std::runtime_error("Scan mismatch");}
int main() {
    GuestMemory m;
    m.map_data(0x1000,{7,7,9,7,0,0},Access::read_write);
    CpuState c;
    c.alternate_es_window={8,0x1000,5};
    c.set_selector(Segment::es,8);
    c.set_selector(Segment::ds,0x1234);
    c.set(Register::ecx,4);
    c.eflags|=flag::df;
    translated(c,m,4);
    check(c.get(Register::ecx)==1 && c.get(Register::edi)==3 && !c.has(flag::zf));
    check(m.read16(0x1004)==0x1234 && !c.has(flag::df));
    c.eflags|=flag::df;
    std::size_t budget=1;
    c.set(Register::ecx,3);
    try {repe_scasb(c,m,budget); check(false);}
    catch(const std::runtime_error&) {check(budget==0 && c.get(Register::ecx)==2);}
    check(c.get(Register::edi)==2 && c.has(flag::zf));
    c.set(Register::ecx,0);
    c.set(Register::edi,99);
    repe_scasb(c,m,budget);
    check(c.has(flag::zf) && c.get(Register::edi)==99);
}
