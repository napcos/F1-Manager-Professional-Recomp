#include "initializers.hpp"
#include "recomp/dos.hpp"
#include <iostream>

namespace {
using namespace recomp;
using namespace recomp::x86;

void require(bool ok,const char* message) {
    if(!ok) throw std::runtime_error(message);
}

// Single-threaded test heap. Separate mappings catch out-of-bounds copies.
unsigned allocations,fail_at,releases;
Address32 allocate(CpuState& c,GuestMemory& m,std::size_t) {
    const auto size=c.get(Register::eax);
    require(size && size<65536 && allocations<16,"Unexpected allocation");
    auto address=0x500000u+allocations*0x10000u;
    if(++allocations==fail_at) address=0;
    else m.map_data(address,Bytes(size,0x55),Access::read_write);
    c.set(Register::eax,address);
    return address;
}
Address32 release(CpuState& c,GuestMemory& m,std::size_t) {
    require(c.get(Register::eax)==0x500000,"Unexpected release");
    m.unmap(0x500000);
    ++releases;
    return 0;
}
struct Returned {};
struct Arguments {std::string tail; std::vector<std::string> expected;};

void run(const std::vector<Image>& images,unsigned ticks,unsigned entries,
         unsigned mode,const Arguments& args,bool dpmi,bool missing) {
    allocations=releases=0;
    fail_at=mode==3?0:mode;
    GuestMemory m;
    for(const auto& image:images)
        m.map_data(image.object.base,image.bytes,
                   image.object.base==0x180000?Access::read_write:Access::read_only);
    Bytes env(7,0xcc);
    for(unsigned i=0;i<entries;++i)
        env.insert(env.end(),{static_cast<std::uint8_t>('A'+i),'=','1',0});
    env.push_back(0);
    m.map_data(0x400000,env,Access::read_only);
    m.write16(0x191c25,0x38);
    m.write32(0x191c21,7);
    if(mode==3) m.write32(0x198a14,0x420000);
    m.map_zero(0x420000,4,Access::read_write);
    Bytes cmd(args.tail.begin(),args.tail.end());
    cmd.push_back(0);
    m.map_data(0x410000,cmd,Access::read_only);
    m.map_data(0x410100,{'F','1','.','E','X','E',0},Access::read_only);
    m.write32(0x191bf4,0x410000);
    m.write32(0x191bf8,0x410100);

    CpuState c;
    const auto sp=images.at(2).object.base+images.at(2).object.size;
    c.set(Register::esp,sp);
    c.set_selector(Segment::ds,24);
    c.set_selector(Segment::es,16);
    c.set_selector(Segment::fs,48);
    c.es_window={0x38,0x400000,static_cast<unsigned>(env.size()-1)};
    c.alternate_es_window={24,0,0xffffffff};
    auto table=initializer_table();
    table.emplace(0x129920,allocate);
    table.emplace(0x1289a1,release);
    const auto continuation=table.at(0x129c8c);
    table.at(0x129c8c)=[](CpuState&,GuestMemory&,std::size_t)->Address32 {throw Returned{};};
    unsigned reads=0;
    try {
        dispatch(table,0x129c82,c,m,300,2000,[&](CpuState& state,const GuestInterrupt& e) {
            return dos::reply_time(state,e,(ticks+25*reads++)%8640000);
        });
        throw std::runtime_error("Missing caller continuation");
    } catch(const Returned&) {}
    require(c.get(Register::esp)==sp && c.selector(Segment::fs)==48 &&
            c.selector(Segment::es)==16,"Caller state mismatch");
    for(unsigned i=0;i<9;++i) require(m.read8(0x1991c2+6*i)==2,"Incomplete record");
    require(releases==(mode==2),"Incorrect environment cleanup");
    const auto env_table=m.read32(0x198a14);
    require(env_table==(mode==3?0x420000u:mode?0u:0x510000u),"Environment table mismatch");
    auto node=m.read32(0x2c2be8);
    for(int i=4;i>=0;--i) {
        require(m.read32(node+4)==0x18ffe4u+26*i,"Descriptor order mismatch");
        node=m.read32(node);
    }
    require(!node,"Unterminated descriptor list");
    require(m.read32(0x1989ec)==0x158ad7 && m.read32(0x1989f0)==0x158c20,"Hook mismatch");
    const auto count=m.read32(0x190220),argv=m.read32(0x190224);
    require(count==args.expected.size()+1 && m.read32(argv)==0x410100 &&
            !m.read32(argv+4*count),"Invalid argument table");
    for(unsigned i=1;i<count;++i) {
        const auto& text=args.expected[i-1];
        Bytes expected(text.begin(),text.end());
        expected.push_back(0);
        require(m.read(m.read32(argv+4*i),expected.size())==expected,"Argument mismatch");
    }
    require(m.read32(0x2c6544)==count && m.read32(0x2c6548)==argv,"Argument globals mismatch");
    require(m.read32(0x2c2bf8)==ticks && m.read32(0x2c2bec)==4,"Timer mismatch");

    // Resume with the exact state at the caller checkpoint. No host files
    // are touched. Accept only the six known temporary name pointers.
    m.write32(0x191c00,sp-0x4000);
    table.at(0x129c8c)=continuation;
    auto unexpected=[](CpuState&,GuestMemory&,std::size_t)->Address32 {
        throw std::runtime_error("Unexpected application return");
    };
    table.emplace(0x129c93,unexpected);
    table.emplace(0x13d5c8,unexpected);
    m.write8(0x191c27,6); // Simulated DOS major version.
    struct CleanupComplete {};
    table.emplace(0x12536,[](CpuState&,GuestMemory&,std::size_t)->Address32 {
        throw CleanupComplete{};
    });
    const Address32 names[]={0x1801a0,0x1801b2,0x1801c4,0x1801d6,0x1801e8,0x1801f9};
    unsigned requests=0,queries=0,locks=0;
    try {
        dispatch(table,0x129c8c,c,m,120,500,[&](CpuState& state,const GuestInterrupt& e) {
            const auto ax=state.low16(Register::eax);
            if(e.vector==0x2f && ax==0x1686) {
                ++queries;
                if(dpmi) state.set_low16(Register::eax,0);
                return true;
            }
            if(e.vector==0x31 && dpmi && ax==0x0400) {
                state.set_low16(Register::eax,0x005a);
                state.set_low16(Register::ebx,1);
                state.set_low8(Register::ecx,4);
                state.set_low16(Register::edx,0x0870);
            } else if(e.vector==0x31 && dpmi && ax==0x0600) {
                require(state.low16(Register::ebx)==0x9cd0 && state.low16(Register::ecx)==0x12 &&
                        !state.low16(Register::esi) && state.low16(Register::edi)==11,"Lock range");
                ++locks;
            } else if(e.vector==0x21 && (ax>>8)==0x41) {
                require(requests<6 && state.get(Register::edx)==names[requests],"Cleanup order");
                ++requests;
                if(missing) {
                    state.set_low16(Register::eax,2); // File not found.
                    state.eflags|=flag::cf;
                    return true;
                }
            } else return false;
            state.eflags&=~flag::cf;
            return true;
        });
        throw std::runtime_error("Missing cleanup continuation");
    } catch(const CleanupComplete&) {}
    if(missing) require(m.read32(0x2c2bf4)==2 && m.read32(0x2c2bf0)==1,
                        "DOS error conversion mismatch");
    require(queries==1 && locks==unsigned(dpmi) && requests==6,"Service counts");
    require(m.read32(0x198f40)==(dpmi?1u:0xffffffffu),"DPMI detection");
    const auto frame=c.get(Register::ebp);
    require(c.get(Register::esp)==frame-0x84 && m.read32(frame+20)==0x13d5c8,
            "Application frame mismatch");
    require(m.read32(frame-0x2c)==count && m.read32(frame-0x14)==argv,
            "Application argument handoff");
}
}

int main(int argc,char** argv) try {
    if(argc!=2) return 2;
    const auto images=initializer_images(argv[1]);
    const Arguments cases[]={{"",{}},{"A",{"A"}},{"abcd ef",{"abcd","ef"}},
        {"  one \"two words\"  three",{"one","two words","three"}}};
    unsigned passed=0;
    for(auto time:{1234567u,8639950u})
        for(auto entries:{0u,3u})
            for(unsigned mode=0;mode<4;++mode)
                for(bool dpmi:{false,true})
                    for(bool missing:{false,true})
                        for(const auto& args:cases) {
                            run(images,time,entries,mode,args,dpmi,missing);
                            ++passed;
                        }
    std::cout<<passed<<" cases reached 0x12536 after nine initializers and six simulated deletes\n";
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
