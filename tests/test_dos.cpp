#include "recomp/dos.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
namespace {
void check(bool ok) {if(!ok) throw std::runtime_error("DOS fragment mismatch");}
}
int main() {
    GuestMemory m;
    m.map_zero(0x1000,7,Access::read_write);
    for(unsigned request:{0u,1u,2u}) {
        CpuState c;
        c.set(Register::eax,0xabcd3000u+request);
        c.set(Register::ebx,0x1234ffffu);
        c.set(Register::ecx,0xfedcffffu);
        c.eflags|=flag::cf;
        const dos::Version version{6,22,255,8};
        check(!dos::reply_version(c,GuestInterrupt(0x31,0),version));
        try {translated(c,m,1); throw std::runtime_error("Expected INT");}
        catch(const GuestInterrupt& e) {
            check(e.vector==0x21 && e.next_offset==36);
            check(c.has(flag::interrupt_enable) && c.has(flag::cf));
            check(m.read8(0x1000)==request && m.read16(0x1001)==0x3000u+request);
            check(m.read32(0x1003)==0xabcd3000u+request);
            check(dos::reply_version(c,e,version)==(request<2));
            if(request<2) {
                check(c.get(Register::eax)==0xabcd1606u);
                check(c.get(Register::ebx)==(request?0x12340800u:0x1234ff00u));
                check(c.get(Register::ecx)==0xfedc0000u);
            } else {
                check(c.get(Register::eax)==0xabcd3002u);
                check(c.get(Register::ebx)==0x1234ffffu && c.get(Register::ecx)==0xfedcffffu);
            }
            check(c.has(flag::cf) && !dos::reply_version(c,e,version));
        }
    }
}
