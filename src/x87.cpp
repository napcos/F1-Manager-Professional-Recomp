#include "recomp/x87.hpp"
#include <stdexcept>

namespace recomp::x87 {
Extended80 Extended80::from_bytes(const std::array<std::uint8_t,10>& b) {
    Extended80 v;
    for(unsigned i=0;i<8;++i)v.significand|=std::uint64_t(b[i])<<(8*i);
    v.sign_exponent=static_cast<std::uint16_t>(std::uint16_t(b[8])|(std::uint16_t(b[9])<<8));
    return v;
}
std::array<std::uint8_t,10> Extended80::to_bytes() const {
    std::array<std::uint8_t,10> bytes{};
    for(unsigned i=0;i<8;++i)bytes[i]=static_cast<std::uint8_t>(significand>>(8*i));
    bytes[8]=static_cast<std::uint8_t>(sign_exponent);
    bytes[9]=static_cast<std::uint8_t>(sign_exponent>>8);
    return bytes;
}
Tag classify(Extended80 v) {
    const auto exponent=v.sign_exponent&0x7fff;
    if(!exponent && !v.significand)return Tag::zero;
    const bool integer_bit=(v.significand&(std::uint64_t{1}<<63))!=0;
    if(exponent && exponent!=0x7fff && integer_bit)return Tag::valid;
    return Tag::special;
}
void State::reset() noexcept {
    registers_.fill({});
    tags_.fill(Tag::empty);
    control_=0x037f;
    status_=0;
}
unsigned State::top() const noexcept {return (status_>>11)&7u;}
void State::set_top(unsigned v) noexcept {
    status_=static_cast<std::uint16_t>((status_&~(7u<<11))|((v&7u)<<11));
}
unsigned State::physical(unsigned index) const {
    if(index>=8)throw std::out_of_range("Invalid x87 stack index");
    return (top()+index)&7u;
}
std::uint16_t State::tag_word() const noexcept {
    std::uint16_t result=0;
    for(unsigned i=0;i<8;++i) result=static_cast<std::uint16_t>(
        result|(static_cast<unsigned>(tags_[i])<<(2*i)));
    return result;
}
Tag State::tag(unsigned index) const {return tags_[physical(index)];}
Extended80 State::st(unsigned index) const {
    const auto p=physical(index);
    if(tags_[p]==Tag::empty)throw std::runtime_error("Empty x87 stack register");
    return registers_[p];
}
void State::set_st(unsigned index,Extended80 value) {
    const auto p=physical(index);
    if(tags_[p]==Tag::empty)throw std::runtime_error("Empty x87 stack register");
    registers_[p]=value;
    tags_[p]=classify(value);
}
void State::push(Extended80 value) {
    const auto p=(top()+7u)&7u;
    if(tags_[p]!=Tag::empty)throw std::runtime_error("x87 stack overflow");
    registers_[p]=value;
    tags_[p]=classify(value);
    set_top(p);
}
Extended80 State::pop() {
    const auto p=top();
    const auto result=st(0);
    tags_[p]=Tag::empty;
    set_top((p+1u)&7u);
    return result;
}
}
