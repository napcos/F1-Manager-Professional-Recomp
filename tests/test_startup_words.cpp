#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_data(0x1000,{0x00,0x01,0x80},Access::read_only);
    CpuState c;
    c.ds_window=CpuState::Window{8,0x1000,2};
    c.set_selector(Segment::ds,8);
    c.set(Register::edx,0x1234fedc);
    c.set(Register::eax,0xffffffff);
    c.set(Register::ecx,0xffffffff);
    c.eflags|=flag::df;
    // Zero-extend DX and an unaligned DS word, then add a wrapping immediate.
    if(translated(c,m,1)!=0 || c.get(Register::ecx)!=0xfedc ||
       !c.has(flag::cf) || !c.has(flag::zf) || c.has(flag::of) || !c.has(flag::df))
        throw std::runtime_error("Word extension or immediate ADD mismatch");
    c.set(Register::ebx,1);
    c.set(Register::eax,0x12345678);
    try {translated(c,m,1);}
    catch(const std::runtime_error&) {
        if(c.get(Register::eax)==0x12345678) return 0;
    }
    throw std::runtime_error("Expected segment fault on second byte");
}
