#include "recomp/x86.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace {
using namespace recomp::x86;
using Bytes=std::vector<std::uint8_t>;

// A whitelist for register-only examples. No memory addressing or prefixes.
std::optional<Decoded> subset(const std::uint8_t* p,std::size_t n) {
    if(!n) return {};
    const auto op=p[0];
    if(op==0xc3) return Decoded{1,"ret",Flow::ret};
    if(op==0x90) return Decoded{1,"nop"};
    if(op>=0xb8 && op<=0xbf && n>=5) return Decoded{5,"mov"};
    if(op>=0x40 && op<=0x4f) return Decoded{1,op<0x48?"inc":"dec"};
    if(n<2) return {};
    if(op==0xeb || (op>=0x70 && op<=0x7f)) {
        const auto displacement=p[1]<128?int(p[1]):int(p[1])-256;
        return Decoded{2,"branch",op==0xeb?Flow::jump:Flow::conditional,displacement};
    }
    if(p[1]<0xc0) return {};
    switch(op) {
        case 0x89:return Decoded{2,"mov"};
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

void emit_operation(std::ostream& out,const std::uint8_t* p) {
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
    const auto dest=reg(p[1]),src=reg(p[1]>>3);
    const auto args="c.get("+dest+"), c.get("+src+")";
    switch(op) {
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
    std::ostringstream out;
    out<<"#include \"recomp/cpu.hpp\"\n#include <cstddef>\n#include <stdexcept>\n"
          "using namespace recomp::x86;\n"
          "std::uint32_t translated(CpuState& c, std::size_t budget) {\n"
          "    goto block_0;\n";
    for(const auto& block:blocks) {
        out<<"block_"<<block.address<<":\n"
              "    if (!budget) throw std::runtime_error(\"Block limit exceeded\");\n"
              "    --budget;\n";
        for(const auto& line:block.instructions) {
            if(line.decoded.flow==Flow::next) emit_operation(out,data.data()+line.address);
        }
        const auto& last=block.instructions.back();
        if(last.decoded.flow==Flow::ret) {
            out<<"    return c.get(Register::eax);\n";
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
    out<<"}\n";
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
