#include "recomp/x86.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {
using namespace recomp::x86;
using Bytes=std::vector<std::uint8_t>;

std::string reg(unsigned code);
std::uint32_t little32(const std::uint8_t* p) {
    std::uint32_t v=0;
    for(unsigned i=0;i<4;++i) v|=std::uint32_t(p[i])<<(8*i);
    return v;
}

struct Operand {
    std::size_t length;
    std::string address;
    bool stack;
};
// ModR/M and optional SIB for flat 32-bit operands. Unsigned sums wrap at 32 bits.
Operand memory_operand(const std::uint8_t* p,std::size_t n) {
    const unsigned mode=p[1]>>6;
    unsigned base=p[1]&7;
    std::size_t pos=2;
    std::string expr="0u";
    if(base==4) {
        if(pos>=n) throw std::invalid_argument("Truncated SIB");
        const auto sib=p[pos++];
        base=sib&7;
        const auto index=(sib>>3)&7;
        if(index!=4) expr+="+c.get("+reg(index)+")*"+std::to_string(1u<<(sib>>6))+"u";
    }
    const bool absolute=mode==0 && base==5;
    if(!absolute) expr+="+c.get("+reg(base)+")";
    if(absolute || mode==2) {
        if(n-pos<4) throw std::invalid_argument("Truncated disp32");
        expr+="+"+std::to_string(little32(p+pos))+"u";
        pos+=4;
    } else if(mode==1) {
        if(pos>=n) throw std::invalid_argument("Truncated disp8");
        const auto v=p[pos++];
        expr+="+"+std::to_string(v<128?unsigned(v):unsigned(v)-256u)+"u";
    }
    return {pos,expr,!absolute && (base==4 || base==5)};
}

enum class Family { segment, binary, move, product, imul, shift, rotate };
struct Operation {
    Family family=Family::binary;
    unsigned kind=0, bytes=4, immediate=0;
    bool reverse=false,es=false;
    std::size_t length=0;
    const char* name=nullptr;
};

// Operand-size override changes values only. Addresses still use 32-bit ModR/M.
std::optional<Operation> parse_operation(const std::uint8_t* p,std::size_t n) {
    if(!n) return {};
    const unsigned prefix=p[0]==0x66?1:0;
    p+=prefix;
    n-=prefix;
    if(n<2) return {};
    if(p[0]==0x26) {
        const unsigned skip=n>1 && p[1]==0x66?2:1;
        if(n<skip+2 || (prefix && skip==2)) return {};
        const auto opcode=p[skip];
        const bool byte_cmp=opcode==0x3a || (opcode==0x80 && (p[skip+1]&0x38)==0x38);
        if(p[skip+1]>=0xc0 || (!byte_cmp && (opcode<0x88 || opcode>0x8e || opcode==0x8d)))
            return {};
        auto a=parse_operation(p+skip,n-skip);
        if(!a) return {};
        a->es=true;
        if(prefix || skip==2) {
            if(a->bytes==1) return {};
            a->bytes=2;
        }
        a->length+=skip+prefix;
        return a;
    }
    const bool escaped=p[0]==0x0f;
    if(escaped) {
        if(n<3 || p[1]!=0xaf) return {};
        ++p;
        --n;
    }
    const unsigned op=p[0],ext=(p[1]>>3)&7;
    Operation a;
    a.bytes=(op&1)?(prefix?2:4):1;
    if(op==0x8c || op==0x8e) {
        if(ext>=6 || (op==0x8e && (ext==1 || ext==2))) return {};
        a.family=Family::segment;
        a.name="mov";
        a.kind=ext;
        a.bytes=(op==0x8c && p[1]>=0xc0 && !prefix)?4:2;
    } else if(prefix && a.bytes==1) return {};
    else if(op<=0x3b && (op&7)<=3) {
        a.kind=op>>3;
        a.reverse=(op&2)!=0;
    } else if(op==0x80 || op==0x81 || op==0x83) {
        a.kind=ext;
        a.immediate=op==0x83?1:a.bytes;
    } else if(op==0x84 || op==0x85 || ((op==0xf6 || op==0xf7) && ext==0)) {
        a.kind=8;
        if(op>=0xf6) a.immediate=a.bytes;
    } else if((op==0xc6 || op==0xc7) && ext==0) {
        a.family=Family::move;
        a.name="mov";
        a.immediate=a.bytes;
    } else if(op>=0x88 && op<=0x8b) {
        a.family=Family::move;
        a.reverse=(op&2)!=0;
        a.name="mov";
    } else if(escaped || op==0x69 || op==0x6b) {
        a.family=Family::imul;
        a.name="imul";
        a.reverse=true;
        if(!escaped) a.immediate=op==0x69?a.bytes:1;
    } else if((op==0xf6 || op==0xf7) && ext>=4) {
        constexpr const char* names[]={"mul","imul","div","idiv"};
        a.family=Family::product;
        a.kind=ext-4;
        a.name=names[a.kind];
    } else if((op==0xc0 || op==0xc1 || (op>=0xd0 && op<=0xd3)) &&
              ext!=6) {
        constexpr const char* names[]={"rol","ror","rcl","rcr","shl","shr",nullptr,"sar"};
        a.family=ext<4?Family::rotate:Family::shift;
        a.name=names[ext];
        if(op<=0xc1) a.immediate=1;
    } else return {};
    if(a.family==Family::binary) {
        constexpr const char* names[]={"add","or","adc","sbb","and","sub","xor","cmp","test"};
        a.name=names[a.kind];
    }
    a.length=(p[1]>=0xc0?2u:memory_operand(p,n).length)+a.immediate;
    if(a.length>n) return {};
    a.length+=prefix+unsigned(escaped);
    return a;
}

