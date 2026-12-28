#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_data(0x2000,{9,7,5,0},Access::read_only);
    m.map_zero(0x3000,8,Access::read_write);
    CpuState c;
    c.set(Register::esp,0x3008);
    c.set_selector(Segment::fs,0x48);
    c.set_selector(Segment::gs,0x50);
    c.set_selector(Segment::es,0x60);
    c.es_window={0x60,0x2000,3};
    // Save FS/GS, overwrite both selectors, scan ES until zero and
    // verify the last byte against DL. The near jump skips an INC.
    if(translated(c,m,40)!=4 || c.get(Register::esp)!=0x3008 ||
       c.selector(Segment::fs)!=0x48 || c.selector(Segment::gs)!=0x50 ||
       m.read32(0x3004)!=0x48 || m.read32(0x3000)!=0x50 || !c.has(flag::zf))
        throw std::runtime_error("Segment loop or selector restore failed");
    c.set(Register::eax,0);
    c.es_window.limit=2;
    try { translated(c,m,40); }
    catch(const std::runtime_error&) {
        if(c.get(Register::eax)==3) return 0;
    }
    throw std::runtime_error("Expected segment bound failure");
}
