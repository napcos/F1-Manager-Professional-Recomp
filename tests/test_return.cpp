#include "recomp/cpu.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace recomp;
using namespace recomp::x86;
std::uint32_t translated(CpuState&,GuestMemory&,std::size_t);
int main() {
    CpuState c;
    GuestMemory m;
    m.map_zero(0x1000,4,Access::read_write);
    c.set(Register::esp,0x1004);
    c.set(Register::eax,123);
    try {translated(c,m,5);}
    catch(const std::runtime_error& e) {
        if(std::string(e.what())!="Unexpected guest return address" ||
           c.get(Register::esp)!=0x1000 || m.read32(0x1000)!=123) return 1;
        std::cout<<"Altered return rejected before stack pop\n";
        return 0;
    }
    return 1;
}
