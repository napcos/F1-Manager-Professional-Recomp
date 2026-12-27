#include "recomp/cpu.hpp"
#include <iostream>
#include <stdexcept>

using namespace recomp;
using namespace recomp::x86;
void check(bool v) {if(!v) throw std::runtime_error("Unexpected result");}
template<class F> void rejects(F f) {
    try{f();} catch (const std::exception&){return;}
    throw std::runtime_error("Invalid operation accepted");
}
int main() {
    int passed=0,failed=0;
    auto test=[&](const char* name,auto f) {
        try{f();++passed;std::cout<<"PASS "<<name<<"\n";}
        catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<"\n";}
    };
    test("initial state",[]{CpuState c;check(c.eip==0&&c.eflags==2&&c.get(Register::eax)==0);});
    test("partial registers",[]{CpuState c;c.set(Register::eax,0x12345678);
        c.set_low8(Register::eax,0xab);check(c.get(Register::eax)==0x123456ab);
        c.set_high8(Register::eax,0xcd);check(c.get(Register::eax)==0x1234cdab);
        c.set_low16(Register::eax,0xbeef);check(c.get(Register::eax)==0x1234beef&&c.high8(Register::eax)==0xbe);
        check(c.low8(Register::eax)==0xef&&c.low16(Register::eax)==0xbeef);});
    test("legacy byte register restrictions",[]{CpuState c;rejects([&]{c.low8(Register::esp);});
        rejects([&]{c.set_high8(Register::edi,1);});rejects([&]{c.get(static_cast<Register>(8));});});
    test("unsigned carry",[]{CpuState c;check(add(c,Width::dword,0xffffffff,1)==0);
        check(c.has(flag::cf)&&c.has(flag::zf)&&c.has(flag::pf)&&c.has(flag::af)&&!c.has(flag::of));});
    test("signed overflow",[]{CpuState c;check(add(c,Width::dword,0x7fffffffu,1)==0x80000000u);
        check(c.has(flag::of)&&c.has(flag::sf)&&!c.has(flag::cf));});
    test("word mask",[]{CpuState c;check(add(c,Width::word,0x1234ffffu,1)==0&&c.has(flag::cf));});
    test("adc",[]{CpuState c;check(add(c,Width::byte,0x7f,0,true)==0x80);
        check(c.has(flag::of)&&!c.has(flag::cf));});
    test("borrow",[]{CpuState c;check(sub(c,Width::dword,0,1)==0xffffffffu);
        check(c.has(flag::cf)&&c.has(flag::af)&&c.has(flag::sf)&&!c.has(flag::of));});
    test("signed subtraction",[]{CpuState c;check(sub(c,Width::dword,0x80000000u,1)==0x7fffffffu);
        check(c.has(flag::of)&&!c.has(flag::cf));});
    test("sbb",[]{CpuState c;check(sub(c,Width::byte,0,0xff,true)==0);
        check(c.has(flag::cf)&&c.has(flag::zf));});
    test("logic clears carry and overflow",[]{CpuState c;c.eflags=2|flag::cf|flag::of|flag::af|flag::df;
        check(logic(c,Width::byte,Logic::bit_xor,0xff,0xff)==0&&c.has(flag::zf)&&c.has(flag::pf));
        check(!c.has(flag::cf)&&!c.has(flag::of)&&c.has(flag::af)&&c.has(flag::df));});
    test("logic and/or",[]{CpuState c;check(logic(c,Width::word,Logic::bit_and,0x12345678,0xff)==0x78);
        check(logic(c,Width::byte,Logic::bit_or,0x80,1)==0x81&&c.has(flag::sf)&&c.has(flag::pf));});
    test("inc preserves carry",[]{CpuState c;c.eflags|=flag::cf;check(inc(c,Width::byte,0x7f)==0x80);
        check(c.has(flag::cf)&&c.has(flag::of));c.eflags&=~flag::cf;check(inc(c,Width::byte,0xff)==0&&!c.has(flag::cf));});
    test("dec preserves carry",[]{CpuState c;check(dec(c,Width::byte,0)==0xff&&!c.has(flag::cf));
        c.eflags|=flag::cf;check(dec(c,Width::byte,0x80)==0x7f&&c.has(flag::of)&&c.has(flag::cf));});
    test("invalid width",[]{CpuState c;rejects([&]{add(c,static_cast<Width>(64),1,2);});check(c.eflags==2);});
    test("stack LIFO",[]{CpuState c;GuestMemory m;m.map_zero(0x1000,16,Access::read_write);c.set(Register::esp,0x1010);
        push32(c,m,0x11223344);push32(c,m,0xaabbccdd);check(c.get(Register::esp)==0x1008);
        check(pop32(c,m)==0xaabbccdd&&pop32(c,m)==0x11223344&&c.get(Register::esp)==0x1010);});
    test("stack failure preserves ESP",[]{CpuState c;GuestMemory m;c.set(Register::esp,0x1000);
        rejects([&]{push32(c,m,1);});rejects([&]{pop32(c,m);});check(c.get(Register::esp)==0x1000);});
    test("stack modular address arithmetic",[]{CpuState c;GuestMemory m;m.map_zero(0xfffffffcu,4,Access::read_write);
        push32(c,m,9);check(c.get(Register::esp)==0xfffffffcu&&pop32(c,m)==9&&c.get(Register::esp)==0);});
    test("exhaustive byte add/sub with carry",[]{
        CpuState c;
        for(unsigned a=0;a<256;++a)for(unsigned b=0;b<256;++b)for(unsigned carry=0;carry<2;++carry) {
            const int sa=a<128?int(a):int(a)-256,sb=b<128?int(b):int(b)-256;
            const int sum=int(a)+int(b)+int(carry),diff=int(a)-int(b)-int(carry);
            const int signed_sum=sa+sb+int(carry),signed_diff=sa-sb-int(carry);
            auto verify=[&](std::uint32_t r,int expected,bool cf,bool af,int signed_r){
                check(r==static_cast<unsigned>(expected+256)%256);
                unsigned ones=0;for(unsigned i=0;i<8;++i)ones+=(r>>i)&1;
                check(c.has(flag::cf)==cf&&c.has(flag::af)==af&&c.has(flag::of)==(signed_r<-128||signed_r>127));
                check(c.has(flag::zf)==(r==0)&&c.has(flag::sf)==(r>=128)&&c.has(flag::pf)==(ones%2==0));
            };
            verify(add(c,Width::byte,a,b,carry!=0),sum,sum>255,(a%16+b%16+carry)>15,signed_sum);
            verify(sub(c,Width::byte,a,b,carry!=0),diff,diff<0,(a%16)<(b%16+carry),signed_diff);
        }
    });
    test("shift count zero and masked 32",[]{CpuState c;c.eflags=0x8d7;const auto before=c.eflags;
        check(shift(c,Width::byte,Shift::shl,0x181,0)==0x81&&c.eflags==before);
        check(shift(c,Width::dword,Shift::shr,0x12345678,32)==0x12345678&&c.eflags==before);});
    test("SHL single flags",[]{CpuState c;check(shift(c,Width::byte,Shift::shl,0x80,1)==0);
        check(c.has(flag::cf)&&c.has(flag::of)&&c.has(flag::zf)&&c.has(flag::pf)&&!c.has(flag::sf));});
    test("SHR single flags",[]{CpuState c;check(shift(c,Width::word,Shift::shr,0x8001,1)==0x4000);
        check(c.has(flag::cf)&&c.has(flag::of)&&!c.has(flag::sf));});
    test("SAR sign extension",[]{CpuState c;c.eflags|=flag::of;
        check(shift(c,Width::byte,Shift::sar,0x81,1)==0xc0);
        check(c.has(flag::cf)&&c.has(flag::sf)&&!c.has(flag::of));
        check(shift(c,Width::byte,Shift::sar,0x80,31)==0xff&&c.has(flag::cf));});
    test("undefined shift flag policy",[]{CpuState c;c.eflags|=flag::cf|flag::af|flag::of;
        check(shift(c,Width::byte,Shift::shr,1,8)==0);
        check(c.has(flag::cf)&&c.has(flag::af)&&c.has(flag::of)&&c.has(flag::zf));});
    test("rotate zero count",[]{CpuState c;c.eflags=0x8d7;auto before=c.eflags;
        check(rotate(c,Width::dword,Rotate::rol,0x12345678,32)==0x12345678&&c.eflags==before);
        check(rotate(c,Width::byte,Rotate::rcl,0x81,9)==0x81&&c.eflags==before);});
    test("ROL single flags",[]{CpuState c;c.eflags|=flag::zf|flag::pf;
        check(rotate(c,Width::byte,Rotate::rol,0x80,1)==1);
        check(c.has(flag::cf)&&c.has(flag::of)&&c.has(flag::zf)&&c.has(flag::pf));});
    test("ROR single flags",[]{CpuState c;check(rotate(c,Width::byte,Rotate::ror,1,1)==0x80);
        check(c.has(flag::cf)&&c.has(flag::of));});
    test("ordinary full-width rotate updates carry",[]{CpuState c; c.eflags|=flag::of;
        check(rotate(c,Width::byte,Rotate::rol,1,8)==1&&c.has(flag::cf)&&c.has(flag::of));
        check(rotate(c,Width::word,Rotate::ror,1,16)==1&&!c.has(flag::cf));});
    test("RCL through carry",[]{CpuState c;c.eflags|=flag::cf;
        check(rotate(c,Width::byte,Rotate::rcl,0x80,1)==1&&c.has(flag::cf)&&c.has(flag::of));});
    test("RCR through carry",[]{CpuState c;c.eflags|=flag::cf;
        check(rotate(c,Width::byte,Rotate::rcr,0,1)==0x80&&!c.has(flag::cf)&&c.has(flag::of));});
    test("multi-bit rotate",[]{CpuState c;check(rotate(c,Width::dword,Rotate::ror,0x12345678,8)==0x78123456);
        check(rotate(c,Width::word,Rotate::rol,0x1234,4)==0x2341);});
    test("CMP and TEST do not write operands",[]{CpuState c;c.set(Register::eax,1);c.set(Register::ebx,2);
        compare(c,Width::dword,c.get(Register::eax),c.get(Register::ebx));check(c.has(flag::cf)&&c.has(flag::sf));
        test_bits(c,Width::dword,c.get(Register::eax),c.get(Register::ebx));check(c.has(flag::zf)&&!c.has(flag::cf));
        check(c.get(Register::eax)==1&&c.get(Register::ebx)==2);});
    test("all branch condition encodings",[]{CpuState c;
        for(unsigned bits=0;bits<32;++bits) {
            const bool o=bits&1,cf=bits&2,z=bits&4,s=bits&8,p=bits&16;
            c.eflags=2|(o?flag::of:0)|(cf?flag::cf:0)|(z?flag::zf:0)|(s?flag::sf:0)|(p?flag::pf:0);
            const bool expected[]={o,!o,cf,!cf,z,!z,cf||z,!cf&&!z,s,!s,p,!p,s!=o,s==o,z||s!=o,!z&&s==o};
            for(unsigned cc=0;cc<16;++cc)check(condition(c,static_cast<Condition>(cc))==expected[cc]);
        }
        rejects([&]{condition(c,static_cast<Condition>(16));});});
    test("signed versus unsigned conditions",[]{CpuState c;compare(c,Width::dword,0xffffffffu,1);
        check(condition(c,Condition::a)&&condition(c,Condition::l));
        compare(c,Width::dword,0x80000000u,1);
        check(condition(c,Condition::l)&&condition(c,Condition::a));});
    test("invalid shift and rotate",[]{CpuState c;rejects([&]{shift(c,Width::byte,static_cast<Shift>(99),1,0);});
        rejects([&]{rotate(c,Width::byte,static_cast<Rotate>(99),1,0);});check(c.eflags==2);});
    test("unsigned MUL double width",[]{CpuState c;c.eflags|=flag::zf;
        auto p=multiply(c,Width::dword,Signedness::unsigned_value,0xffffffffu,0xffffffffu);
        check(p.low==1&&p.high==0xfffffffeu&&c.has(flag::cf)&&c.has(flag::of)&&c.has(flag::zf));});
    test("signed IMUL no overflow",[]{CpuState c;c.eflags|=flag::cf|flag::of;
        auto p=multiply(c,Width::byte,Signedness::signed_value,0xfe,3);
        check(p.low==0xfa&&p.high==0xff&&!c.has(flag::cf)&&!c.has(flag::of));});
    test("signed IMUL overflow",[]{CpuState c;auto p=multiply(c,Width::word,Signedness::signed_value,0x7fff,2);
        check(p.low==0xfffe&&p.high==0&&c.has(flag::cf)&&c.has(flag::of));});
    test("unsigned division",[]{auto r=divide(Width::dword,Signedness::unsigned_value,1,1,3);
        check(r.quotient==0x55555555u&&r.remainder==2);});
    test("signed division negative dividend",[]{auto r=divide(Width::byte,Signedness::signed_value,0xff,0xf9,3);
        check(r.quotient==0xfe&&r.remainder==0xff);});
    test("signed division negative divisor",[]{auto r=divide(Width::byte,Signedness::signed_value,0,7,0xfd);
        check(r.quotient==0xfe&&r.remainder==1);});
    test("signed minimum quotient",[]{auto r=divide(Width::dword,Signedness::signed_value,0xffffffffu,0x80000000u,1);
        check(r.quotient==0x80000000u&&r.remainder==0);});
    test("INT64_MIN divide overflow",[]{rejects([]{divide(Width::dword,Signedness::signed_value,0x80000000u,0,0xffffffffu);});});
    test("divide by zero and quotient overflow",[]{rejects([]{divide(Width::word,Signedness::unsigned_value,0,0,0);});
        rejects([]{divide(Width::word,Signedness::unsigned_value,1,0,1);});
        rejects([]{divide(Width::byte,Signedness::signed_value,0,128,1);});});
    test("byte accumulator",[]{CpuState c;c.set(Register::eax,0x1234fffa);c.set(Register::edx,0x87654321);
        multiply_accumulator(c,Width::byte,Signedness::unsigned_value,2);
        check(c.get(Register::eax)==0x123401f4&&c.get(Register::edx)==0x87654321);
        divide_accumulator(c,Width::byte,Signedness::unsigned_value,3);
        check(c.get(Register::eax)==0x123402a6&&c.get(Register::edx)==0x87654321);});
    test("word accumulator preserves high halves",[]{CpuState c;c.set(Register::eax,0xabcdffff);c.set(Register::edx,0x12340000);
        multiply_accumulator(c,Width::word,Signedness::unsigned_value,2);
        check(c.get(Register::eax)==0xabcdfffe&&c.get(Register::edx)==0x12340001);});
    test("divide exception atomic",[]{CpuState c;c.set(Register::eax,7);c.set(Register::edx,1);c.eflags=0x8d7;
        rejects([&]{divide_accumulator(c,Width::dword,Signedness::unsigned_value,1);});
        check(c.get(Register::eax)==7&&c.get(Register::edx)==1&&c.eflags==0x8d7);});
    test("exhaustive byte multiplication",[]{CpuState c;for(unsigned a=0;a<256;++a)for(unsigned b=0;b<256;++b){
        auto u=multiply(c,Width::byte,Signedness::unsigned_value,a,b);const auto up=a*b;
        check((u.high<<8|u.low)==up&&c.has(flag::cf)==(up>255)&&c.has(flag::of)==(up>255));
        const int sa=a<128?int(a):int(a)-256,sb=b<128?int(b):int(b)-256,p=sa*sb;
        auto v=multiply(c,Width::byte,Signedness::signed_value,a,b);
        check((v.high<<8|v.low)==static_cast<std::uint16_t>(p)&&c.has(flag::of)==(p<-128||p>127));}});
    std::cout<<passed<<" passed, "<<failed<<" failed\n";
    return failed?1:0;
}
