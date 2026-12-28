#include "initializers.hpp"
#include "disc.hpp"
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
    require(size && size<65536 && allocations<48,"Unexpected allocation");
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
// The guest creates and unlinks its own FILE records. Only the low-level
// descriptor allocation, device query, position and DOS close are simulated.
struct FileState {
    unsigned limit,attempts,opened,closed,seeks;
};
FileState files{};
Address32 answer(CpuState& c,Address32 value) {
    c.set(Register::eax,value);
    return value;
}
Address32 open_config(CpuState& c,GuestMemory& m,std::size_t) {
    const auto sp=c.get(Register::esp);
    require(m.read32(sp+4)==0x18020b && m.read32(sp+8)==0x200 &&
            !m.read32(sp+12) && !m.read32(sp+16),"Unexpected file open");
    ++files.attempts;
    if(files.opened==files.limit) return answer(c,0xffffffffu);
    const auto handle=5+files.opened++;
    m.write32(m.read32(0x1989d4)+4*handle,0x201);
    return answer(c,handle);
}
// DOS handles never become host paths. The optional CLI input is loaded once.
Bytes config,version;
unsigned config_checks=0;
template<Address32 Path>
Address32 open_input(CpuState& c,GuestMemory& m,std::size_t) {
    const auto sp=c.get(Register::esp);
    require(m.read32(sp+4)==Path && m.read32(sp+8)==0x200 &&
            !m.read32(sp+12) && !m.read32(sp+16),"Unexpected input open");
    m.write32(0x430000+20,0x201);
    return answer(c,5);
}
Address32 unbuffered(CpuState& c,GuestMemory& m,std::size_t) {
    const auto stream=c.get(Register::eax);
    require(m.read32(stream+16)==5,"Unexpected read stream");
    m.write8(stream+13,m.read8(stream+13)|4);
    m.write32(stream+20,1);
    return 0;
}
struct Input {
    const Bytes& data;
    unsigned cursor=0,seeks=0,closes=0,reads=0;
    bool service(CpuState& s,GuestMemory& m,const GuestInterrupt& e) {
        if(e.vector!=0x21 || s.get(Register::ebx)!=5 || closes) return false;
        switch(s.high8(Register::eax)) {
        case 0x3f: {
            const auto length=s.get(Register::ecx);
            const auto expected=data.size()==28?28u:reads?10u:4u;
            require(length==expected && length<=data.size()-cursor,"Unexpected read length");
            ++reads;
            m.write(s.get(Register::edx),Bytes(data.begin()+cursor,data.begin()+cursor+length));
            cursor+=length;
            s.set(Register::eax,length);
            break;
        }
        case 0x42:
            require(seeks<2 && s.low8(Register::eax)==1-seeks &&
                    !s.low16(Register::ecx) && s.low16(Register::edx)==(seeks?cursor:0),
                    "Unexpected input seek");
            ++seeks;
            s.set_low16(Register::eax,static_cast<std::uint16_t>(cursor));
            s.set_low16(Register::edx,0);
            break;
        case 0x3e:
            require(cursor==data.size() && seeks==2,"Premature input close");
            ++closes;
            break;
        default: return false;
        }
        s.eflags&=~flag::cf;
        return true;
    }
};
struct Returned {};
struct Arguments {
    std::string tail;
    std::vector<std::string> expected;
    bool no_video=false,no_ram_check=false;
};

// Model the register-block interface of the DOS extender. The translated
// application reads the physical page count at offset 24 of the result.
unsigned pages,queries_memory,buffers;
Address32 memory_info(CpuState& c,GuestMemory& m,std::size_t) {
    const auto regs=c.get(Register::edx);
    require(c.get(Register::esi)==0x31 && m.read32(regs)==0x500 &&
            m.read32(regs+20)==0x1b634c && m.read16(c.get(Register::ebx))==24,
            "Unexpected DPMI memory query");
    ++queries_memory;
    m.write32(0x1b634c+24,pages);
    m.write32(regs+24,0);
    return 0;
}
Address32 buffer_alloc(CpuState& c,GuestMemory& m,std::size_t) {
    require(c.get(Register::eax)==0x4b000 && buffers<2,"Unexpected buffer request");
    const auto base=0x900000u+buffers++*0x50000u;
    m.map_zero(base,0x4b000,Access::read_write);
    return answer(c,base);
}

