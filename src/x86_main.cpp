#include "recomp/x86.hpp"
#include <iomanip>
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv) {
    const bool cfg=argc==3 && std::string(argv[1])=="--cfg";
    if(argc!=2 && !cfg) {
        std::cerr<<"Usage: x86-tool [--cfg] \"90 c3\"\n";
        return 2;
    }
    try {
        const auto bytes=recomp::x86::parse_hex(argv[argc-1]);
        if(bytes.empty()) throw std::invalid_argument("No bytes supplied");
        if(cfg) {
            using namespace recomp::x86;
            for(const auto& block:analyze(bytes,0,make_zydis32_decoder())) {
                std::cout<<"block 0x"<<std::hex<<block.address<<"\n";
                for(const auto& line:block.instructions)
                    std::cout<<"  0x"<<line.address<<" "<<line.decoded.mnemonic<<"\n";
                for(const auto& edge:block.edges) {
                    std::cout<<"  "<<(edge.kind==EdgeKind::call?"call":edge.kind==EdgeKind::branch?"branch":"next");
                    if(!edge.target) std::cout<<" unresolved";
                    else std::cout<<" 0x"<<*edge.target<<(*edge.target>=bytes.size()?" external":"");
                    std::cout<<"\n";
                }
            }
            return 0;
        }
        for(const auto& line:recomp::x86::scan(bytes,0,recomp::x86::make_zydis32_decoder()))
            std::cout<<std::hex<<std::setw(8)<<std::setfill('0')<<line.address
                     <<": "<<line.decoded.mnemonic<<" ("<<std::dec<<line.decoded.length<<" bytes)\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"Error: "<<e.what()<<"\n";
        return 1;
    }
}
