#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
namespace {
void check(bool ok) {if(!ok) throw std::runtime_error("Selector slot mismatch");}
}
int main() {
    GuestMemory m;
    m.map_data(0x1000,{1,2,3,4},Access::read_only);
    CpuState c;
    c.set_selector(Segment::cs,8);
    c.set_selector(Segment::es,16);
    c.set_selector(Segment::ds,24);
    c.cs_window={8,0x1000,3};
    c.es_window={16,0x1000,3};
    for(int mode=0;mode<2;++mode) {
        if(mode) c.bind_ds_slot(m,0x1000);
        bool failed=false;
        try {translated(c,m,1);} catch(const std::runtime_error&) {failed=true;}
        check(failed && c.selector(Segment::ds)==24);
    }
    c.bind_ds_slot(m,0x1002);
    translated(c,m,1);
    check(c.selector(Segment::ds)==24 && m.read32(0x1000)==0x04030201);
    c.saved_ds.reset();
    c.restore_ds(m,2);
    check(c.selector(Segment::ds)==0x0403);
    c.cs_window.limit=2;
    try {c.restore_ds(m,2);} catch(const std::runtime_error&) {return 0;}
    throw std::runtime_error("Missing CS bounds check");
}
