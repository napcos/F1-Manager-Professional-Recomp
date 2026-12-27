#include "recomp/memory.hpp"
#include <iostream>
#include <stdexcept>

using namespace recomp;
void check(bool value) {if(!value) throw std::runtime_error("Unexpected result");}
template<class F> void rejects(F f) {
    try{f();} catch(const std::exception&){return;}
    throw std::runtime_error("Invalid operation accepted");
}
int main() {
    int passed=0, failed=0;
    auto test=[&](const char* name,auto f) {
        try{f();++passed;std::cout<<"PASS "<<name<<"\n";}
        catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<"\n";}
    };
    test("zero mapping",[]{GuestMemory m;m.map_zero(0x1000,8,Access::read_write);
        check(m.read(0x1000,8)==std::vector<std::uint8_t>(8,0)&&m.allocated()==8);});
    test("little endian",[]{GuestMemory m;m.map_zero(0x1000,8,Access::read_write);
        m.write32(0x1001,0x89abcdef);check(m.read32(0x1001)==0x89abcdef);
        check(m.read16(0x1002)==0xabcd&&m.read8(0x1001)==0xef);
        m.write16(0x1005,0x1234);m.write8(0x1007,0x55);check(m.read8(0x1005)==0x34&&m.read8(0x1007)==0x55);});
    test("read-only initialization",[]{GuestMemory m;m.map_data(10,{1,2,3},Access::read_only);
        check(m.read8(11)==2);rejects([&]{m.write8(11,7);});check(m.read8(11)==2);});
    test("adjacent mapping",[]{GuestMemory m;m.map_zero(10,2,Access::read_write);m.map_zero(12,2,Access::read_write);
        m.write32(10,0x12345678);check(m.read32(10)==0x12345678);});
    test("gap",[]{GuestMemory m;m.map_zero(10,2,Access::read_write);m.map_zero(13,2,Access::read_write);
        rejects([&]{m.read(11,3);});rejects([&]{m.write(11,{8,9,10});});check(m.read8(11)==0);});
    test("atomic read-only crossing",[]{GuestMemory m;m.map_zero(10,2,Access::read_write);m.map_zero(12,2,Access::read_only);
        rejects([&]{m.write32(10,0x11223344);});check(m.read32(10)==0);});
    test("overlap both directions",[]{GuestMemory m;m.map_zero(10,4,Access::read_write);
        rejects([&]{m.map_zero(8,3,Access::read_write);});rejects([&]{m.map_zero(13,2,Access::read_write);});
        rejects([&]{m.map_data(10,{1},Access::read_only);});check(m.allocated()==4);});
    test("32-bit upper boundary",[]{GuestMemory m;m.map_zero(0xffffffffu,1,Access::read_write);
        m.write8(0xffffffffu,0xab);check(m.read8(0xffffffffu)==0xab);
        rejects([&]{m.read16(0xffffffffu);});rejects([&]{m.write16(0xffffffffu,3);});});
    test("mapping wrap",[]{GuestMemory m;rejects([&]{m.map_zero(0xfffffffeu,3,Access::read_write);});});
    test("memory budget",[]{GuestMemory m(4);m.map_zero(0,4,Access::read_write);
        rejects([&]{m.map_zero(5,1,Access::read_write);});m.unmap(0);m.map_zero(5,4,Access::read_write);check(m.allocated()==4);});
    test("unmap",[]{GuestMemory m;m.map_zero(10,4,Access::read_write);m.unmap(10);
        check(m.allocated()==0);rejects([&]{m.read8(10);});rejects([&]{m.unmap(10);});});
    test("empty operations",[]{GuestMemory m;check(m.read(7,0).empty());m.write(7,{});
        rejects([&]{m.map_zero(7,0,Access::read_write);});});
    test("large guest address on sparse memory",[]{GuestMemory m(1);m.map_data(0xf0000000u,{0x7f},Access::read_only);
        check(m.read8(0xf0000000u)==0x7f&&m.allocated()==1);});
    std::cout<<passed<<" passed, "<<failed<<" failed\n";
    return failed?1:0;
}
