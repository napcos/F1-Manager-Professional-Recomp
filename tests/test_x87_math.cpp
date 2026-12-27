#include "recomp/x87_math.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace recomp::x87;
void check(bool value) {if(!value) throw std::runtime_error("Unexpected value");}
template<class F> void rejects(F f) {
    try {f();} catch (const std::exception&) {return;}
    throw std::runtime_error("Expected rejection");
}
int main() {
    int passed=0,failed=0;
    auto test=[&](const char* name,auto f) {
        try {f();++passed;}
        catch(const std::exception& e){++failed;std::cerr<<name<<" "<<e.what()<<"\n";}
    };
    constexpr auto high=std::uint64_t{1}<<63;
    const auto one=from_integer(1),two=from_integer(2),three=from_integer(3);
    const auto half=Extended80{high,0x3ffe};
    test("integer boundaries",[]{
        for(auto i:{std::numeric_limits<std::int64_t>::min(),std::int64_t{-1},std::int64_t{0},
                    std::int64_t{1},std::numeric_limits<std::int64_t>::max()})
            check(to_integer(from_integer(i))==i);
    });
    test("integer overflow",[&]{rejects([&]{to_integer({high,0x403e});});});
    test("ties even",[&]{check(to_integer(half)==0);
        check(to_integer(calculate(Operation::add,one,half))==2);
        check(to_integer(calculate(Operation::add,two,half))==2);});
    test("directed integer rounding",[&]{check(to_integer(half,0x0b7f)==1);
        check(to_integer({high,0xbffe},0x077f)==-1);
        check(to_integer({high,1},0x0b7f)==1);});
    test("subtract",[&]{check(to_integer(calculate(Operation::subtract,one,three))==-2);});
    test("multiply",[&]{check(to_integer(calculate(Operation::multiply,from_integer(-8),three))==-24);});
    test("divide",[&]{auto q=calculate(Operation::divide,one,three);
        check(q.significand==0xaaaaaaaaaaaaaaabull&&q.sign_exponent==0x3ffd);});
    test("precision and ties",[&]{
        for(auto pc:{0u,2u,3u}) {
            const unsigned p=pc==0?24:pc==2?53:64;
            const Extended80 delta{high,static_cast<std::uint16_t>(0x3fff-p)};
            const auto cw=static_cast<std::uint16_t>((pc<<8)|0x7f);
            check(calculate(Operation::add,one,delta,cw).significand==high);
            check(calculate(Operation::add,one,delta,cw|0x800).significand==high+(std::uint64_t{1}<<(64-p)));
        }
    });
    test("alignment sticky",[&]{const Extended80 tiny{high,1};
        check(calculate(Operation::add,one,tiny,0x0b7f).significand==high+1);
        auto below=calculate(Operation::subtract,one,tiny,0x077f);
        check(below.significand==~std::uint64_t{0}&&below.sign_exponent==0x3ffe);});
    test("signed zero",[&]{check(calculate(Operation::subtract,one,one,0x077f).sign_exponent==0x8000);
        check(calculate(Operation::multiply,{},from_integer(-3)).sign_exponent==0x8000);});
    test("stack commit",[&]{State s;s.push(two);s.push(three);apply(s,Operation::multiply,1);
        check(to_integer(s.st(0))==6&&to_integer(s.st(1))==2&&s.top()==6);});
    test("stack failure atomic",[&]{State s;s.push({});s.push(one);rejects([&]{apply(s,Operation::divide,1);});
        check(s.st(0).to_bytes()==one.to_bytes()&&s.top()==6);});
    test("special rejected",[&]{rejects([&]{calculate(Operation::add,{high,0x7fff},one);});});
    test("out of range",[&]{rejects([&]{calculate(Operation::multiply,{high,0x7ffe},two);});
        rejects([&]{calculate(Operation::divide,{high,1},two);});});
    test("reserved precision",[&]{rejects([&]{calculate(Operation::add,one,two,0x017f);});});
    std::cout<<passed<<" passed, "<<failed<<" failed\n";
    return failed?1:0;
}
