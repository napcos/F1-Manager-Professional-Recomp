#include "recomp/x86.hpp"
#include <iomanip>
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv) {
    if(argc!=2) {
        std::cerr<<"Usage: x86-tool \"90 c3\"\n";
        return 2;
    }
    try {
        const auto bytes=recomp::x86::parse_hex(argv[1]);
        if(bytes.empty()) throw std::invalid_argument("No bytes supplied");
        for(const auto& line:recomp::x86::scan(bytes,0,recomp::x86::make_zydis32_decoder()))
            std::cout<<std::hex<<std::setw(8)<<std::setfill('0')<<line.address
                     <<": "<<line.decoded.mnemonic<<" ("<<std::dec<<line.decoded.length<<" bytes)\n";
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"Error: "<<e.what()<<"\n";
        return 1;
    }
}
