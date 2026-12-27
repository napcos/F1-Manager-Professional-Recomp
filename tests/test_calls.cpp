#include "recomp/cpu.hpp"
#include <iostream>
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
namespace {
void check(bool ok) {if(!ok) throw std::runtime_error("Unexpected call result");}
template<class F> void must_fail(F f) {
    try {f();} catch(const std::runtime_error&) {return;}
    throw std::runtime_error("Expected memory failure");
}
}
int main() {
    CpuState c;
    GuestMemory m;
    c.set(Register::ebx,0x1000);
    c.set(Register::ecx,2);
    c.set(Register::esp,0x3000);
    m.map_zero(0x1000,12,Access::read_write);
    // Source is [EBX + ECX*4 - 4]. Destination is [EBX + 8].
    m.write32(0x1004,7);
    must_fail([&]{translated(c,m,8);});
    check(c.get(Register::esp)==0x3000);
    m.map_zero(0x2ff4,12,Access::read_write);
    for(auto x:{0u,1u,7u,0x7fffffffu,0x80000000u,0xffffffffu}) {
        m.write32(0x1004,x);
        const auto result=translated(c,m,5);
        check(result==2u*x+1u && m.read32(0x1008)==result);
        check(c.get(Register::edx)==x && c.get(Register::esp)==0x3000);
        check(m.read32(0x2ffc)==9 && m.read32(0x2ff4)==19);
    }
    c.set(Register::ecx,5);
    must_fail([&]{translated(c,m,8);});
    check(c.get(Register::esp)==0x3000);
    c.set(Register::ecx,2);
    m.unmap(0x1000);
    m.map_zero(0x1000,12,Access::read_only);
    must_fail([&]{translated(c,m,8);});
    check(m.read32(0x1008)==0 && c.get(Register::esp)==0x3000);
    std::cout<<"Nested calls, stack, indexed MOV and fault checks passed\n";
}
