#include "recomp/cpu.hpp"
#include <stdexcept>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    GuestMemory m;
    m.map_zero(0x1000,8,Access::read_write);
    CpuState c;
    c.set(Register::esp,0x1006);
    c.set(Register::edx,0x027f);
    c.set(Register::ebx,0xabcd1234);
    c.set(Register::eax,0x12340000);
    c.eflags=0xed6;
    m.write32(0x1000,0xaaaaaaaa);
    m.write32(0x1004,0xbbbbbbbb);
    // Compare positive infinity against negative infinity, then exchange BX.
    if(translated(c,m,1)!=0x12340004 || c.eflags!=0xe02 ||
       c.get(Register::esp)!=0x1006 || c.get(Register::ebx)!=0xabcd027f ||
       c.get(Register::ecx)!=0x1234 || c.fpu.control_word()!=0x027f ||
       c.fpu.tag_word()!=0xffff || m.read32(0x1000)!=0xaaaaaaaa ||
       m.read32(0x1004)!=0xbbbb1234)
        throw std::runtime_error("Incorrect translated x87 comparison");
    auto& f=c.fpu;
    f.reset();
    f.push({1ull<<63,0x3fff});
    f.push({});
    f.set_control_word(0x037b);
    try { f.divide_pop(); throw std::runtime_error("Expected division trap"); }
    catch(const std::domain_error&) {}
    if(f.top()!=6 || f.status_word()!=0x3000 || f.st(1).sign_exponent!=0x3fff)
        throw std::runtime_error("Division changed state on failure");
    f.set_control_word(0x037f);
    f.divide_pop();
    f.push({1ull<<63,0xffff});
    f.compare_pop_twice();
    if(f.status_word()!=0x104) throw std::runtime_error("Expected less");
    f.push({});
    f.push({0,0x8000});
    f.compare_pop_twice();
    if(f.status_word()!=0x4004) throw std::runtime_error("Expected equal zeros");
}
