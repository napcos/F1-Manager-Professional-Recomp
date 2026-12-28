#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);

int main() {
    // CALL [EBX + ECX*4 - 4] must read the table on every invocation.
    GuestMemory m;
    m.map_zero(0x1000,16,Access::read_write);
    CpuState c;
    c.set(Register::esp,0x1010);
    c.set(Register::ebx,0x1000);
    c.set(Register::ecx,2);
    m.write32(0x100c,0xdeadbeef);
    for(auto destination:{0x12345678u,0xffffffffu,0u}) {
        m.write32(0x1004,destination);
        try { translated(c,m,1); }
        catch(const GuestIndirectCall& call) {
            if(call.target_address==destination && call.next_offset==4 &&
               c.get(Register::esp)==0x1010 && m.read32(0x100c)==0xdeadbeef)
                continue;
        }
        throw std::runtime_error("Incorrect memory call boundary");
    }
}
