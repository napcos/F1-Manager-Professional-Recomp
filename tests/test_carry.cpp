#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_data(0x1000,{0xff,0xff,0xff,0xff},Access::read_only);
    for(unsigned carry:{0u,1u}) {
        CpuState c;
        c.eflags|=carry;
        c.set(Register::ebx,0x1000);
        // ADC EAX,[EBX] propagates carry into SBB ECX,0.
        // AND and OR select bits in ECX. TEST must only update flags.
        const auto result=translated(c,m,1);
        if(result!=(carry?0u:0xffffffffu) || c.get(Register::ecx)!=(carry?0x8fu:0x80u)
           || c.has(flag::zf) || c.has(flag::cf) || !c.has(flag::sf)
           || m.read32(0x1000)!=0xffffffffu || c.get(Register::edx)!=0x2000)
            throw std::runtime_error("Unexpected carry or read-only operand result");
    }
}
