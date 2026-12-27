#include "recomp/x86.hpp"
#include <iostream>
#include <stdexcept>
using namespace recomp::x86;
void check(bool v) {if(!v) throw std::runtime_error("Unexpected graph");}
template<class F> void rejects(F f) {
    try{f();}catch(const std::runtime_error&){return;}
    throw std::runtime_error("Bad input accepted");
}
int main() {
    // Tiny synthetic instruction alphabet independent of the Zydis backend.
    const Decoder d=[](auto p,std::size_t n)->std::optional<Decoded>{
        switch(*p) {
            case 0:return Decoded{1,"plain"};
            case 1:return Decoded{1,"ret",Flow::ret};
            case 2:case 3:case 4:
                if(n<2) return {};
                return Decoded{2,"transfer",*p==2?Flow::jump:*p==3?Flow::conditional:Flow::call,
                    p[1]<128?int(p[1]):int(p[1])-256};
            case 5:return Decoded{1,"indirect",Flow::jump};
            case 6:return Decoded{1,"halt",Flow::stop};
            case 7:return Decoded{1,"wrap",Flow::jump,1,true};
            default:return {};
        }
    };
    check(analyze({},0,d).empty());
    auto g=analyze({0,0,1,255},0,d);
    check(g.size()==1&&g[0].instructions.size()==3&&g[0].edges.empty());
    g=analyze({2,1,255,1},10,d);
    check(g.size()==2&&g[0].edges.at(0).target==13);
    g=analyze({0,0,3,253,1},0,d);
    check(g.size()==3&&g[1].address==1&&g[1].edges.size()==2&&g[1].edges[0].target==1);
    g=analyze({4,1,1,1},5,d);
    check(g.size()==3&&g[0].edges[0].kind==EdgeKind::call&&g[0].edges[1].target==7);
    check(!analyze({5},0,d).at(0).edges.at(0).target);
    check(analyze({2,20},0,d).at(0).edges.at(0).target==22);
    check(analyze({6,255},0,d).at(0).edges.empty());
    check(analyze({7},0xffff,d).at(0).edges.at(0).target==1);
    check(analyze({0},0xffffffffu,d).at(0).edges.at(0).target==0);
    rejects([&]{analyze({2,255},0,d);});
    rejects([&]{analyze({2},0,d);});
    rejects([&]{analyze({0,1},0,d,1);});
    rejects([&]{analyze({0,1},0xffffffffu,d);});
    std::cout<<"14 flow checks passed\n";
}