// Service stubs for the single-threaded startup probe. Capture only the
// observed string formats and never interpret guest bytes as host formats.
struct Startup {
    bool mouse;
    unsigned drives,first;
    unsigned mouse_calls=0,cd_calls=0,flushes=0;
    std::vector<Address32> messages;
    std::string banner;
};
Startup startup{};
unsigned outcomes[3]{};

std::string guest_text(const GuestMemory& m,Address32 p) {
    std::string text;
    for(unsigned i=0;i<256;++i) {
        const auto ch=m.read8(p+i);
        if(!ch) return text;
        text.push_back(static_cast<char>(ch));
    }
    throw std::runtime_error("Unterminated guest text");
}
Address32 capture(CpuState& c,GuestMemory& m,std::size_t) {
    require(c.get(Register::eax)==0x18fffe,"Unexpected output stream");
    const auto fmt=c.get(Register::edx);
    auto slot=m.read32(c.get(Register::ebx));
    const auto text=guest_text(m,fmt);
    std::string line;
    unsigned substitutions=0;
    for(std::size_t i=0;i<text.size();++i) {
        if(text[i]!='%') {line+=text[i];continue;}
        require(++i<text.size() && text[i]=='s',"Unexpected banner format");
        const auto arg=m.read32(slot);
        require((fmt==0x1802cf && arg==(substitutions?0x1aba68u:0x1aba48u)) ||
                (fmt==0x180717 && arg==0x292d74),"Unexpected banner argument");
        line+=guest_text(m,arg);
        slot+=4;
        ++substitutions;
    }
    require(substitutions==(fmt==0x1802cf?2u:fmt==0x180717?1u:0u),"Substitution count");
    startup.messages.push_back(fmt);
    startup.banner+=line;
    return answer(c,static_cast<Address32>(line.size()));
}
Address32 devices(CpuState& c,GuestMemory& m,std::size_t) {
    const auto vector=c.get(Register::esi),regs=c.get(Register::edx);
    require(regs==c.get(Register::edi),"Unexpected device register block");
    if(vector==0x33 && !m.read32(regs)) {
        ++startup.mouse_calls;
        m.write32(regs,startup.mouse?0xffff:0);
        m.write32(regs+4,startup.mouse?2:0);
    } else if(vector==0x2f && m.read16(regs)==0x1500 && !m.read16(regs+4)) {
        ++startup.cd_calls;
        m.write16(regs+4,static_cast<std::uint16_t>(startup.drives));
        m.write16(regs+8,static_cast<std::uint16_t>(startup.first));
    } else throw std::runtime_error("Unexpected device service");
    return 0;
}
probe::Disc disc;
struct Media {
    unsigned scenario,attempts,tracks,opens;
};
Media media{};
unsigned media_outcomes[3]{};

unsigned msf(unsigned sector) {
    const auto frame=sector+150;
    return (frame/4500u<<16)|((frame/75u%60u)<<8)|(frame%75u);
}

// Simulate the device packet transport, leaving retries and MSF conversion
// to the translated guest. An ISO represents one data track.
Address32 cd_packet(CpuState& c,GuestMemory& m,std::size_t) {
    require(c.get(Register::eax)==3 && c.get(Register::ebx)==7,"Invalid CD input packet");
    const auto p=c.get(Register::edx);
    const auto command=m.read8(p);
    if(command==10) {
        ++media.attempts;
        const bool ready=disc.sectors && media.scenario!=0 &&
                         (media.scenario!=2 || media.attempts>=3);
        m.write16(0x292d7f,ready?0x100:0x8102);
        if(ready) {
            m.write8(p+1,1);
            m.write8(p+2,1);
            m.write32(p+3,msf(disc.sectors));
        }
    } else {
        require(command==11 && m.read8(p+1)==1,"Invalid track request");
        ++media.tracks;
        m.write32(p+2,msf(0));
        m.write8(p+6,0x40);
        m.write16(0x292d7f,0x100);
    }
    return 0;
}

