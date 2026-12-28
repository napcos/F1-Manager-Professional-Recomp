#include "recomp/dispatch.hpp"
#include "recomp/dos.hpp"
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    CpuState c;
    c.set(Register::ecx,0x12340000);
    c.set(Register::edx,0x56780000);
    c.eflags|=flag::cf;
    FragmentTable table{{0x100,translated},{0x105,[](CpuState& s,GuestMemory&,std::size_t) {
        return s.get(Register::edx);
    }}};
    auto clock=[](CpuState& s,const GuestInterrupt& e){return dos::reply_time(s,e,8639999);};
    if(dispatch(table,0x100,c,m,2,1,clock)!=0x56783b63 || c.get(Register::ecx)!=0x1234173b ||
       c.has(flag::cf)) throw std::runtime_error("Time dispatch mismatch");
    if(dos::reply_time(c,GuestInterrupt(0x20,0),0)) throw std::runtime_error("Wrong vector");
    try {
        dos::reply_time(c,GuestInterrupt(0x21,0),8640000);
        return 1;
    } catch(const std::invalid_argument&) {}
    if(c.get(Register::ecx)!=0x1234173b) return 1;
    try { dispatch(table,0x100,c,m,2,1); }
    catch(const GuestInterrupt& e) {return e.vector==0x21 && e.next_offset==5?0:1;}
    return 1;
}
