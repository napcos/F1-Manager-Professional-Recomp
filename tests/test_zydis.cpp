#include "recomp/x86.hpp"
#include <iostream>
#include <stdexcept>
int main() {
    try {
        const auto decoder=recomp::x86::make_zydis32_decoder();
        const auto a=recomp::x86::scan({0x90,0xb8,0x01,0,0,0,0xc3},0x1000,decoder);
        if(a.size()!=3||a[0].decoded.mnemonic!="nop"||a[0].decoded.length!=1||
           a[1].decoded.mnemonic!="mov"||a[1].decoded.length!=5||
           a[2].decoded.mnemonic!="ret"||a[2].address!=0x1006) return 1;
        try { recomp::x86::scan({0xb8},0,decoder); }
        catch(const std::runtime_error&) { return 0; }
        return 1;
    } catch(const std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}
}