Address32 format_path(CpuState& c,GuestMemory& m,std::size_t) {
    const auto dst=c.get(Register::eax),fmt=c.get(Register::edx);
    auto text=guest_text(m,fmt);
    if(fmt==0x18451c) require(dst==0x292d44,"Unexpected working directory");
    else {
        require((fmt==0x18451f || fmt==0x184523) && text.substr(0,2)=="%s","Path format");
        const auto arg=m.read32(m.read32(c.get(Register::ebx)));
        require(arg==(fmt==0x18451f?0x292d74u:0x292d1cu),"Path source");
        text=guest_text(m,arg)+text.substr(2);
    }
    require(text.size()<32,"CD path too long");
    m.write(dst,Bytes(text.begin(),text.end()));
    return answer(c,static_cast<Address32>(text.size()));
}

Address32 open_movie(CpuState& c,GuestMemory& m,std::size_t) {
    const auto sp=c.get(Register::esp);
    const auto path=guest_text(m,m.read32(sp+4));
    require(path==guest_text(m,0x292d74)+"\\MOVIE\\WON.MOV" &&
            m.read32(sp+8)==0x100,"Unexpected disc open");
    ++media.opens;
    if(!disc.movie || media.scenario==1) return answer(c,0xffffffffu);
    m.write32(0x430000+20,0x101);
    return answer(c,5);
}

struct DeviceStop {bool success;};
void check_disc(FragmentTable& table,CpuState& c,GuestMemory& m,unsigned scenario,unsigned ticks) {
    media={scenario,0,0,0};
    const bool ready=disc.sectors && scenario!=0;
    const bool present=ready && disc.movie && scenario!=1;
    const auto sp=c.get(Register::esp),head=m.read32(0x2c2be8);
    table.at(0x13c8da)=open_movie;
    table.emplace(0xb68b6,cd_packet);
    table.emplace(0x21407,[](CpuState&,GuestMemory&,std::size_t)->Address32 {
        throw std::runtime_error("Unexpected exit return");
    });
    table.emplace(0x21453,[](CpuState&,GuestMemory&,std::size_t)->Address32 {throw DeviceStop{true};});
    const Bytes empty;
    Input movie{empty};
    unsigned polls=0;
    try {
        dispatch(table,0x213b7,c,m,500,500,[&](CpuState& s,const GuestInterrupt& e) {
            if(e.vector==0x21 && s.high8(Register::eax)==0x2c)
                return dos::reply_time(s,e,(ticks+25*polls++)%8640000);
            return movie.service(s,m,e);
        });
        throw std::runtime_error("Missing CD checkpoint");
    } catch(const DeviceStop& stop) {
        require(stop.success==present,"Disc outcome mismatch");
    }
    require(media.attempts==(!ready?10u:scenario==2?3u:1u),"Incorrect CD retry count");
    require(media.opens==unsigned(ready) && media.tracks==unsigned(present) &&
            movie.closes==unsigned(present) && m.read32(0x2c2be8)==head,"Disc stream mismatch");
    require(startup.messages.back()==(!ready?0x180748u:present?0x18075fu:0x18076au) &&
            m.read32(0x18f284)==unsigned(!present),"Disc message mismatch");
    require(polls==(present?4u:2u) && startup.flushes==2,"CD delay mismatch");
    if(present) {
        require(c.get(Register::esp)==sp && m.read32(0x292d70)==1,"Disc stack or track count");
        require(m.read32(0x292c58)==0x40 && m.read32(0x292b90)==0 &&
                m.read32(0x292b94)==disc.sectors,"Track position mismatch");
    }
    ++media_outcomes[!ready?0:present?2:1];
}