std::optional<Decoded> subset(const std::uint8_t* p,std::size_t n) {
    if(!n) return {};
    const auto op=p[0];
    if(op==0x66 && n>=8 && p[1]==0x2e && p[2]==0x8e && p[3]==0x1d)
        return Decoded{8,"mov"};
    if(op==0x66 && n>=4 && p[1]==0x36 && p[2]==0x89 && p[3]<0xc0)
        return Decoded{2+memory_operand(p+2,n-2).length,"mov"};
    if(op==0xc8 && n>=4 && p[3]==0) return Decoded{4,"enter"};
    if(op==0xc9) return Decoded{1,"leave"};
    if(op==0x0f && n>=3 && (p[1]==0xb6 || p[1]==0xb7))
        return Decoded{p[2]>=0xc0?3u:1+memory_operand(p+1,n-1).length,"movzx"};
    if(op==0xf8) return Decoded{1,"clc"};
    if(op==0xff && n>=2 && p[1]<0xc0 && !(p[1]&0x38))
        return Decoded{memory_operand(p,n).length,"inc"};
    if((op==0xf2 || op==0xf3) && n>=2 && (p[1]==0xa4 || p[1]==0xa5))
        return Decoded{2,p[1]==0xa4?"movsb":"movsd"};
    if(op==0xfc || op==0xfd) return Decoded{1,op==0xfc?"cld":"std"};
    if(op==0xa5) return Decoded{1,"movsd"};
    if(op==0xa4 || op==0xaa) return Decoded{1,op==0xa4?"movsb":"stosb"};
    if(op==0xf3 && n>=2 && p[1]==0xaa) return Decoded{2,"stosb"};
    if(op==0xf3 && n>=2 && p[1]==0xae) return Decoded{2,"scasb"};
    if(op==0x3e && n>=6 && p[1]>=0xb8 && p[1]<=0xbf) return Decoded{6,"mov"};
    if(op==0xab) return Decoded{1,"stosd"};
    if(op==0xf3 && n>=2 && p[1]==0xab) return Decoded{2,"stosd"};
    if(op==0x9b) return Decoded{1,"fwait"};
    if(op==0x9e) return Decoded{1,"sahf"};
    if(n>=2) {
        if(op==0xd9) {
            if(p[1]==0xe8) return Decoded{2,"fld1"};
            if(p[1]==0xee) return Decoded{2,"fldz"};
            if(p[1]==0xe0) return Decoded{2,"fchs"};
            if((p[1]&0xf8)==0xc0) return Decoded{2,"fld"};
            if(p[1]<0xc0 && (p[1]&0x38)==0x28)
                return Decoded{memory_operand(p,n).length,"fldcw"};
        }
        if((op==0xdd || op==0xdc) && p[1]<0xc0 &&
           (p[1]&0x38)==(op==0xdd?0:0x18))
            return Decoded{memory_operand(p,n).length,op==0xdd?"fld":"fcomp"};
        if(op==0xd9 && (p[1]&0xf8)==0xc8) return Decoded{2,"fxch"};
        if(op==0xd8 && (p[1]&0xf8)==0xf0) return Decoded{2,"fdiv"};
        if(op==0xde && p[1]==0xc9) return Decoded{2,"fmulp"};
        if(op==0xde && p[1]==0xe9) return Decoded{2,"fsubp"};
        if(op==0xde && p[1]==0xf9) return Decoded{2,"fdivp"};
        if(op==0xde && p[1]==0xd9) return Decoded{2,"fcompp"};
        if(op==0xdf && p[1]==0xe0) return Decoded{2,"fnstsw"};
        if(op==0x66 && (p[1]&0xf0)==0x50)
            return Decoded{2,p[1]<0x58?"push":"pop"};
        if(op==0x66 && n>=3 && p[1]==0x87 && p[2]<0xc0)
            return Decoded{1+memory_operand(p+1,n-1).length,"xchg"};
    }
    if(op==0xdb && n>=2 && p[1]==0xe3) return Decoded{2,"fninit"};
    if(op==0xd9 && n>=2 && p[1]<0xc0 && (p[1]&0x38)==0x38)
        return Decoded{memory_operand(p,n).length,"fnstcw"};
    if(op==0x25 && n>=5) return Decoded{5,"and"};
    if(op==0x04 && n>=2) return Decoded{2,"add"};
    if(op==0x2c && n>=2) return Decoded{2,"sub"};
    if(op==0x24 && n>=2) return Decoded{2,"and"};
    if(op==0xac) return Decoded{1,"lodsb"};
    if(op==0x06 || op==0x1e) return Decoded{1,"push"};
    if(op==0x07) return Decoded{1,"pop"};
    if(op==0xff && n>=2 && (p[1]&0x38)==0x10) {
        const auto length=p[1]>=0xc0 ? 2u : memory_operand(p,n).length;
        return Decoded{length,"call",Flow::call};
    }
    if(op==0x1f) return Decoded{1,"pop"};
    if(op==0x2d && n>=5) return Decoded{5,"sub"};
    if(op==0x05 && n>=5) return Decoded{5,"add"};
    if(op==0x0d && n>=5) return Decoded{5,"or"};
    if(op==0x3c && n>=2) return Decoded{2,"cmp"};
    if(op==0x3d && n>=5) return Decoded{5,"cmp"};
    if(op==0x66 && n>=4 && p[1]==0x3d) return Decoded{4,"cmp"};
    if(op==0xcd && n>=2) return Decoded{2,"int",Flow::stop};
    if(op==0xfa || op==0xfb) return Decoded{1,op==0xfa?"cli":"sti"};
    if(op>=0xa0 && op<=0xa3 && n>=5) return Decoded{5,"mov"};
    if(op==0x66 && n>=6 && (p[1]==0xa1 || p[1]==0xa3)) return Decoded{6,"mov"};
    if(op==0xc2 && n>=3) return Decoded{3,"ret",Flow::ret};
    if(op==0x6a && n>=2) return Decoded{2,"push"};
    if(op==0x0c && n>=2) return Decoded{2,"or"};
    if(op==0xc3) return Decoded{1,"ret",Flow::ret};
    if(op==0x90) return Decoded{1,"nop"};
    if(op>=0xb8 && op<=0xbf && n>=5) return Decoded{5,"mov"};
    if(op>=0x40 && op<=0x4f) return Decoded{1,op<0x48?"inc":"dec"};
    if(op>=0x50 && op<=0x5f) return Decoded{1,op<0x58?"push":"pop"};
    if(op==0xa8 && n>=2) return Decoded{2,"test"};
    if(op==0x0f && n>=2 && (p[1]&0xf6)==0xa0)
        return Decoded{2,(p[1]&1)?"pop":"push"};
    const bool near_branch=op==0x0f && n>=6 && (p[1]&0xf0)==0x80;
    if(near_branch || ((op==0xe8 || op==0xe9) && n>=5)) {
        const auto raw=little32(p+(near_branch?2:1));
        const auto delta=raw<0x80000000u?std::int64_t(raw):std::int64_t(raw)-0x100000000LL;
        if(near_branch) return Decoded{6,"branch",Flow::conditional,static_cast<std::int32_t>(delta)};
        if(op==0xe9) return Decoded{5,"jmp",Flow::jump,static_cast<std::int32_t>(delta)};
        return Decoded{5,"call",Flow::call,static_cast<std::int32_t>(delta)};
    }
    if(n<2) return {};
    if(op>=0xb0 && op<=0xb7) return Decoded{2,"mov"};
    if(op==0x66 && n>=4 && p[1]>=0xb8 && p[1]<=0xbf) return Decoded{4,"mov"};
    if(op==0xeb || (op>=0x70 && op<=0x7f)) {
        const auto displacement=p[1]<128?int(p[1]):int(p[1])-256;
        return Decoded{2,"branch",op==0xeb?Flow::jump:Flow::conditional,displacement};
    }
    if(op==0x8d && p[1]<0xc0) return Decoded{memory_operand(p,n).length,"lea"};
    if(auto a=parse_operation(p,n)) return Decoded{a->length,a->name};
    return {};
}

