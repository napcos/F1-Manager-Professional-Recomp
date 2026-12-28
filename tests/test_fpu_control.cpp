#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_zero(0x1000,8,Access::read_write);
    CpuState c;
    c.set(Register::esp,0x1004);
    c.set(Register::ebx,0x1000);
    c.set(Register::eax,0x1234abcd);
    c.fpu.set_control_word(0x027f);
    c.fpu.push({});
    m.write32(0x1000,0xaaaaaaaa);
    m.write32(0x1004,0xbbbbbbbb);
    if(translated(c,m,1)!=0xcd || m.read32(0x1000)!=0xaaaa027f ||
       m.read32(0x1004)!=0xbbbb037f || c.fpu.tag_word()!=0xffff ||
       c.fpu.status_word()!=0 || c.get(Register::esp)!=0x1004)
        throw std::runtime_error("Incorrect x87 control state or store width");
}