void check_devices(FragmentTable& table,CpuState& c,GuestMemory& m,bool no_video,
                   unsigned profile,unsigned ticks,unsigned scenario) {
    startup={};
    startup.mouse=profile!=0;
    startup.drives=profile<2?0:profile-1;
    startup.first=profile==3?5:3;
    table.at(0x13e4aa)=devices;
    table.emplace(0x13cd7c,capture);
    table.emplace(0x13d8cb,format_path);
    table.emplace(0x1291b4,[](CpuState& s,GuestMemory&,std::size_t) {
        require(s.get(Register::eax)==0x18fffe,"Unexpected flush");
        ++startup.flushes;
        return answer(s,0);
    });
    using Done=DeviceStop;
    table.emplace(0x1291ca,[](CpuState& s,GuestMemory&,std::size_t)->Address32 {
        require(s.get(Register::eax)==1,"Unexpected exit status");
        throw Done{false};
    });
    const auto next=table.at(0x213b7);
    table.at(0x213b7)=[](CpuState&,GuestMemory&,std::size_t)->Address32 {throw Done{true};};
    for(auto pc:{0x12726u,0x11277u,0x2138au})
        table.emplace(pc,[](CpuState&,GuestMemory&,std::size_t)->Address32 {
            throw std::runtime_error("Unexpected startup return");
        });
    unsigned polls=0;
    try {
        dispatch(table,0x126c0,c,m,300,500,[&](CpuState& s,const GuestInterrupt& e) {
            return dos::reply_time(s,e,(ticks+25*polls++)%8640000);
        });
        throw std::runtime_error("Missing device checkpoint");
    } catch(const Done& result) {
        require(result.success==(startup.drives!=0),"Device branch mismatch");
    }
    std::vector<Address32> expected{0x180295,0x1802cf,0x1802ff,0x180317};
    if(no_video) expected.push_back(0x180351);
    expected.push_back(startup.mouse?0x180072:0x18008e);
    if(startup.mouse) {
        expected.push_back(0x1806e0);
        expected.push_back(startup.drives?0x180717:0x1806f6);
        require(m.read32(0x18f284)==unsigned(!startup.drives),"MSCDEX status");
        require(m.read32(0x292d78)==startup.first &&
                guest_text(m,0x292d74)==std::string(1,char('A'+startup.first))+":","Drive letter");
    }
    require(startup.messages==expected && !startup.banner.empty(),"Banner order");
    require(startup.banner.find(guest_text(m,0x1aba48))!=std::string::npos &&
            startup.banner.find(guest_text(m,0x1aba68))!=std::string::npos,"Missing version or date");
    if(startup.drives) require(startup.banner.find(guest_text(m,0x292d74))!=std::string::npos,
                               "Missing drive in banner");
    require(startup.mouse_calls==1 && startup.cd_calls==unsigned(startup.mouse) &&
            startup.flushes==unsigned(startup.mouse),"Device calls");
    require(polls==(!startup.mouse?0u:startup.drives?5u:3u),"Delay calibration");
    ++outcomes[!startup.mouse?0:startup.drives?2:1];
    if(startup.drives) {
        table.at(0x213b7)=next;
        check_disc(table,c,m,scenario,ticks+polls*25);
    }
}

