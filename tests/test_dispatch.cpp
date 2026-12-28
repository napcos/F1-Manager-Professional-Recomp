#include "recomp/dispatch.hpp"
using namespace recomp;
using namespace recomp::x86;

static void check(bool ok) {
    if(!ok) throw std::logic_error("Unexpected fragment dispatch state");
}
template<class F> void reject(F run) {
    try {run();} catch(const std::runtime_error&) {return;}
    throw std::logic_error("Expected dispatch failure");
}
int main() {
    CpuState c;
    GuestMemory m;
    m.map_zero(0x1000,32,Access::read_write);
    c.set(Register::esp,0x1020);
    FragmentTable table{
        {0x400,[](CpuState&,GuestMemory&,std::size_t)->Address32 {
            throw GuestIndirectCall(0x900,2);
        }},
        {0x900,[](CpuState&,GuestMemory&,std::size_t)->Address32 {
            throw GuestCall(0xffffff00u,5);
        }},
        {0x800,[](CpuState&,GuestMemory& mem,std::size_t budget) {
            check(budget==12 && mem.read32(0x1018)==0x905 && mem.read32(0x101c)==0x402);
            return 0u;
        }},
        {0x905,[](CpuState&,GuestMemory&,std::size_t)->Address32 {
            throw GuestBranch(0xfffffffbu);
        }},
        {0x402,[](CpuState&,GuestMemory&,std::size_t){return 42u;}}
    };
    auto run=[&]{return dispatch(table,0x400,c,m,6,12);};
    // A branch back to the caller must consume the transition budget.
    reject(run);
    c.set(Register::esp,0x1020);
    table[0x905]=[](CpuState&,GuestMemory&,std::size_t)->Address32 {throw GuestBranch(1);};
    table[0x906]=[](CpuState&,GuestMemory&,std::size_t){return 0u;};
    check(run()==42 && c.get(Register::esp)==0x1020);
    auto target=table.at(0x900);
    table.erase(0x900);
    m.write32(0x101c,0xabcdef);
    reject(run);
    check(c.get(Register::esp)==0x1020 && m.read32(0x101c)==0xabcdef);
    table[0x900]=target;
    table[0x402]=nullptr;
    reject(run);
    check(c.get(Register::esp)==0x1020);
    table[0x402]=table.at(0x906);
    table[0x800]=[](CpuState&,GuestMemory& mem,std::size_t) {
        mem.write32(0x1018,0x402);
        return 0u;
    };
    reject(run);
    check(c.get(Register::esp)==0x1018);
}
