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
};
// ModR/M and optional SIB for flat 32-bit MOV. Unsigned sums wrap at 32 bits.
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
    return {pos,expr};
}

std::optional<Decoded> subset(const std::uint8_t* p,std::size_t n) {
    if(!n) return {};
    const auto op=p[0];
    if(op==0xc3) return Decoded{1,"ret",Flow::ret};
    if(op==0x90) return Decoded{1,"nop"};
    if(op>=0xb8 && op<=0xbf && n>=5) return Decoded{5,"mov"};
    if(op>=0x40 && op<=0x4f) return Decoded{1,op<0x48?"inc":"dec"};
    if(op>=0x50 && op<=0x5f) return Decoded{1,op<0x58?"push":"pop"};
    if(op==0xe8 && n>=5) {
        const auto raw=little32(p+1);
        const auto delta=raw<0x80000000u?std::int64_t(raw):std::int64_t(raw)-0x100000000LL;
        return Decoded{5,"call",Flow::call,static_cast<std::int32_t>(delta)};
    }
    if(n<2) return {};
    if(op==0x89 || op==0x8b)
        return Decoded{p[1]>=0xc0?2u:memory_operand(p,n).length,"mov"};
    if(op==0xeb || (op>=0x70 && op<=0x7f)) {
        const auto displacement=p[1]<128?int(p[1]):int(p[1])-256;
        return Decoded{2,"branch",op==0xeb?Flow::jump:Flow::conditional,displacement};
    }
    if(p[1]<0xc0) return {};
    switch(op) {

        case 0x01:return Decoded{2,"add"};
        case 0x29:return Decoded{2,"sub"};
        case 0x39:return Decoded{2,"cmp"};
        case 0x85:return Decoded{2,"test"};
        case 0x31:return Decoded{2,"xor"};
        default:return {};
    }
}

std::string reg(unsigned code) {
    constexpr const char* names[]={"eax","ecx","edx","ebx","esp","ebp","esi","edi"};
    return std::string("Register::")+names[code&7];
}

void emit_operation(std::ostream& out,const std::uint8_t* p,std::size_t length) {
    const auto op=p[0];
    if(op==0x90) return;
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
    const auto dest=reg(p[1]),src=reg(p[1]>>3);
    if((op==0x89 || op==0x8b) && p[1]<0xc0) {
        const auto addr=memory_operand(p,length).address;
        if(op==0x89) out<<"    mem.write32("<<addr<<", c.get("<<src<<"));\n";
        else out<<"    c.set("<<src<<", mem.read32("<<addr<<"));\n";
        return;
    }
    const auto args="c.get("+dest+"), c.get("+src+")";
    switch(op) {
        case 0x8b:out<<"    c.set("<<src<<", c.get("<<dest<<"));\n";break;
        case 0x89:out<<"    c.set("<<dest<<", c.get("<<src<<"));\n";break;
        case 0x01:case 0x29:
            out<<"    c.set("<<dest<<", "<<(op==1?"add":"sub")
               <<"(c, Width::dword, "<<args<<"));\n";break;
        case 0x31:out<<"    c.set("<<dest<<", logic(c, Width::dword, Logic::bit_xor, "<<args<<"));\n";break;
        case 0x39:case 0x85:
            out<<"    "<<(op==0x39?"compare":"test_bits")<<"(c, Width::dword, "<<args<<");\n";break;
        default:throw std::runtime_error("Unhandled arithmetic opcode");
    }
}

std::string translate(const Bytes& data) {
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
    const auto blocks=analyze(data,0,decoder,4096);
    std::vector<std::uint32_t> returns;
    for(const auto& block:blocks) {
        const auto& last=block.instructions.back();
        if(last.decoded.flow==Flow::call) {
            for(const auto& edge:block.edges)
                if(!edge.target || *edge.target>=data.size())
                    throw std::runtime_error("External call or missing continuation");
            returns.push_back(last.address+5);
        }
    }
    std::ostringstream out;
    out<<"#include \"recomp/cpu.hpp\"\n#include <cstddef>\n#include <stdexcept>\n"
          "using namespace recomp::x86;\n"
          "std::uint32_t translated(CpuState& c, recomp::GuestMemory& mem, std::size_t budget) {\n"
          "    (void)mem;\n";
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
        if(last.decoded.flow==Flow::ret) {
            if(returns.empty()) out<<"    return c.get(Register::eax);\n";
            else out<<"    goto return_site;\n";
            continue;
        }
        if(last.decoded.flow==Flow::call) {
            out<<"    returns.push_back("<<last.address+5<<"u);\n"
                  "    push32(c, mem, returns.back());\n"
                  "    goto block_"<<*block.edges.at(0).target<<";\n";
            continue;
        }
        for(const auto& edge:block.edges) {
            if(!edge.target || *edge.target>=data.size())
                throw std::runtime_error("Unresolved target or missing return");
            out<<"    ";
            if(last.decoded.flow==Flow::conditional && edge.kind==EdgeKind::branch)
                out<<"if (condition(c, static_cast<Condition>("<<unsigned(data[last.address]&15)<<"))) ";
            out<<"goto block_"<<*edge.target<<";\n";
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
         "std::uint32_t translated(CpuState& c, std::size_t budget) {\n"
         "    recomp::GuestMemory mem;\n"
         "    return translated(c, mem, budget);\n}\n";
    return out.str();
}
}

int main(int argc,char** argv) {
    if(argc!=2 && argc!=3) {
        std::cerr<<"Usage: x86-emit \"hex bytes\" [output.cpp]\n";
        return 2;
    }
    try {
        const auto source=translate(recomp::x86::parse_hex(argv[1]));
        if(argc==2) std::cout<<source;
        else {
            std::ofstream file;
            file.exceptions(std::ios::failbit|std::ios::badbit);
            file.open(argv[2]);
            file<<source;
            file.close();
        }
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
