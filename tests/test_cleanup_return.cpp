#include "recomp/dispatch.hpp"
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_zero(0x1000,32,Access::read_write);
    CpuState c;
    c.set(Register::esp,0x1020);
    c.set(Register::edi,0x1000);
    c.ds_window=CpuState::Window{8,0x9000,0xff};
    c.set(Register::eax,0x12340001);
    FragmentTable table{
        {0x400,[](CpuState& s,GuestMemory& mem,std::size_t)->Address32 {
            push32(s,mem,0xfeed);
            throw GuestCall(0x100,5);
        }},
        {0x500,translated},
        {0x405,[](CpuState& s,GuestMemory&,std::size_t){return s.get(Register::esp);}}
    };
    if(dispatch(table,0x400,c,m,3,1)!=0x1020 || c.get(Register::ecx)!=0xffffffff ||
       c.get(Register::eax)!=0x12340081 || m.read16(0x1002)!=0x81 || m.read32(0x101c)!=0xfeed) return 1;
    table[0x500]=[](CpuState& s,GuestMemory& mem,std::size_t budget) {
        mem.write32(s.get(Register::esp),0);
        return translated(s,mem,budget);
    };
    try { dispatch(table,0x400,c,m,3,1); }
    catch(const std::runtime_error&) {return c.get(Register::esp)==0x1018?0:1;}
    return 1;
}
