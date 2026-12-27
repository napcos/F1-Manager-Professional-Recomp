#include "recomp/cpu.hpp"
#include <iostream>
#include <stdexcept>

using namespace recomp::x86;
std::uint32_t translated(CpuState&,std::size_t);
int main() {
    for(std::uint32_t n=0;n<=256;++n) {
        CpuState c;
        c.set(Register::ecx,n);
        c.set(Register::eax,0xdeadbeef);
        c.set(Register::ebx,42);
        const auto result=translated(c,n+2);
        if(result!=n*(n+1)/2 || c.get(Register::ecx)!=0 ||
           c.get(Register::ebx)!=42 || !c.has(flag::zf)) return 1;
    }
    CpuState c;
    c.set(Register::ecx,100000);
    if(translated(c,100002)!=705082704u) return 1;
    c.set(Register::ecx,5);
    try { translated(c,2); }
    catch(const std::runtime_error&) {
        std::cout<<"258 sums and block budget passed\n";
        return 0;
    }
    return 1;
}
