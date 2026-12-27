#include "recomp/x87.hpp"
#include <iostream>
#include <stdexcept>

using namespace recomp::x87;
void check(bool v){if(!v)throw std::runtime_error("Unexpected result");}
template<class F> void rejects(F f){try{f();}catch(const std::exception&){return;}throw std::runtime_error("Invalid operation accepted");}
int main(){
    int passed=0,failed=0;
    auto test=[&](const char* name,auto f){try{f();++passed;std::cout<<"PASS "<<name<<"\n";}catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<"\n";}};
    constexpr Extended80 one{0x8000000000000000ull,0x3fff};
    constexpr Extended80 two{0x8000000000000000ull,0x4000};
    test("extended80 bytes",[]{const std::array<std::uint8_t,10> b{{1,2,3,4,5,6,7,8,9,10}};
        const auto v=Extended80::from_bytes(b);check(v.significand==0x0807060504030201ull&&v.sign_exponent==0x0a09&&v.to_bytes()==b);});
    test("one representation",[&]{const auto bytes=one.to_bytes();check(bytes[7]==0x80&&bytes[8]==0xff&&bytes[9]==0x3f);});
    test("tag classification",[&]{check(classify({})==Tag::zero&&classify({0,0x8000})==Tag::zero&&classify(one)==Tag::valid);
        check(classify({0x8000000000000000ull,0x7fff})==Tag::special&&classify({1,0})==Tag::special);
        check(classify({1,0x3fff})==Tag::special&&classify({0x8000000000000000ull,0})==Tag::special);});
    test("reset words",[]{State s;check(s.top()==0&&s.control_word()==0x037f&&s.status_word()==0&&s.tag_word()==0xffff);});
    test("push and physical tags",[&]{State s;s.push(one);check(s.top()==7&&s.tag_word()==0x3fff&&s.tag(0)==Tag::valid);
        s.push({});check(s.top()==6&&s.tag(0)==Tag::zero&&s.tag(1)==Tag::valid&&s.tag_word()==0x1fff);});
    test("LIFO",[&]{State s;s.push(one);s.push(two);check(s.st(0).sign_exponent==0x4000&&s.st(1).sign_exponent==0x3fff);
        check(s.pop().sign_exponent==0x4000&&s.pop().sign_exponent==0x3fff&&s.top()==0&&s.tag_word()==0xffff);});
    test("stack overflow preserves state",[&]{State s;for(int i=0;i<8;++i)s.push(one);check(s.top()==0);
        const auto tags=s.tag_word();rejects([&]{s.push(two);});check(s.top()==0&&s.tag_word()==tags&&s.st(0).sign_exponent==0x3fff);});
    test("stack underflow preserves state",[]{State s;rejects([&]{s.pop();});check(s.top()==0&&s.tag_word()==0xffff);});
    test("set ST updates tag",[&]{State s;s.push(one);s.set_st(0,{});check(s.tag(0)==Tag::zero);rejects([&]{s.set_st(1,two);});});
    test("invalid index",[]{State s;rejects([&]{s.tag(8);});rejects([&]{s.st(8);});});
    test("reset control and stack",[&]{State s;s.set_control_word(0x077f);s.push(one);s.reset();check(s.control_word()==0x037f&&s.tag_word()==0xffff&&s.top()==0);});
    std::cout<<passed<<" passed, "<<failed<<" failed\n";return failed?1:0;
}
