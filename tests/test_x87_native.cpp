#include "recomp/x87_math.hpp"
#include <iostream>
#include <random>
using namespace recomp::x87;
// Linux x64 hardware reference. Save and restore the caller's x87 environment.
Extended80 hardware(Operation op,Extended80 a,Extended80 b,std::uint16_t cw) {
    auto x=a.to_bytes(),y=b.to_bytes();
    std::array<std::uint8_t,10> out{};
    alignas(16) unsigned char environment[32]{};
#define RUN(ins) asm volatile("fnstenv %1; fldcw %2; fldt %3; fldt %4; " ins "; fstpt %0; fldenv %1" \
    : "=m"(out), "=&m"(environment) : "m"(cw), "m"(y), "m"(x) : "st","st(1)","memory")
    switch(op) {
        case Operation::add:RUN("faddp");break;
        case Operation::subtract:RUN("fsubp");break;
        case Operation::multiply:RUN("fmulp");break;
        case Operation::divide:RUN("fdivp");break;
    }
#undef RUN
    return Extended80::from_bytes(out);
}
int main() {
    std::mt19937_64 random(1234);
    unsigned total=0;
    for(unsigned pc:{0u,2u,3u}) for(unsigned rc=0;rc<4;++rc) {
        const auto cw=static_cast<std::uint16_t>(0x7f|(pc<<8)|(rc<<10));
        for(unsigned i=0;i<256;++i) {
            auto operand=[&]{
                return Extended80{random()|(std::uint64_t{1}<<63),
                    static_cast<std::uint16_t>((0x3fff+int(random()%401)-200)|((random()&1)<<15))};
            };
            auto a=operand(),b=operand();
            if(i%2==0)b.sign_exponent=static_cast<std::uint16_t>((b.sign_exponent&0x8000)|(a.sign_exponent&0x7fff));
            for(auto op:{Operation::add,Operation::subtract,Operation::multiply,Operation::divide}) {
                const auto actual=calculate(op,a,b,cw),expected=hardware(op,a,b,cw);
                if(actual.to_bytes()!=expected.to_bytes()){
                    std::cerr<<"Mismatch op "<<int(op)<<" control "<<cw<<" case "<<i<<"\n";
                    return 1;
                }
                ++total;
            }
        }
    }
    std::cout<<total<<" normalized x87 arithmetic results matched hardware\n";
}
