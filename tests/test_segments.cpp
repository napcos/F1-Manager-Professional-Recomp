#include "recomp/dos.hpp"
#include "recomp/dpmi.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
namespace {
void check(bool ok) {if(!ok) throw std::runtime_error("Segment or DPMI mismatch");}
}
int main() {
    CpuState c;
    GuestMemory m;
    const GuestInterrupt query(0x21,0);
    c.set(Register::eax,0xabcdff00u);
    c.set(Register::edx,0x12340077u);
    c.set_selector(Segment::gs,0x20);
    check(!dos::reply_dos4g(c,query,0));
    c.set_low16(Register::edx,0x78);
    check(dos::reply_dos4g(c,query,std::nullopt));
    check(c.get(Register::eax)==0xabcdff00u && c.selector(Segment::gs)==0x20);
    check(dos::reply_dos4g(c,query,0));
    check(c.get(Register::eax)==0xabcdff01u && !c.selector(Segment::gs));
    c.set_low8(Register::eax,0);
    check(dos::reply_dos4g(c,query,0x38));
    check(c.selector(Segment::gs)==0x38);
    c.set_selector(Segment::es,0x40);
    c.set_selector(Segment::ds,0x18);
    c.set(Register::edi,0x1000);
    c.set(Register::ebx,0x76540000u);
    c.set(Register::ecx,0xffffffffu);
    c.eflags|=flag::cf|flag::df;
    m.map_zero(0x1000,2,Access::read_write);
    try {translated(c,m,1); throw std::runtime_error("Expected DPMI request");}
    catch(const GuestInterrupt& e) {
        check(e.vector==0x31 && c.low16(Register::esi)==0x38);
        check(m.read16(0x1000)==0x40 && c.selector(Segment::fs)==0x40);
        check(c.get(Register::ecx)==0x40 && c.get(Register::ebx)==0x76540018u);
        check(!dpmi::reply_base(c,query,{}));
        check(dpmi::reply_base(c,e,{{0x18,0xdeadbeefu}}));
        check(!c.has(flag::cf) && c.has(flag::df));
        check(c.get(Register::ecx)==0xdead && c.get(Register::edx)==0x1234beefu);
        check(dpmi::reply_base(c,e,{}));
        check(c.has(flag::cf) && c.get(Register::eax)==0xabcd8022u);
        check(c.get(Register::ecx)==0xdead && c.get(Register::edx)==0x1234beefu);
    }
}
