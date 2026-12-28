#include "recomp/cpu.hpp"
#include "recomp/x87_math.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
static void check(bool ok) {
    if(!ok) throw std::logic_error("Incorrect binary64 operation");
}
int main() {
    using x87::from_binary64;
    const auto tiny=from_binary64(1);
    check(tiny.significand==(1ull<<63) && tiny.sign_exponent==16383-1074);
    check(from_binary64(1ull<<63).sign_exponent==0x8000);
    check(from_binary64(0xfff0000000000000ull).sign_exponent==0xffff);
    const auto largest=from_binary64(0x7fefffffffffffffull);
    check(largest.sign_exponent==16383+1023 && largest.significand==0xfffffffffffff800ull);
    GuestMemory m;
    m.map_zero(0x1000,32,Access::read_write);
    CpuState c;
    c.set(Register::ebx,0x1000);
    // Compare 10 - (12 / 3) * 3 with three different operands.
    m.write32(0x1004,0x40240000);
    m.write32(0x100c,0x40280000);
    m.write32(0x1014,0x40080000);
    for(auto hi:{0xc0000000u,0xbff00000u,0xc0080000u}) {
        m.write32(0x101c,hi);
        const auto status=translated(c,m,1);
        check(status==(hi==0xc0000000u?0x4000u:hi==0xbff00000u?0x100u:0u));
        check(c.fpu.top()==0 && c.fpu.tag_word()==0xffff);
    }
    m.write32(0x101c,0x7ff80000);
    try {translated(c,m,1);check(false);}
    catch(const std::domain_error&) {}
    check(c.fpu.top()==7 && x87::to_integer(c.fpu.st(0))==-2);
}
