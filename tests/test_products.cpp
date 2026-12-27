#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_data(0x1000,{0xfd,0xff,5,0},Access::read_only);
    for(unsigned divisor:{0u,1u,7u}) {
        CpuState c;
        c.set(Register::esi,0x1000);
        c.set(Register::eax,0xabcd0014u);
        c.set(Register::edx,0x12340000u);
        c.set(Register::ebx,15);
        c.set(Register::ecx,divisor);
        // MUL BL produces AX=300. DIV CL either faults or gives AH:AL=6:42.
        try {
            const auto result=translated(c,m,1);
            // IMUL by -3, then IDIV by 5. 0x062a * -3 = -4734.
            if(divisor!=7 || result!=0xabcdfc4eu || c.get(Register::edx)!=0x1234fffcu)
                throw std::runtime_error("Signed word product or division mismatch");
        } catch(const DivideError&) {
            if(divisor==7 || c.get(Register::eax)!=0xabcd012cu ||
               c.get(Register::edx)!=0x12340000u || !c.has(flag::cf) || !c.has(flag::of))
                throw std::runtime_error("Incorrect state at byte division fault");
        }
    }
}
