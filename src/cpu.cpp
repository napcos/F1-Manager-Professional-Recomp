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
std::uint32_t shift(CpuState& c,Width w,Shift op,std::uint32_t value,unsigned count) {
    const auto n=bits(w);
    const auto m=mask(n);
    const auto sign=std::uint32_t{1}<<(n-1);
    auto r=value&m;
    const auto original=r;
    count&=31u;
    if (op!=Shift::shl && op!=Shift::shr && op!=Shift::sar)
        throw std::invalid_argument("Invalid shift operation");
    if (!count) return r;
    bool cf=false;
    for (unsigned i=0;i<count;++i) {
        switch(op) {
            case Shift::shl:cf=(r&sign)!=0;r=(r<<1)&m;break;
            case Shift::shr:cf=(r&1)!=0;r>>=1;break;
            case Shift::sar:cf=(r&1)!=0;r=(r>>1)|(r&sign);break;
        }
    }
    auto f=common_flags(r,n);
    auto update=flag::zf|flag::sf|flag::pf;
    // CF is undefined for SHL/SHR counts at least as large as the operand.
    if (op==Shift::sar || count<n) {
        update|=flag::cf;
        if(cf) f|=flag::cf;
    }
    if(count==1) {
        update|=flag::of;
        const bool overflow=op==Shift::shl?((r&sign)!=0)!=cf:
                            op==Shift::shr?(original&sign)!=0:false;
        if(overflow) f|=flag::of;
    }
    commit(c,f,update);
    return r;
}
std::uint32_t rotate(CpuState& c,Width w,Rotate op,std::uint32_t value,unsigned count) {
    const auto n=bits(w);
    const auto m=mask(n);
    const auto sign=std::uint32_t{1}<<(n-1);
    auto r=value&m;
    count&=31u;
    if (op!=Rotate::rol && op!=Rotate::ror && op!=Rotate::rcl && op!=Rotate::rcr)
        throw std::invalid_argument("Invalid rotate operation");
    if (!count) return r;
    const bool through=op==Rotate::rcl || op==Rotate::rcr;
    const auto effective=count%(through?n+1:n);
    if(through && !effective) return r;
    bool cf=c.has(flag::cf);
    for(unsigned i=0;i<effective;++i) {
        bool outgoing=false;
        switch(op) {
            case Rotate::rol:outgoing=(r&sign)!=0;r=((r<<1)&m)|unsigned(outgoing);break;
            case Rotate::ror:outgoing=(r&1)!=0;r=(r>>1)|(outgoing?sign:0u);break;
            case Rotate::rcl:outgoing=(r&sign)!=0;r=((r<<1)&m)|unsigned(cf);break;
            case Rotate::rcr:outgoing=(r&1)!=0;r=(r>>1)|(cf?sign:0u);break;
        }
        cf=outgoing;
    }
    // Ordinary rotates refresh CF even when rotating by a full operand width.
    if(!through) cf=op==Rotate::rol?(r&1)!=0:(r&sign)!=0;
    auto f=cf?flag::cf:0u;
    auto update=flag::cf;
    if(count==1) {
        update|=flag::of;
        const bool msb=(r&sign)!=0;
        const bool other=(op==Rotate::rol||op==Rotate::rcl)?cf:(r&(sign>>1))!=0;
        if(msb!=other) f|=flag::of;
    }
    commit(c,f,update);
    return r;
}
void compare(CpuState& c,Width w,std::uint32_t a,std::uint32_t b) {
    (void)sub(c,w,a,b);
}
void test_bits(CpuState& c,Width w,std::uint32_t a,std::uint32_t b) {
    (void)logic(c,w,Logic::bit_and,a,b);
}
bool condition(const CpuState& c,Condition cc) {
    const bool of=c.has(flag::of),cf=c.has(flag::cf),zf=c.has(flag::zf);
    const bool sf=c.has(flag::sf),pf=c.has(flag::pf);
    switch(cc) {
        case Condition::o:return of;
        case Condition::no:return !of;
        case Condition::b:return cf;
        case Condition::ae:return !cf;
        case Condition::e:return zf;
        case Condition::ne:return !zf;
        case Condition::be:return cf||zf;
        case Condition::a:return !cf&&!zf;
        case Condition::s:return sf;
        case Condition::ns:return !sf;
        case Condition::p:return pf;
        case Condition::np:return !pf;
        case Condition::l:return sf!=of;
        case Condition::ge:return sf==of;
        case Condition::le:return zf||sf!=of;
        case Condition::g:return !zf&&sf==of;
    }
    throw std::invalid_argument("Invalid branch condition");
}
Product multiply(CpuState& c,Width w,Signedness mode,std::uint32_t left,std::uint32_t right) {
    const auto n=bits(w);
    const auto m=mask(n);
    const auto a=left&m,b=right&m;
    std::uint64_t result=0;
    bool overflow=false;
    switch(mode) {
        case Signedness::unsigned_value:
            result=std::uint64_t(a)*b;
            overflow=(result>>n)!=0;
            break;
        case Signedness::signed_value: {
            const auto product=signed_value(a,n)*signed_value(b,n);
            result=static_cast<std::uint64_t>(product);
            overflow=outside_signed(product,n);
            break;
        }
        default:throw std::invalid_argument("Invalid signedness");
    }
    commit(c,overflow?(flag::cf|flag::of):0u,flag::cf|flag::of);
    return {static_cast<std::uint32_t>(result)&m,static_cast<std::uint32_t>(result>>n)&m};
}
Division divide(Width w,Signedness mode,std::uint32_t high,std::uint32_t low,std::uint32_t divisor) {
    const auto n=bits(w);
    const auto m=mask(n);
    const auto dividend=(std::uint64_t(high&m)<<n)|(low&m);
    const auto d=std::uint64_t(divisor&m);
    if(!d) throw DivideError("Division by zero");
    if(mode==Signedness::unsigned_value) {
        const auto q=dividend/d;
        if(q>m) throw DivideError("Unsigned quotient overflow");
        return {static_cast<std::uint32_t>(q),static_cast<std::uint32_t>(dividend%d)};
    }
    if(mode!=Signedness::signed_value) throw std::invalid_argument("Invalid signedness");
    // Use unsigned magnitudes to avoid native signed overflow, including
    // INT64_MIN / -1. The input/output are fixed-width bit patterns.
    const auto wide_mask=n==32?~std::uint64_t{0}:(std::uint64_t{1}<<(2*n))-1;
    const bool dividend_negative=(dividend&(std::uint64_t{1}<<(2*n-1)))!=0;
    const bool divisor_negative=(d&(std::uint64_t{1}<<(n-1)))!=0;
    const auto a=dividend_negative?(std::uint64_t{0}-dividend)&wide_mask:dividend;
    const auto b=divisor_negative?(std::uint64_t{0}-d)&m:d;
    const auto q=a/b,r=a%b;
    const bool negative=dividend_negative!=divisor_negative;
    const auto limit=std::uint64_t{1}<<(n-1);
    if(q>limit || (!negative&&q==limit)) throw DivideError("Signed quotient overflow");
    return {static_cast<std::uint32_t>(negative?std::uint64_t{0}-q:q)&m,
            static_cast<std::uint32_t>(dividend_negative?std::uint64_t{0}-r:r)&m};
}
void multiply_accumulator(CpuState& c,Width w,Signedness mode,std::uint32_t operand) {
    const auto p=multiply(c,w,mode,c.get(Register::eax),operand);
    switch(w) {
        case Width::byte:c.set_low16(Register::eax,static_cast<std::uint16_t>(p.low|(p.high<<8)));break;
        case Width::word:c.set_low16(Register::eax,static_cast<std::uint16_t>(p.low));
                         c.set_low16(Register::edx,static_cast<std::uint16_t>(p.high));break;
        case Width::dword:c.set(Register::eax,p.low);c.set(Register::edx,p.high);break;
    }
}
void divide_accumulator(CpuState& c,Width w,Signedness mode,std::uint32_t operand) {
    const auto high=w==Width::byte?std::uint32_t(c.high8(Register::eax)):c.get(Register::edx);
    const auto p=divide(w,mode,high,c.get(Register::eax),operand);
    // DIV/IDIV arithmetic flags are undefined; preserve by policy.
    // No architectural registers are changed on a failed division.
    switch(w) {
        case Width::byte:c.set_low16(Register::eax,static_cast<std::uint16_t>(p.quotient|(p.remainder<<8)));break;
        case Width::word:c.set_low16(Register::eax,static_cast<std::uint16_t>(p.quotient));
                         c.set_low16(Register::edx,static_cast<std::uint16_t>(p.remainder));break;
        case Width::dword:c.set(Register::eax,p.quotient);c.set(Register::edx,p.remainder);break;
    }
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
