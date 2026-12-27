#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
void check(bool ok) {if(!ok) throw std::runtime_error("Dword store mismatch");}
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_zero(0x1000,9,Access::read_write);
    CpuState c;
    c.es_window={8,0x1000,8};
    c.set_selector(Segment::es,8);
    c.set(Register::eax,0x1122334fu);
    c.set(Register::ecx,2);
    c.set(Register::esp,0x2000);
    c.set(Register::edi,5);
    c.eflags|=flag::df;
    bool stopped=false;
    try {translated(c,m,3);}
    catch(const GuestCall& event) {
        stopped=true;
        check(event.target_offset==25 && event.next_offset==9);
    }
    check(stopped && c.get(Register::esp)==0x2000 && c.get(Register::ecx)==0);
    check(m.read32(0x1001)==0x11223340 && m.read32(0x1005)==0x11223340);
    c.eflags&=~flag::df;
    c.set(Register::edi,2);
    c.set(Register::ecx,2);
    c.set(Register::eax,0);
    bool fault=false;
    try {translated(c,m,3);} catch(const GuestCall&) {throw;}
    catch(const std::runtime_error&) {fault=true;}
    check(fault && c.get(Register::edi)==6 && c.get(Register::ecx)==1);
    check(m.read32(0x1002)==0 && m.read8(0x1006)==0x33);
}
