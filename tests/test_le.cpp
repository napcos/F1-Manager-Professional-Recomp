#include "recomp/le.hpp"
#include <iostream>
#include <stdexcept>
#include <functional>
using namespace recomp;
void put(Bytes& b, std::size_t p, std::uint32_t v) {
    for (unsigned i=0;i<4;++i) b.at(p+i)=static_cast<std::uint8_t>(v>>(8*i));
}
Bytes fixture() {
    Bytes b(512); b[0]='M'; b[1]='Z'; put(b,60,64); b[64]='L'; b[65]='E';
    for (auto [off,val]:std::initializer_list<std::pair<unsigned,unsigned>>{
        {0x14,2},{0x18,1},{0x20,1},{0x24,40},{0x28,16},{0x2c,4},{0x30,20},
        {0x40,176},{0x44,1},{0x48,200},{0x68,208},{0x6c,220},{0x80,480}})
        put(b,64+off,val);
    put(b,240,40);put(b,244,0x10000);put(b,248,3);put(b,252,1);put(b,256,2);
    b[266]=1;b[270]=2;
    put(b,272,0);put(b,276,3);put(b,280,8);
    for (unsigned i=0;i<20;++i) b[480+i]=static_cast<std::uint8_t>(i);
    return b;
}
void check(bool ok) { if(!ok) throw std::runtime_error("Unexpected result"); }
void rejects(const std::function<void()>& f) {
    try { f(); } catch(const std::runtime_error&) { return; }
    throw std::runtime_error("Invalid input accepted");
}
int main() {
    int passed=0,failed=0;
    auto test=[&](const char* name,const std::function<void()>& f){
        try { f(); ++passed; std::cout<<"PASS "<<name<<"\n"; }
        catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<"\n";}
    };
    test("header",[]{auto h=inspect(fixture());check(h.pages==2&&h.objects.at(0).size==40);});
    test("zero fill",[]{auto img=load(fixture()).at(0).bytes;check(img.size()==40);
        for(unsigned i=0;i<40;++i) check(img[i]==(i<20?i:0));});
    test("fixup boundaries",[]{auto p=fixup_pages(fixture());check(p.size()==2&&p[0].size==3&&p[1].size==5&&p[1].offset==p[0].offset+3);});
    test("bad header",[]{rejects([]{inspect(Bytes{1});});});
    test("nonmonotonic",[]{auto b=fixture();put(b,276,7);put(b,280,5);rejects([&]{fixup_pages(b);});});
    test("section overrun",[]{auto b=fixture();put(b,280,9);rejects([&]{fixup_pages(b);});});
    test("overlap",[]{auto b=fixture();put(b,64+0x6c,219);rejects([&]{fixup_pages(b);});});
    test("unsupported page",[]{auto b=fixture();b[267]=1;rejects([&]{load(b);});});
    test("invalid object page",[]{auto b=fixture();put(b,252,0);rejects([&]{load(b);});});
    test("truncated data page",[]{auto b=fixture();b.resize(490);rejects([&]{load(b);});});
    test("SHA256 empty",[]{check(sha256({})=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");});
    test("SHA256 abc",[]{check(sha256({'a','b','c'})=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");});
    test("SHA256 multi-block",[]{check(sha256(Bytes(1000000,'a'))=="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");});
    std::cout<<passed<<" passed, "<<failed<<" failed\n";
    return failed?1:0;
}
