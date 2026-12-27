#include "recomp/le.hpp"
#include <iostream>
#include <algorithm>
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
Bytes records(Bytes a, Bytes z={}) {
    auto b=fixture();
    put(b,64+0x30,static_cast<std::uint32_t>(12+a.size()+z.size()));
    put(b,276,static_cast<std::uint32_t>(a.size()));
    put(b,280,static_cast<std::uint32_t>(a.size()+z.size()));
    std::copy(a.begin(),a.end(),b.begin()+284);
    std::copy(z.begin(),z.end(),b.begin()+284+a.size());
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
    test("internal offset16",[]{auto f=decode_internal_fixups(records({7,0,4,0,1,20,0}));check(f.size()==1&&f[0].target_offset==20&&f[0].source_offsets[0]==4&&f[0].encoded_size==7);});
    test("internal offset32 object16",[]{auto f=decode_internal_fixups(records({7,0x50,4,0,1,0,20,0,0,0}));check(f[0].target_object==1&&f[0].target_offset==20&&f[0].encoded_size==10);});
    test("selector without offset",[]{auto f=decode_internal_fixups(records({2,0,4,0,1}));check(!f[0].target_offset&&f[0].encoded_size==5);});
    test("source list",[]{auto f=decode_internal_fixups(records({0x27,0,2,1,20,0,2,0,8,0}));check(f[0].source_offsets==std::vector<std::int32_t>{2,8});});
    test("negative cross-page source",[]{auto f=decode_internal_fixups(records({}, {7,0,0xfe,0xff,1,20,0}));check(f[0].page==2&&f[0].source_offsets[0]==-2);});
    test("multiple records",[]{auto f=decode_internal_fixups(records({2,0,4,0,1,7,0,8,0,1,20,0}));check(f.size()==2&&f[1].file_offset==f[0].file_offset+5);});
    test("truncated record",[]{rejects([]{decode_internal_fixups(records({7,0,4,0,1,20}));});});
    test("import rejected",[]{rejects([]{decode_internal_fixups(records({7,1,4,0,1,20,0}));});});
    test("chain rejected",[]{rejects([]{decode_internal_fixups(records({7,8,4,0,1,20,0}));});});
    test("invalid ordinal",[]{rejects([]{decode_internal_fixups(records({7,0,4,0,2,20,0}));});});
    test("source outside page",[]{rejects([]{decode_internal_fixups(records({7,0,16,0,1,20,0}));});});
    test("empty source list",[]{rejects([]{decode_internal_fixups(records({0x27,0,0,1,20,0}));});});
    test("record boundary isolated",[]{rejects([]{decode_internal_fixups(records({7,0,4,0,1,20},{0}));});});
    test("absolute relocation and immutable input",[]{
        const auto b=records({7,0,4,0,1,20,0});
        const auto image=load_relocated(b).at(0).bytes;
        check(image[4]==20&&image[5]==0&&image[6]==1&&image[7]==0&&b[484]==4);
    });
    test("negative relative displacement",[]{
        const auto image=load_relocated(records({8,0,8,0,1,4,0})).at(0).bytes;
        check(image[8]==0xf8&&image[9]==255&&image[10]==255&&image[11]==255);
    });
    test("source list write",[]{
        const auto image=load_relocated(records({0x27,0,2,1,20,0,2,0,8,0})).at(0).bytes;
        check(image[2]==20&&image[4]==1&&image[8]==20&&image[10]==1);
    });
    test("split duplicate relocation",[]{
        const auto image=load_relocated(records({7,0,14,0,1,20,0},{7,0,254,255,1,20,0})).at(0).bytes;
        check(image[14]==20&&image[16]==1&&image[17]==0);
    });
    test("source before start",[]{rejects([]{load_relocated(records({7,0,255,255,1,0,0}));});});
    test("source past end",[]{auto b=records({}, {7,0,2,0,1,0,0});put(b,240,20);
        rejects([&]{load_relocated(b);});});
    test("invalid target offset",[]{rejects([]{load_relocated(records({7,0,4,0,1,40,0}));});});
    test("selector rejected by flat loader",[]{rejects([]{load_relocated(records({2,0,4,0,1}));});});
    test("conflicting duplicate",[]{rejects([]{load_relocated(records({7,0,14,0,1,0,0},{7,0,254,255,1,4,0}));});});
    test("overlapping writes",[]{rejects([]{load_relocated(records({0x27,0,2,1,20,0,2,0,5,0}));});});
    test("address wrap",[]{auto b=records({});put(b,244,0xfffffff0u);rejects([&]{load_relocated(b);});});
    test("no records",[]{auto b=records({});check(load_relocated(b)[0].bytes==load(b)[0].bytes);});
    test("cross-object relocation",[]{
        auto b=records({7,0,4,0,2,3,0});
        // Move the object table beyond the fixup records.
        std::copy_n(b.begin()+240,24,b.begin()+320);
        put(b,64+0x40,256);put(b,64+0x44,2);
        put(b,320,16);put(b,336,1);
        put(b,344,16);put(b,348,0x405000);put(b,356,2);put(b,360,1);
        const auto images=load_relocated(b);
        check(images[0].bytes[4]==3&&images[0].bytes[5]==0x50&&images[0].bytes[6]==0x40);
        put(b,356,1);rejects([&]{load_relocated(b);});
    });
    test("explicit selector preserves neighbors",[]{
        const auto img=load_relocated(records({2,0,4,0,1}),{0x1237})[0].bytes;
        check(img[3]==3&&img[4]==0x37&&img[5]==0x12&&img[6]==6);
    });
    test("null selector rejected",[]{rejects([]{load_relocated(records({2,0,4,0,1}),{3});});});
    test("alias selector rejected",[]{rejects([]{load_relocated(records({0x12,0,4,0,1}),{0x1237});});});
    test("mixed fixup widths",[]{
        const auto img=load_relocated(records({2,0,4,0,1,7,0,6,0,1,20,0}),{0x23})[0].bytes;
        check(img[4]==0x23&&img[5]==0&&img[6]==20&&img[8]==1);
    });
    std::cout<<passed<<" passed, "<<failed<<" failed\n";
    return failed?1:0;
}
