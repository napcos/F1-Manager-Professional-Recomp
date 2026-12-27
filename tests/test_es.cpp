#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_zero(0x1000,8,Access::read_write);
    m.write16(0x1006,0x3456);
    CpuState c;
    c.set_selector(Segment::es,0x20);
    c.set(Register::eax,0xabcd0000u);
    for(auto window:{CpuState::Window{0x20,0x1000,6},CpuState::Window{0x28,0x1000,7},
                     CpuState::Window{0x20,0xfffffff9u,7}}) {
        c.es_window=window;
        try {translated(c,m,1);}
        catch(const std::runtime_error&) {
            if(c.get(Register::eax)==0xabcd0000u) continue;
        }
        throw std::runtime_error("Expected ES fault");
    }
    c.es_window={0x20,0x1000,7};
    if(translated(c,m,1)!=0xabcd3456u || m.read32(0x1000)!=0xabcd3456u)
        throw std::runtime_error("Wrong ES address");
}
