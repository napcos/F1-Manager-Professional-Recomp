#include "recomp/x86.hpp"
#include <iostream>
#include <stdexcept>

using namespace recomp::x86;
void check(bool v) {if(!v) throw std::runtime_error("Unexpected result");}
template<class F> void rejects(F f) {
    try {f();} catch (const std::exception&) {return;}
    throw std::runtime_error("Invalid input accepted");
}
int main() {
    int passed=0, failed=0;
    auto test=[&](const char* name,auto f) {
        try{f();++passed;std::cout<<"PASS "<<name<<"\n";}
        catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<"\n";}
    };
    // A fake backend exercises byte walking only; it is not an x86 decoder.
    Decoder fake=[](const std::uint8_t* p,std::size_t n)->std::optional<Decoded>{
        if(n && p[0]==0x11) return Decoded{1,"one"};
        if(n>=2 && p[0]==0x22) return Decoded{2,"two"};
        return std::nullopt;
    };
    test("linear addresses",[&]{auto a=scan({0x11,0x22,0xff,0x11},0x1000,fake);
        check(a.size()==3&&a[0].address==0x1000&&a[1].address==0x1001&&a[2].address==0x1003);});
    test("empty",[&]{check(scan({},0,fake).empty());});
    test("truncated",[&]{rejects([&]{scan({0x22},0,fake);});});
    test("no backend",[]{rejects([]{scan({0x11},0,{});});});
    test("limit",[&]{rejects([&]{scan({0x11,0x11},0,fake,1);});});
    test("32-bit address boundary",[&]{check(scan({0x11},0xffffffffu,fake)[0].address==0xffffffffu);
        rejects([&]{scan({0x11,0x11},0xffffffffu,fake);});});
    test("zero length",[]{rejects([]{scan({1},0,[](auto,auto){return Decoded{0,"bad"};});});});
    test("overlong length",[]{rejects([]{scan({1},0,[](auto,auto){return Decoded{2,"bad"};});});});
    test("empty mnemonic",[]{rejects([]{scan({1},0,[](auto,auto){return Decoded{1,""};});});});
    test("max instruction length",[]{auto a=scan(std::vector<std::uint8_t>(16),0,
        [](auto,std::size_t n){check(n<=15);return Decoded{n,"test"};});
        check(a.size()==2&&a[0].decoded.length==15);});
    test("hex parser",[]{check(parse_hex("90 c3\nABff")==std::vector<std::uint8_t>{0x90,0xc3,0xab,0xff});});
    test("invalid hex",[]{rejects([]{parse_hex("gg");});rejects([]{parse_hex("a");});rejects([]{parse_hex("a b");});});
    std::cout<<passed<<" passed, "<<failed<<" failed\n";
    return failed?1:0;
}
