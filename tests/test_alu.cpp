#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
namespace {
void check(bool ok) {if(!ok) throw std::runtime_error("Unexpected ALU result");}
void fault(CpuState& c,GuestMemory& m) {
    const auto flags=c.eflags;
    try {translated(c,m,1);}
    catch(const std::runtime_error&) {
        check(c.eflags==flags && c.get(Register::eax)==1);
        return;
    }
    throw std::runtime_error("Missing ALU fault");
}
}
int main() {
    CpuState c;
    c.set(Register::ebx,0x1000);
    c.set(Register::ecx,2);
    c.set(Register::eax,1);
    c.eflags|=flag::cf|flag::of|flag::df;
    GuestMemory m;
    fault(c,m);
    m.map_zero(0x1004,4,Access::read_only);
    fault(c,m);
    check(m.read32(0x1004)==0);
    m.unmap(0x1004);
    m.map_zero(0x1004,2,Access::read_write);
    m.map_zero(0x1006,2,Access::read_only);
    fault(c,m);
    check(m.read32(0x1004)==0);

    for(auto base:{0x1000u,0xfffffffcu}) {
        GuestMemory data;
        c.set(Register::ebx,base);
        data.map_zero(base+4u,8,Access::read_write);
        for(auto x:{0u,1u,0x7fffffffu,0x80000000u,0xffffffffu}) {
            c.set(Register::eax,x);
            data.write32(base+4u,7);
            data.write32(base+8u,x);
            check(translated(c,data,1)==7u+2u*x);
            check(data.read32(base+4u)==7u+x);
            check(data.read32(base+8u)==((x+1u)^0x12345678u));
            check(c.get(Register::edx)==base+4u);
            check(c.has(flag::zf)==(x==0) && c.has(flag::df));
        }
    }
}
