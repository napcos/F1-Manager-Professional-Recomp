#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_data(0x1000,{0x28,0},Access::read_only);
    m.map_data(0x2000,{'A','B','C','D',0},Access::read_only);
    m.map_data(0x3000,{24,0,0,0},Access::read_only);
    CpuState c;
    c.es_window={16,0x1000,1};
    c.ds_window=CpuState::Window{40,0x2000,4};
    c.set_selector(Segment::es,16);
    c.set_selector(Segment::ds,24);
    c.set(Register::esp,0x3000);
    // Load DS through ES, fold case, then consume bytes through the NUL.
    if(translated(c,m,12)!=0x64636200u || c.get(Register::esi)!=5 ||
       c.get(Register::esp)!=0x3004 || c.selector(Segment::ds)!=24 ||
       !c.has(flag::zf)) throw std::runtime_error("Environment scan failed");
    c.set(Register::esi,0);
    c.set(Register::esp,0x3000);
    c.ds_window->limit=3;
    try {translated(c,m,12);}
    catch(const std::runtime_error&) {
        if(c.get(Register::esi)==4 && c.get(Register::esp)==0x3000) return 0;
    }
    throw std::runtime_error("Expected bounded DS fault");
}
