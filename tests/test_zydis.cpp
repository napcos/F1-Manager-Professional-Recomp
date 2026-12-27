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
        using namespace recomp::x86;
        const auto graph=analyze({0x75,0x01,0x90,0xc3},0x1000,decoder);
        if(graph.size()!=3 || graph[0].edges.size()!=2 ||
           graph[0].edges[0].target!=0x1003 || graph[0].edges[1].target!=0x1002 ||
           !graph[2].edges.empty()) return 1;
        const auto loop=analyze({0x90,0xeb,0xfd},0x1000,decoder);
        if(loop.size()!=1 || loop.at(0).edges.at(0).target!=0x1000) return 1;
        const auto call=analyze({0xe8,1,0,0,0,0xc3,0xc3},0,decoder);
        if(call.size()!=3 || call.at(0).edges.at(0).target!=6 ||
           call.at(0).edges.at(0).kind!=EdgeKind::call) return 1;
        const auto indirect=analyze({0xff,0xe0},0,decoder);
        if(indirect.at(0).edges.at(0).target) return 1;
        try { recomp::x86::scan({0xb8},0,decoder); }
        catch(const std::runtime_error&) { return 0; }
        return 1;
    } catch(const std::exception& e) {std::cerr<<e.what()<<"\n";return 1;}
}