std::string reg(unsigned code) {
    constexpr const char* names[]={"eax","ecx","edx","ebx","esp","ebp","esi","edi"};
    return std::string("Register::")+names[code&7];
}

// Byte codes 4..7 select AH, CH, DH and BH in legacy mode.
std::string read_reg(unsigned code,unsigned bytes) {
    if(bytes==1) return std::string(code&4?"c.high8(":"c.low8(")+reg(code&3)+")";
    return std::string(bytes==2?"c.low16(":"c.get(")+reg(code)+")";
}
std::string write_reg(unsigned code,unsigned bytes) {
    if(bytes==1) return std::string(code&4?"c.set_high8(":"c.set_low8(")+reg(code&3)+", ";
    return std::string(bytes==2?"c.set_low16(":"c.set(")+reg(code)+", ";
}

void emit_operation(std::ostream& out,const std::uint8_t* p,std::size_t length) {
    const auto op=p[0];
    if(op==0x90) return;
    if(op==0xab || (op==0xf3 && p[1]==0xab)) {
        out<<"    stosd(c, mem, budget, "<<(op==0xf3?"true":"false")<<");\n";
        return;
    }
    if(op==0x6a) {
        const auto value=p[1]<128?unsigned(p[1]):0xffffff00u|p[1];
        out<<"    push32(c, mem, "<<value<<"u);\n";
        return;
    }
    if(op==0x04 || op==0x2c) {
        out<<"    c.set_low8(Register::eax, static_cast<std::uint8_t>("
           <<(op==0x04?"add":"sub")<<"(c, Width::byte, c.low8(Register::eax), "
           <<unsigned(p[1])<<"u)));\n";
        return;
    }
    if(op==0x24 || op==0x0c) {
        out<<"    c.set_low8(Register::eax, static_cast<std::uint8_t>(logic(c, Width::byte, "
           <<(op==0x24?"Logic::bit_and":"Logic::bit_or")<<", c.low8(Register::eax), "<<unsigned(p[1])<<"u)));\n";
        return;
    }
    if(op==0xac) {
        out<<"    c.set_low8(Register::eax, mem.read8(c.ds_address(c.get(Register::esi), 1)));\n"
             "    c.set(Register::esi, c.get(Register::esi)+(c.has(flag::df)?0xffffffffu:1u));\n";
        return;
    }
    if(op==0xa8) {
        out<<"    test_bits(c, Width::byte, c.low8(Register::eax), "<<unsigned(p[1])<<"u);\n";
        return;
    }
    if(op==0x0f && (p[1]&0xf6)==0xa0) {
        const auto seg=(p[1]&8)?"gs":"fs";
        if(p[1]&1)
            out<<"    c.set_selector(Segment::"<<seg<<", static_cast<std::uint16_t>(pop32(c, mem)));\n";
        else out<<"    push32(c, mem, c.selector(Segment::"<<seg<<"));\n";
        return;
    }
    if(op==0x06 || op==0x1e) {
        out<<"    push32(c, mem, c.selector(Segment::"<<(op==0x06?"es":"ds")<<"));\n";
        return;
    }
    if(op==0x07) {
        out<<"    c.set_selector(Segment::es, static_cast<std::uint16_t>(pop32(c, mem)));\n";
        return;
    }
    if(op==0x1f) {
        out<<"    c.set_selector(Segment::ds, static_cast<std::uint16_t>(pop32(c, mem)));\n";
        return;
    }
    if(op==0x9b) return; // Synchronous FPU, no deferred exceptions.
    if(op==0x9e) {
        out<<"    c.eflags=(c.eflags&~0xd5u)|(c.high8(Register::eax)&0xd5u);\n";
        return;
    }
    if(op==0x66 && (p[1]&0xf0)==0x50) {
        const auto r=reg(p[1]);
        if(p[1]<0x58)
            out<<"    mem.write16(c.get(Register::esp)-2u,c.low16("<<r<<"));\n"
                 "    c.set(Register::esp,c.get(Register::esp)-2u);\n";
        else
            out<<"    { const auto word=mem.read16(c.get(Register::esp));\n"
                 "      c.set(Register::esp,c.get(Register::esp)+2u);\n"
                 "      c.set_low16("<<r<<",word); }\n";
        return;
    }
    if(op==0xdb) {out<<"    c.fpu.reset();\n"; return;}
    if(op==0xdf) {out<<"    c.set_low16(Register::eax,c.fpu.status_word());\n"; return;}
    if(op==0xdd || op==0xdc) {
        const auto operand=memory_operand(p,length);
        const auto addr=operand.stack?operand.address:"c.ds_address("+operand.address+", 8u)";
        out<<"    { const auto bytes=mem.read("<<addr<<",8); std::uint64_t bits=0;\n"
             "      for(unsigned i=0;i<8;++i) bits|=std::uint64_t(bytes[i])<<(8*i);\n"
             "      c.fpu."<<(op==0xdd?"push":"compare_pop")
           <<"(recomp::x87::from_binary64(bits)); }\n";
        return;
    }
    if(op==0xd9 && (p[1]&0xf8)==0xc8) {
        const auto index=unsigned(p[1]&7);
        out<<"    { const auto x=c.fpu.st(0); c.fpu.set_st(0,c.fpu.st("<<index
           <<")); c.fpu.set_st("<<index<<",x); }\n";
        return;
    }
    if(op==0xd8) {
        out<<"    recomp::x87::apply(c.fpu,recomp::x87::Operation::divide,"
           <<unsigned(p[1]&7)<<");\n";
        return;
    }
    if(op==0xde && (p[1]==0xc9 || p[1]==0xe9)) {
        out<<"    recomp::x87::apply_pop(c.fpu,recomp::x87::Operation::"
           <<(p[1]==0xc9?"multiply":"subtract")<<");\n";
        return;
    }
    if(op==0xde) {
        out<<(p[1]==0xf9?"    c.fpu.divide_pop();\n":"    c.fpu.compare_pop_twice();\n");
        return;
    }
    if(op==0xd9 && p[1]>=0xc0) {
        if(p[1]==0xe8) out<<"    c.fpu.push({1ull<<63,0x3fff});\n";
        else if(p[1]==0xee) out<<"    c.fpu.push({});\n";
        else if(p[1]==0xe0)
            out<<"    { auto v=c.fpu.st(0); v.sign_exponent^=0x8000; c.fpu.set_st(0,v); }\n";
        else out<<"    c.fpu.push(c.fpu.st("<<unsigned(p[1]&7)<<"));\n";
        return;
    }
    if(op==0xd9 || (op==0x66 && p[1]==0x87)) {
        const unsigned skip=op==0x66?1:0;
        const auto operand=memory_operand(p+skip,length-skip);
        const auto addr=operand.stack?operand.address:"c.ds_address("+operand.address+", 2u)";
        if(skip) {
            const auto r=reg(p[2]>>3);
            out<<"    { const auto addr="<<addr<<"; const auto word=mem.read16(addr);\n"
                 "      mem.write16(addr,c.low16("<<r<<")); c.set_low16("<<r<<",word); }\n";
        } else if((p[1]&0x38)==0x28)
            out<<"    c.fpu.set_control_word(mem.read16("<<addr<<"));\n";
        else out<<"    mem.write16("<<addr<<", c.fpu.control_word());\n";
        return;
    }
    if(op==0x05 || op==0x2d) {
        out<<"    c.set(Register::eax, "<<(op==0x05?"add":"sub")
           <<"(c, Width::dword, c.get(Register::eax), "
           <<little32(p+1)<<"u));\n";
        return;
    }
    if(op==0x0d || op==0x25) {
        out<<"    c.set(Register::eax, logic(c, Width::dword, Logic::"
           <<(op==0x25?"bit_and":"bit_or")<<", c.get(Register::eax), "
           <<little32(p+1)<<"u));\n";
        return;
    }
    if(op==0x66 && p[1]==0x2e) {
        out<<"    c.restore_ds(mem, "<<little32(p+4)<<"u);\n";
        return;
    }
    if(op==0x66 && p[1]==0x36) {
        // SS uses the same flat address space as push32/pop32.
        out<<"    mem.write16("<<memory_operand(p+2,length-2).address
           <<", c.low16("<<reg(p[3]>>3)<<"));\n";
        return;
    }
    if(op==0xc8) {
        const unsigned size=unsigned(p[1])+(unsigned(p[2])<<8);
        out<<"    push32(c, mem, c.get(Register::ebp));\n"
             "    c.set(Register::ebp, c.get(Register::esp));\n"
             "    c.set(Register::esp, c.get(Register::esp)-"<<size<<"u);\n";
        return;
    }
    if(op==0xc9) {
        out<<"    { const auto frame=c.get(Register::ebp);\n"
             "      c.set(Register::ebp, mem.read32(frame)); c.set(Register::esp,frame+4u); }\n";
        return;
    }
    if(op==0x0f && (p[1]==0xb6 || p[1]==0xb7)) {
        const unsigned width=p[1]==0xb6?1:2;
        out<<"    c.set("<<reg(p[2]>>3)<<", ";
        if(p[2]>=0xc0) out<<read_reg(p[2],width);
        else {
            const auto operand=memory_operand(p+1,length-1);
            const auto address=operand.stack?operand.address:
                "c.ds_address("+operand.address+", "+std::to_string(width)+"u)";
            out<<"mem.read"<<8*width<<"("<<address<<")";
        }
        out<<");\n";
        return;
    }
    if(op==0xf8) {out<<"    c.eflags &= ~flag::cf;\n"; return;}
    if(op==0xff) {
        const auto operand=memory_operand(p,length);
        const auto addr=operand.stack?operand.address:"c.ds_address("+operand.address+", 4u)";
        out<<"    { const auto addr="<<addr<<"; CpuState staged=c;\n"
             "      mem.write32(addr,inc(staged,Width::dword,mem.read32(addr)));\n"
             "      c.eflags=staged.eflags; }\n";
        return;
    }
    if((op==0xf2 || op==0xf3) && (p[1]==0xa4 || p[1]==0xa5)) {
        out<<"    string_store(c, mem, budget, true, true, "<<(p[1]==0xa4?1:4)<<");\n";
        return;
    }
    if(op==0xfc || op==0xfd) {
        out<<"    c.eflags "<<(op==0xfc?"&= ~":"|= ")<<"flag::df;\n";
        return;
    }
    if(op==0xa5) {
        out<<"    string_store(c, mem, budget, true, false, 4);\n";
        return;
    }
    if(op==0xa4 || op==0xaa || (op==0xf3 && p[1]!=0xae)) {
        out<<"    string_store(c, mem, budget, "<<(p[length-1]==0xa4?"true":"false")
           <<", "<<(op==0xf3?"true":"false")<<");\n";
        return;
    }
    if(op==0xf3) {
        out<<"    repe_scasb(c, mem, budget);\n";
        return;
    }
    if(op==0x3e) {
        emit_operation(out,p+1,length-1);
        return;
    }
    if(op==0xfa || op==0xfb) {
        out<<"    c.eflags "<<(op==0xfa?"&= ~":"|= ")<<"flag::interrupt_enable;\n";
        return;
    }
    const auto code=op==0x66?p[1]:op;
    if(code==0x3c || code==0x3d) {
        const unsigned bytes=op==0x66?2:code==0x3c?1:4;
        std::uint32_t value=0;
        for(unsigned i=0;i<bytes;++i) value|=std::uint32_t(p[length-bytes+i])<<(8*i);
        out<<"    compare(c, Width::"<<(bytes==1?"byte":bytes==2?"word":"dword")
           <<", "<<read_reg(0,bytes)<<", "<<value<<"u);\n";
        return;
    }
    if(code>=0xa0 && code<=0xa3) {
        const unsigned bytes=op==0x66?2:(code&1)?4:1;
        const auto address="c.ds_address("+std::to_string(little32(p+length-4))+"u, "+std::to_string(bytes)+"u)";
        if(code&2) out<<"    mem.write"<<8*bytes<<"("<<address<<", "<<read_reg(0,bytes)<<");\n";
        else out<<"    "<<write_reg(0,bytes)<<"mem.read"<<8*bytes<<"("<<address<<"));\n";
        return;
    }
    if(op>=0xb0 && op<=0xb7) {
        out<<"    "<<write_reg(op,1)<<unsigned(p[1])<<"u);\n";
        return;
    }
    if(op==0x66 && p[1]>=0xb8 && p[1]<=0xbf) {
        out<<"    "<<write_reg(p[1],2)<<(unsigned(p[2])+(unsigned(p[3])<<8))<<"u);\n";
        return;
    }
    if(op>=0xb8 && op<=0xbf) {
        std::uint32_t value=0;
        for(unsigned j=0;j<4;++j) value|=std::uint32_t(p[1+j])<<(8*j);
        out<<"    c.set("<<reg(op)<<", "<<value<<"u);\n";
        return;
    }
    if(op>=0x40 && op<=0x4f) {
        out<<"    c.set("<<reg(op)<<", "<<(op<0x48?"inc":"dec")
           <<"(c, Width::dword, c.get("<<reg(op)<<")));\n";
        return;
    }
    if(op>=0x50 && op<=0x5f) {
        if(op<0x58) out<<"    push32(c, mem, c.get("<<reg(op)<<"));\n";
        else out<<"    c.set("<<reg(op)<<", pop32(c, mem));\n";
        return;
    }
    if(op==0x8d) {
        out<<"    c.set("<<reg(p[1]>>3)<<", "<<memory_operand(p,length).address<<");\n";
        return;
    }
    const auto a=parse_operation(p,length).value();
    if(op==0x66) {++p; --length;}
    if(a.es || p[0]==0x0f) {++p; --length;}
    if(a.es && p[0]==0x66) {++p; --length;}
    const bool memory=p[1]<0xc0,store=memory && !a.reverse;
    const auto width=a.bytes==1?"Width::byte":a.bytes==2?"Width::word":"Width::dword";
    const auto bits=std::to_string(a.bytes*8);
    const auto dest=a.reverse?p[1]>>3:p[1];
    out<<"    {\n";
    if(a.es) out<<"        const auto address=c.es_address("<<memory_operand(p,length).address
                <<", "<<a.bytes<<"u);\n";
    else if(memory) {
        const auto operand=memory_operand(p,length);
        out<<"        const auto address=";
        if(operand.stack) out<<operand.address;
        else out<<"c.ds_address("<<operand.address<<", "<<a.bytes<<"u)";
        out<<";\n";
    }
    std::string lhs=memory?"mem.read"+bits+"(address)":read_reg(p[1],a.bytes);
    std::string rhs=read_reg(p[1]>>3,a.bytes);
    if(a.family==Family::segment) {
        constexpr const char* names[]={"es","cs","ss","ds","fs","gs"};
        const auto segment=std::string("Segment::")+names[a.kind];
        if(p[0]==0x8e) out<<"        c.set_selector("<<segment<<", "<<lhs<<");\n";
        else if(a.es && a.kind==3) out<<"        c.save_ds(mem, address);\n";
        else if(memory) out<<"        mem.write16(address, c.selector("<<segment<<"));\n";
        else out<<"        "<<write_reg(p[1],a.bytes)<<"c.selector("<<segment<<"));\n";
        out<<"    }\n";
        return;
    }
    if(a.reverse) std::swap(lhs,rhs);
    if(a.immediate) {
        std::uint32_t value=0;
        for(unsigned i=0;i<a.immediate;++i)
            value|=std::uint32_t(p[length-a.immediate+i])<<(8*i);
        if((p[0]==0x83 || p[0]==0x6b) && value>=128) value|=0xffffff00u;
        if(a.family==Family::imul) lhs=rhs; // Source is r/m, not the old destination.
        rhs=std::to_string(value)+"u";
    }
    if(a.family==Family::product) {
        out<<"        "<<(a.kind<2?"multiply":"divide")<<"_accumulator(c, "<<width
           <<", Signedness::"<<((a.kind&1)?"signed_value":"unsigned_value")<<", "<<lhs<<");\n    }\n";
        return;
    }
    if((a.family==Family::shift || a.family==Family::rotate) && !a.immediate)
        rhs=p[0]>=0xd2?"c.low8(Register::ecx)":"1u";
    if(a.family==Family::imul) {
        out<<"        const auto result=multiply(c, "<<width<<", Signedness::signed_value, "
           <<lhs<<", "<<rhs<<").low;\n";
    } else if(a.family==Family::move) {
        out<<"        const auto result="<<rhs<<";\n";
    } else {
        out<<"        const auto lhs="<<lhs<<";\n        const auto rhs="<<rhs<<";\n";
        if(a.kind>=7) {
            out<<"        "<<(a.kind==7?"compare":"test_bits")<<"(c, "<<width<<", lhs, rhs);\n    }\n";
            return;
        }
        // A faulting store must not publish the arithmetic flags.
        if(store) out<<"        CpuState staged=c;\n";
        constexpr const char* fn[]={"add","logic","add","sub","logic","sub","logic"};
        out<<"        const auto result="<<(a.family==Family::shift?"shift":
            a.family==Family::rotate?"rotate":fn[a.kind])
           <<"("<<(store?"staged":"c")<<", "<<width<<", ";
        if(a.family==Family::shift) out<<"Shift::"<<a.name<<", ";
        if(a.family==Family::rotate) out<<"Rotate::"<<a.name<<", ";
        if(a.kind==1) out<<"Logic::bit_or, ";
        if(a.kind==4) out<<"Logic::bit_and, ";
        if(a.kind==6) out<<"Logic::bit_xor, ";
        out<<"lhs, rhs";
        if(a.kind==2 || a.kind==3) out<<", c.has(flag::cf)";
        out<<");\n";
    }
    const auto value="static_cast<std::uint"+bits+"_t>(result)";
    if(store) {
        out<<"        mem.write"<<bits<<"(address, "<<value<<");\n";
        if(a.family!=Family::move) out<<"        c.eflags=staged.eflags;\n";
    } else {
        out<<"        "<<write_reg(dest,a.bytes)<<value<<");\n";
    }
    out<<"    }\n";
}

