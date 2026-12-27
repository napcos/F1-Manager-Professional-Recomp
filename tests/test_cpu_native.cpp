#include "recomp/cpu.hpp"
#include <iostream>
using namespace recomp::x86;
struct Native {unsigned char value; unsigned long long flags;};
#define CASE(OP) asm volatile("pushq %[initial]; popfq; " #OP "b %%cl, %[value]; pushfq; popq %[flags]" : [value] "+&q"(v),[flags] "=&r"(f) : "c"(count),[initial] "r"(initial) : "cc","memory")
Native native(unsigned op,unsigned char v,unsigned count,unsigned long long initial) {
    unsigned long long f=0;
    switch(op){case 0:CASE(shl);break;case 1:CASE(shr);break;case 2:CASE(sar);break;
        case 3:CASE(rol);break;case 4:CASE(ror);break;case 5:CASE(rcl);break;case 6:CASE(rcr);break;}
    return {v,f};
}
int main(){
    unsigned long count=0;
    for(unsigned op=0;op<7;++op)for(unsigned v=0;v<256;++v)for(unsigned n=0;n<32;++n)for(unsigned carry=0;carry<2;++carry) {
        CpuState c;c.eflags=2|flag::af|flag::of|flag::zf|flag::pf|unsigned(carry);
        auto h=native(op,static_cast<unsigned char>(v),n,c.eflags);
        auto r=op<3?shift(c,Width::byte,static_cast<Shift>(op),v,n):rotate(c,Width::byte,static_cast<Rotate>(op-3),v,n);
        unsigned defined=flag::arithmetic;
        if(n){
            if(op<3){defined=flag::sf|flag::zf|flag::pf;if(op==2||n<8)defined|=flag::cf;if(n==1)defined|=flag::of;}
            else if(op<5||n%9!=0){defined=flag::sf|flag::zf|flag::pf|flag::af|flag::cf;if(n==1)defined|=flag::of;}
            else {defined &= ~flag::of;}
        }
        if(r!=h.value||((c.eflags^h.flags)&defined)){std::cerr<<"Mismatch op="<<op<<" value="<<v<<" count="<<n<<" carry="<<carry<<" flags "<<c.eflags<<" vs "<<h.flags<<"\n";return 1;}
        ++count;
    }
    std::cout<<count<<" native byte shift/rotate cases matched (defined flags only)\n";
}