void run(const std::vector<Image>& images,unsigned ticks,unsigned entries,
         unsigned mode,const Arguments& args,bool dpmi,bool missing,unsigned limit,unsigned page_count,bool absent=false) {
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
    const auto after_cleanup=table.at(0x12536);
    table.at(0x12536)=[](CpuState&,GuestMemory&,std::size_t)->Address32 {
        throw CleanupComplete{};
    };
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

    files={limit,0,0,0,0};
    const auto head=m.read32(0x2c2be8);
    const auto saved_sp=c.get(Register::esp);
    m.map_zero(0x430000,32*4,Access::read_write);
    m.write32(0x1989d4,0x430000);
    table.at(0x12536)=after_cleanup;
    table.emplace(0x13c8da,open_config);
    table.emplace(0x1587d3,[](CpuState& s,GuestMemory&,std::size_t){return answer(s,0);});

    struct StreamsComplete {};
    const auto parse=table.at(0x12592);
    table.at(0x12592)=[](CpuState&,GuestMemory&,std::size_t)->Address32 {throw StreamsComplete{};};
    try {
        dispatch(table,0x12536,c,m,3000,500,[&](CpuState& state,const GuestInterrupt& e) {
            if(e.vector!=0x21) return false;
            if(state.high8(Register::eax)==0x42) {
                require(state.get(Register::ebx)==5+files.closed &&
                        state.low8(Register::eax)==1-files.seeks%2 &&
                        !state.low16(Register::ecx) && !state.low16(Register::edx),"Unexpected seek");
                ++files.seeks;
                state.set_low16(Register::eax,0);
                state.set_low16(Register::edx,0);
                state.eflags&=~flag::cf;
                return true;
            }
            if(state.high8(Register::eax)!=0x3e) return false;
            require(files.closed<files.opened && state.get(Register::ebx)==5+files.closed,
                    "Unexpected close order");
            ++files.closed;
            state.eflags&=~flag::cf;
            return true;
        });
        throw std::runtime_error("Missing stream continuation");
    } catch(const StreamsComplete&) {}
    require(files.attempts==20 && files.opened==limit && files.closed==limit && files.seeks==2*limit,"File counts");
    require(c.get(Register::esp)==saved_sp && c.get(Register::ebp)==frame,"Stream stack mismatch");
    require(m.read32(0x2c2be8)==head && m.read32(frame-0x28)==20,"Live stream list mismatch");
    for(unsigned i=0;i<20;++i) {
        const auto stream=m.read32(frame-0x7c+4*i);
        require((stream!=0)==(i<limit),"Unexpected stream result");
        if(stream) require(m.read32(0x430000+4*(5+i))==0x4000,"Unreleased descriptor");
    }
    pages=page_count;
    queries_memory=buffers=0;
    c.set_selector(Segment::cs,8);
    table.at(0x12592)=parse;
    table.at(0x129920)=buffer_alloc;
    table.emplace(0x13e4aa,memory_info);
    struct Checkpoint {bool low;};
    table.emplace(0x12626,[](CpuState&,GuestMemory&,std::size_t)->Address32 {throw Checkpoint{true};});
    const auto read_config=table.at(0x1266f);
    table.at(0x1266f)=[](CpuState&,GuestMemory&,std::size_t)->Address32 {throw Checkpoint{false};};
    // The translated comparison is against 6930 after truncating to hundredths of MiB.
    const bool stop=pages<1775 && !args.no_ram_check;
    unsigned aliases=0;
    try {
        dispatch(table,0x12592,c,m,200,2000,[&](CpuState& s,const GuestInterrupt& e) {
            if(e.vector!=0x31 || s.low16(Register::eax)!=10) return false;
            require(s.low16(Register::ebx)==8,"Unexpected alias source");
            ++aliases;
            s.set_low16(Register::eax,0x48);
            s.eflags&=~flag::cf;
            return true;
        });
        throw std::runtime_error("Missing RAM checkpoint");
    } catch(const Checkpoint& point) {
        require(point.low==stop,"Wrong memory branch");
    }
    require(m.read32(0x18c130)==unsigned(args.no_video) &&
            m.read32(frame-0x10)==unsigned(!args.no_ram_check),"Option mismatch");
    require(queries_memory==1 && buffers==(stop?0u:2u) && aliases==unsigned(!stop),
            "Unexpected startup services");
    require(c.get(Register::esp)==saved_sp && c.get(Register::ebp)==frame,"Argument stack mismatch");
    if(!stop) require(m.read32(0x1ee764)==0x900000 && m.read32(0x1ee760)==0x950000 &&
                      m.read16(0x1b4a14)==0x48,"Buffer or alias mismatch");
    if(stop) return;
    c.es_window={16,0,0xffffffff};
    table.at(0x1266f)=read_config;
    table.at(0x13c8da)=open_input<0x180289>;
    table.at(0x129920)=allocate;
    table.emplace(0x13c812,unbuffered);
    if(absent) {
        struct NullStream {};
        table.at(0x13c8da)=[](CpuState& s,GuestMemory&,std::size_t) {
            return answer(s,0xffffffffu);
        };
        table.at(0x128b61)=[](CpuState& s,GuestMemory&,std::size_t)->Address32 {
            require(!s.get(Register::ecx),"Expected null configuration stream");
            throw NullStream{};
        };
        try { dispatch(table,0x1266f,c,m,300,500); }
        catch(const NullStream&) {
            require(m.read32(0x2c2be8)==head,"Failed open leaked a stream");
            return;
        }
        throw std::runtime_error("Missing null stream checkpoint");
    }
    struct VersionComplete {};
    Input cfg{config},info{version};
    bool reading_version=false;
    const auto banner=table.at(0x126c0);
    table.at(0x126c0)=[](CpuState&,GuestMemory&,std::size_t)->Address32 {throw VersionComplete{};};
    try {
        dispatch(table,0x1266f,c,m,600,500,[&](CpuState& s,const GuestInterrupt& e) {
            if(reading_version) return info.service(s,m,e);
            const auto handled=cfg.service(s,m,e);
            if(cfg.closes) {
                table.at(0x13c8da)=open_input<0x18018f>;
                reading_version=true;
            }
            return handled;
        });
        throw std::runtime_error("Missing version checkpoint");
    } catch(const VersionComplete&) {}
    require(m.read(0x1b49f4,28)==config && m.read(0x1b49d8,28)==config &&
            m.read32(0x292b2c)==0x292b4c,"Configuration copy mismatch");
    require(cfg.closes==1 && info.closes==1 && info.reads==2 && m.read32(0x2c2be8)==head,
            "Input stream leak or missing version data");
    require(m.read(0x1aba48,4)==Bytes(version.begin(),version.begin()+4) &&
            m.read(0x1aba68,10)==Bytes(version.begin()+4,version.end()) &&
            !m.read8(0x1aba4d) && !m.read8(0x1aba73),"Version or date mismatch");
    require(c.get(Register::esp)==saved_sp && c.get(Register::ebp)==frame,"Version stack mismatch");
    table.at(0x126c0)=banner;
    // Rotate device profiles across environment modes and open limits.
    check_devices(table,c,m,args.no_video,(mode+entries+limit)%4,ticks,unsigned(dpmi)*2+unsigned(missing));
    ++config_checks;
}
}