std::string translate(const Bytes& data,bool fragment,const std::string& name="translated") {
    if(data.empty()) throw std::invalid_argument("Empty input");
    Decoder decoder=subset;
#ifdef RECOMP_CHECK_ZYDIS
    const auto actual=make_zydis32_decoder();
    decoder=[&](const std::uint8_t* p,std::size_t n) {
        auto expected=subset(p,n);
        if(expected) {
            auto decoded=actual(p,n);
            if(!decoded || decoded->length!=expected->length || decoded->flow!=expected->flow ||
               decoded->displacement!=expected->displacement || decoded->wrap16)
                throw std::runtime_error("Zydis disagrees with subset decoder");
        }
        return expected;
    };
#endif
    // Check the real call category before making indirect calls fragment exits.
    if(fragment) decoder=[decode=decoder](const std::uint8_t* p,std::size_t n) {
        auto d=decode(p,n);
        if(d && d->flow==Flow::call && !d->displacement) d->flow=Flow::stop;
        return d;
    };
    const auto blocks=analyze(data,0,decoder,4096);
    std::vector<std::uint32_t> returns;
    for(const auto& block:blocks) {
        const auto& last=block.instructions.back();
        if(last.decoded.flow==Flow::call) {
            if(fragment && last.address+5==data.size() && block.edges.at(0).target &&
               *block.edges.at(0).target>=data.size()) continue;
            for(const auto& edge:block.edges)
                if(!edge.target || *edge.target>=data.size())
                    throw std::runtime_error("External call or missing continuation");
            returns.push_back(last.address+5);
        }
    }
    std::ostringstream out;
    out<<"#include \"recomp/cpu.hpp\"\n#include \"recomp/x87_math.hpp\"\n#include <cstddef>\n#include <stdexcept>\n"
          "using namespace recomp::x86;\n"
          "std::uint32_t "<<name<<"(CpuState& c, recomp::GuestMemory& mem, std::size_t budget) {\n"
          "    (void)c; (void)mem;\n";
    if(!returns.empty()) out<<"    std::vector<std::uint32_t> returns;\n";
    out<<"    goto block_0;\n";
    for(const auto& block:blocks) {
        out<<"block_"<<block.address<<":\n"
              "    if (!budget) throw std::runtime_error(\"Block limit exceeded\");\n"
              "    --budget;\n";
        for(const auto& line:block.instructions) {
            if(line.decoded.flow==Flow::next) emit_operation(out,data.data()+line.address,line.decoded.length);
        }
        const auto& last=block.instructions.back();
        if(last.decoded.flow==Flow::stop && data[last.address]==0xff) {
            const auto* p=data.data()+last.address;
            out<<"    throw GuestIndirectCall(";
            if(p[1]>=0xc0) out<<"c.get("<<reg(p[1])<<")";
            else {
                const auto operand=memory_operand(p,last.decoded.length);
                out<<"mem.read32(";
                if(operand.stack) out<<operand.address;
                else out<<"c.ds_address("<<operand.address<<", 4u)";
                out<<")";
            }
            out<<", "<<last.address+last.decoded.length<<"u);\n";
            continue;
        }
        if(last.decoded.flow==Flow::stop) {
            out<<"    throw GuestInterrupt("<<unsigned(data[last.address+1])<<"u, "
               <<last.address+last.decoded.length<<"u);\n";
            continue;
        }
        if(last.decoded.flow==Flow::ret) {
            if(data[last.address]==0xc2) {
                if(!fragment || !returns.empty())
                    throw std::runtime_error("RET imm16 requires a standalone fragment");
                const unsigned bytes=data[last.address+1]+256u*data[last.address+2];
                out<<"    throw GuestReturn{"<<bytes<<"u};\n";
            } else if(returns.empty()) out<<"    return c.get(Register::eax);\n";
            else out<<"    goto return_site;\n";
            continue;
        }
        if(last.decoded.flow==Flow::call) {
            if(fragment && last.address+5==data.size()) {
                out<<"    throw GuestCall("<<*block.edges.at(0).target<<"u, "
                   <<last.address+5<<"u);\n";
                continue;
            }
            out<<"    returns.push_back("<<last.address+5<<"u);\n"
                  "    push32(c, mem, returns.back());\n"
                  "    goto block_"<<*block.edges.at(0).target<<";\n";
            continue;
        }
        for(const auto& edge:block.edges) {
            if(!edge.target || (*edge.target>=data.size() &&
               (!fragment || last.decoded.flow==Flow::next)))
                throw std::runtime_error("Unresolved target or missing return");
            out<<"    ";
            if(last.decoded.flow==Flow::conditional && edge.kind==EdgeKind::branch)
                out<<"if (condition(c, static_cast<Condition>("<<unsigned(data[last.address+(last.decoded.length==6?1:0)]&15)<<"))) ";
            if(*edge.target>=data.size())
                out<<"throw GuestBranch("<<*edge.target<<"u);\n";
            else out<<"goto block_"<<*edge.target<<";\n";
        }
    }
    if(!returns.empty()) {
        out<<"return_site:\n"
             "    if (returns.empty()) return c.get(Register::eax);\n"
             "    if (mem.read32(c.get(Register::esp)) != returns.back())\n"
             "        throw std::runtime_error(\"Unexpected guest return address\");\n"
             "    returns.pop_back();\n"
             "    switch (pop32(c, mem)) {\n";
        for(auto site:returns) out<<"    case "<<site<<"u: goto block_"<<site<<";\n";
        out<<"    default: throw std::runtime_error(\"Invalid return site\");\n    }\n";
    }
    out<<"}\n"
         "std::uint32_t "<<name<<"(CpuState& c, std::size_t budget) {\n"
         "    recomp::GuestMemory mem;\n"
         "    return "<<name<<"(c, mem, budget);\n}\n";
    return out.str();
}
}

#ifdef RECOMP_PROBE_GENERATOR
std::string emit_fragment(const std::vector<std::uint8_t>& bytes,const std::string& name) {
    return translate(bytes,true,name);
}
#else
int main(int argc,char** argv) {
    const bool fragment=argc>1 && std::string(argv[1])=="--fragment";
    const int input=fragment?2:1;
    if(argc!=input+1 && argc!=input+2) {
        std::cerr<<"Usage: x86-emit [--fragment] \"hex bytes\" [output.cpp]\n";
        return 2;
    }
    try {
        const auto source=translate(recomp::x86::parse_hex(argv[input]),fragment);
        if(argc==input+1) std::cout<<source;
        else {
            std::ofstream file;
            file.exceptions(std::ios::failbit|std::ios::badbit);
            file.open(argv[input+1]);
            file<<source;
            file.close();
        }
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
#endif
