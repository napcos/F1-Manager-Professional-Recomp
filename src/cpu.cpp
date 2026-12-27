#include "recomp/cpu.hpp"
#include <stdexcept>

namespace recomp::x86 {
namespace {
std::size_t index(Register reg) {
    auto i=static_cast<unsigned>(reg);
    if (i>=8) throw std::invalid_argument("Invalid register");
    return i;
}
void check_byte(Register reg) {
    if (index(reg)>=4) throw std::invalid_argument("No legacy byte register");
}
unsigned bits(Width width) {
    switch (width) {
        case Width::byte:return 8;
        case Width::word:return 16;
        case Width::dword:return 32;
    }
    throw std::invalid_argument("Invalid operand width");
}
std::uint32_t mask(unsigned n) {return static_cast<std::uint32_t>((std::uint64_t{1}<<n)-1);}
std::int64_t signed_value(std::uint32_t v,unsigned n) {
    const auto sign=std::uint64_t{1}<<(n-1);
    return (v&sign)?std::int64_t(v)-(std::int64_t{1}<<n):std::int64_t(v);
}
bool parity(std::uint32_t v) {
    v&=0xff;
    v^=v>>4;v^=v>>2;v^=v>>1;
    return (v&1)==0;
}
std::uint32_t common_flags(std::uint32_t value,unsigned n) {
    std::uint32_t f=0;
    if (!value) f|=flag::zf;
    if (value&(std::uint32_t{1}<<(n-1))) f|=flag::sf;
    if (parity(value)) f|=flag::pf;
    return f;
}
void commit(CpuState& c,std::uint32_t flags,std::uint32_t update) {
    c.eflags=(c.eflags&~update)|(flags&update)|2u;
}
bool outside_signed(std::int64_t value,unsigned n) {
    const auto limit=std::int64_t{1}<<(n-1);
    return value < -limit || value >= limit;
}
}
std::uint32_t CpuState::get(Register reg) const {return regs_[index(reg)];}
void CpuState::set(Register reg,std::uint32_t v) {regs_[index(reg)]=v;}
std::uint16_t CpuState::low16(Register reg) const {return static_cast<std::uint16_t>(get(reg));}
void CpuState::set_low16(Register reg,std::uint16_t v) {set(reg,(get(reg)&0xffff0000u)|v);}
std::uint8_t CpuState::low8(Register reg) const {check_byte(reg);return static_cast<std::uint8_t>(get(reg));}
void CpuState::set_low8(Register reg,std::uint8_t v) {check_byte(reg);set(reg,(get(reg)&0xffffff00u)|v);}
std::uint8_t CpuState::high8(Register reg) const {check_byte(reg);return static_cast<std::uint8_t>(get(reg)>>8);}
void CpuState::set_high8(Register reg,std::uint8_t v) {check_byte(reg);set(reg,(get(reg)&0xffff00ffu)|(std::uint32_t(v)<<8));}

std::uint32_t add(CpuState& c,Width w,std::uint32_t left,std::uint32_t right,bool carry) {
    const auto n=bits(w);
    const auto m=mask(n);
    const auto a=left&m,b=right&m;
    const auto sum=std::uint64_t(a)+b+unsigned(carry);
    const auto r=static_cast<std::uint32_t>(sum)&m;
    auto f=common_flags(r,n);
    if (sum>m) f|=flag::cf;
    if ((a&15)+(b&15)+unsigned(carry)>15) f|=flag::af;
    if (outside_signed(signed_value(a,n)+signed_value(b,n)+unsigned(carry),n)) f|=flag::of;
    commit(c,f,flag::arithmetic);
    return r;
}
std::uint32_t sub(CpuState& c,Width w,std::uint32_t left,std::uint32_t right,bool borrow) {
    const auto n=bits(w);
    const auto m=mask(n);
    const auto a=left&m,b=right&m;
    const auto rhs=std::uint64_t(b)+unsigned(borrow);
    const auto r=static_cast<std::uint32_t>(std::uint64_t(a)-rhs)&m;
    auto f=common_flags(r,n);
    if (std::uint64_t(a)<rhs) f|=flag::cf;
    if ((a&15)<(b&15)+unsigned(borrow)) f|=flag::af;
    if (outside_signed(signed_value(a,n)-signed_value(b,n)-unsigned(borrow),n)) f|=flag::of;
    commit(c,f,flag::arithmetic);
    return r;
}
std::uint32_t logic(CpuState& c,Width w,Logic op,std::uint32_t a,std::uint32_t b) {
    const auto n=bits(w);
    std::uint32_t r=0;
    switch(op) {
        case Logic::bit_and:r=a&b;break;
        case Logic::bit_or:r=a|b;break;
        case Logic::bit_xor:r=a^b;break;
        default:throw std::invalid_argument("Invalid logical operation");
    }
    r&=mask(n);
    commit(c,common_flags(r,n),flag::cf|flag::of|flag::zf|flag::sf|flag::pf);
    return r;
}
std::uint32_t inc(CpuState& c,Width w,std::uint32_t value) {
    const auto cf=c.eflags&flag::cf;
    const auto r=add(c,w,value,1);
    commit(c,cf,flag::cf);
    return r;
}
std::uint32_t dec(CpuState& c,Width w,std::uint32_t value) {
    const auto cf=c.eflags&flag::cf;
    const auto r=sub(c,w,value,1);
    commit(c,cf,flag::cf);
    return r;
}
void push32(CpuState& c,GuestMemory& m,std::uint32_t value) {
    const auto next=c.get(Register::esp)-std::uint32_t{4};
    m.write32(next,value);
    c.set(Register::esp,next);
}
std::uint32_t pop32(CpuState& c,const GuestMemory& m) {
    const auto sp=c.get(Register::esp);
    const auto value=m.read32(sp);
    c.set(Register::esp,sp+std::uint32_t{4});
    return value;
}
}