int main(int argc,char** argv) try {
    if(argc<2 || argc>5) return 2;
    if(argc>=3) config=recomp::read_file(argv[2]);
    else for(unsigned i=0;i<28;++i) config.push_back(static_cast<std::uint8_t>(i*13+1));
    require(config.size()==28,"Expected 28-byte F1.CFG");
    if(argc>=4) version=recomp::read_file(argv[3]);
    else version={'9','.','8','7','3','1','.','1','2','.','2','0','0','1'};
    require(version.size()==14,"Expected 14-byte VERSION.INF");
    if(argc==5) disc.load(argv[4]);
    const auto images=initializer_images(argv[1]);
    const Arguments cases[]={{"",{}},{"A",{"A"}},{"abcd ef",{"abcd","ef"}},
        {"  one \"two words\"  three",{"one","two words","three"}},
        {"novideo",{"novideo"},true,false},
        {"NoRamCheck",{"NoRamCheck"},false,true},
        {"NOVIDEO noramcheck",{"NOVIDEO","noramcheck"},true,true},
        {"NORAMCHECK NoVideo novideo",{"NORAMCHECK","NoVideo","novideo"},true,true},
        {"-novideo /noramcheck",{"-novideo","/noramcheck"}},
        {"NOVIDEOX NORAMCHECKX",{"NOVIDEOX","NORAMCHECKX"}}};
    run(images,1234567,0,0,cases[0],true,false,20,1775,true);
    unsigned passed=0;
    for(auto time:{1234567u,8639950u})
        for(auto entries:{0u,3u})
            for(unsigned mode=0;mode<4;++mode)
                for(bool dpmi:{false,true})
                    for(bool missing:{false,true})
                        for(unsigned limit:{0u,15u,20u})
                            for(unsigned page_count:{1774u,1775u})
                                for(const auto& args:cases) {
                                    run(images,time,entries,mode,args,dpmi,missing,limit,page_count);
                                    ++passed;
                                }
    require(config_checks==2496,"Unexpected configuration coverage");
    require(outcomes[0]==624 && outcomes[1]==624 && outcomes[2]==1248,"Device coverage");
    require(media_outcomes[0]==(disc.sectors?312u:1248u) &&
            media_outcomes[1]==(!disc.sectors?0u:disc.movie?312u:936u) &&
            media_outcomes[2]==(disc.movie?624u:0u),"Media coverage");
    std::cout<<media_outcomes[0]<<" no media, "<<media_outcomes[1]<<" missing movie, "
             <<media_outcomes[2]<<" reached 0x21453\n";
    std::cout<<passed<<" cases passed option and memory checks, "<<config_checks<<" banner and device checks, "<<outcomes[2]<<" reached 0x213b7\n";
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
