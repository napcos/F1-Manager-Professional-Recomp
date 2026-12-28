#include "recomp/x87_math.hpp"
#include <bitset>
#include <limits>
#include <stdexcept>
#include <utility>

namespace recomp::x87 {
namespace {
using Wide=std::bitset<132>;
constexpr int bias=16383;
constexpr auto top_bit=std::uint64_t{1}<<63;
bool negative(Extended80 a) { return (a.sign_exponent&0x8000)!=0; }
int exponent(Extended80 a) { return (a.sign_exponent&0x7fff)-bias; }
Extended80 zero(bool sign) {return {0,static_cast<std::uint16_t>(sign?0x8000:0)};}
void validate(Extended80 a) {
    if(classify(a)==Tag::special) throw std::domain_error("Unsupported x87 operand");
}
unsigned precision(std::uint16_t control) {
    switch ((control>>8)&3) {
        case 0:return 24;
        case 2:return 53;
        case 3:return 64;
        default:throw std::invalid_argument("Reserved x87 precision");
    }
}
bool increment(bool sign, bool odd, bool guard, bool sticky, unsigned rounding) {
    switch(rounding) {
        case 0:return guard&&(sticky||odd);
        case 1:return sign&&(guard||sticky);
        case 2:return !sign&&(guard||sticky);
        default:return false;
    }
}
// Unsigned magnitude operations. All callers reserve a carry bit.
Wide sum(Wide a,Wide b) {
    while(b.any()) {
        const auto carry=(a&b)<<1;
        a^=b;
        b=carry;
    }
    return a;
}
Wide difference(Wide a,Wide b) {
    return sum(sum(a,~b),Wide(1));
}
// Round magnitude * 2^scale once, after normalization.
Extended80 pack(Wide magnitude,int scale,bool sign,unsigned p,unsigned rc) {
    if(magnitude.none()) return zero(sign);
    int lead=static_cast<int>(magnitude.size())-1;
    while(!magnitude[lead]) --lead;
    int e=lead+scale;
    const int cut=lead+1-static_cast<int>(p);
    const bool guard=cut>0 && magnitude[cut-1];
    bool sticky=false;
    for(int i=0;i<cut-1;++i) sticky|=magnitude[i];
    auto kept=cut>0?magnitude>>cut:magnitude<<(-cut);
    if(increment(sign,kept[0],guard,sticky,rc)) kept=sum(kept,Wide(1));
    if(kept[p]) {kept>>=1;++e;}
    if(e+bias<=0 || e+bias>=0x7fff)
        throw std::range_error("x87 result outside normalized range");
    return {kept.to_ullong()<<(64-p),static_cast<std::uint16_t>((e+bias)|(sign?0x8000:0))};
}
}
Extended80 from_integer(std::int64_t v) {
    const auto raw=static_cast<std::uint64_t>(v);
    return pack(Wide(v<0?0-raw:raw),0,v<0,64,0);
}
std::int64_t to_integer(Extended80 a,std::uint16_t control) {
    validate(a);
    if(!a.significand) return 0;
    const bool sign=negative(a);
    const int e=exponent(a);
    if(e>63) throw std::range_error("Integer overflow");
    const unsigned shift=static_cast<unsigned>(63-e);
    const auto sig=a.significand;
    auto whole=shift<64?sig>>shift:0;
    const bool guard=shift && shift<=64 && ((sig>>(shift-1))&1);
    const bool sticky=shift>64 || (shift>1 && (sig&((std::uint64_t{1}<<(shift-1))-1)));
    if(increment(sign,whole&1,guard,sticky,(control>>10)&3)) ++whole;
    if(sign && whole==top_bit) return std::numeric_limits<std::int64_t>::min();
    if(whole>=top_bit) throw std::range_error("Integer overflow");
    return sign?-static_cast<std::int64_t>(whole):static_cast<std::int64_t>(whole);
}
Extended80 calculate(Operation op,Extended80 a,Extended80 b,std::uint16_t control) {
    validate(a);validate(b);
    const unsigned p=precision(control),rc=(control>>10)&3;
    const bool sign=negative(a)!=negative(b);
    if(op==Operation::multiply) {
        if(!a.significand||!b.significand) return zero(sign);
        Wide product;
        for(unsigned i=0;i<64;++i)
            if((b.significand>>i)&1) product=sum(product,Wide(a.significand)<<i);
        return pack(product,exponent(a)+exponent(b)-126,sign,p,rc);
    }
    if(op==Operation::divide) {
        if(!b.significand) throw std::domain_error("Division by zero");
        if(!a.significand) return zero(sign);
        // Long division with 66 fractional bits plus a sticky remainder.
        Wide q;
        auto rem=a.significand;
        bool carry=false;
        for(int i=66;i>=0;--i) {
            if(carry || rem>=b.significand) {
                rem-=b.significand;
                q.set(i);
            }
            if(i) {carry=(rem&top_bit)!=0;rem<<=1;}
        }
        if(rem) q.set(0);
        return pack(q,exponent(a)-exponent(b)-66,sign,p,rc);
    }
    if(op==Operation::subtract) b.sign_exponent^=0x8000;
    else if(op!=Operation::add) throw std::invalid_argument("Invalid operation");
    if(exponent(a)<exponent(b) ||
       (exponent(a)==exponent(b)&&a.significand<b.significand)) std::swap(a,b);
    const bool same=negative(a)==negative(b);
    if(!b.significand && !a.significand) return zero(same?negative(a):rc==1);
    const auto distance=static_cast<unsigned>(exponent(a)-exponent(b));
    const auto left=Wide(a.significand)<<66;
    const auto unaligned=Wide(b.significand)<<66;
    auto right=unaligned>>distance;
    if((right<<distance)!=unaligned) right.set(0);
    const auto result=same?sum(left,right):difference(left,right);
    if(result.none()) return zero(rc==1);
    return pack(result,exponent(a)-129,negative(a),p,rc);
}
void apply(State& s,Operation op,unsigned index) {
    const auto result=calculate(op,s.st(0),s.st(index),s.control_word());
    s.set_st(0,result);
}
}

namespace recomp::x87 {
void State::divide_pop() {
    const auto x=st(1),y=st(0);
    Extended80 result;
    if(classify(x)==Tag::valid && classify(y)==Tag::zero) {
        if(!(control_&4)) throw std::domain_error("Unmasked x87 division by zero");
        const auto sign=(x.sign_exponent^y.sign_exponent)&0x8000;
        result={top_bit,static_cast<std::uint16_t>(sign|0x7fff)};
        status_|=4;
    } else result=calculate(Operation::divide,x,y,control_);
    set_st(1,result);
    pop();
}

Extended80 from_binary64(std::uint64_t bits) {
    const auto sign=static_cast<std::uint16_t>((bits>>48)&0x8000);
    const auto e=static_cast<int>((bits>>52)&0x7ff);
    auto fraction=(bits&((std::uint64_t{1}<<52)-1))<<11;
    if(e==0x7ff) {
        if(fraction) throw std::domain_error("Unsupported binary64 NaN");
        return {top_bit,static_cast<std::uint16_t>(sign|0x7fff)};
    }
    if(!e && !fraction) return {0,sign};
    int power=(e?e:1)-1023;
    if(e) fraction|=top_bit;
    while(!(fraction&top_bit)) {fraction<<=1; --power;}
    return {fraction,static_cast<std::uint16_t>(sign|(power+bias))};
}

void apply_pop(State& s,Operation op) {
    if(op==Operation::divide) {s.divide_pop(); return;}
    const auto result=calculate(op,s.st(1),s.st(0),s.control_word());
    s.set_st(1,result);
    s.pop();
}

void State::compare_pop_twice() {
    compare_pop(st(1));
    pop();
}

void State::compare_pop(Extended80 y) {
    const auto x=st(0);
    // Canonical normals, signed zeros and infinities have ordered magnitudes.
    const auto magnitude=[](Extended80 v) {
        const auto e=v.sign_exponent&0x7fff;
        if(classify(v)==Tag::special && !(e==0x7fff && v.significand==top_bit))
            throw std::domain_error("Unsupported x87 comparison");
        return std::make_pair(e,v.significand);
    };
    const auto a=magnitude(x),b=magnitude(y);
    const bool sx=negative(x),sy=negative(y);
    const bool equal=a==b && (sx==sy || classify(x)==Tag::zero);
    const bool less=sx!=sy?sx:(sx?a>b:a<b);
    status_=static_cast<std::uint16_t>((status_&~0x4700u)|
        (equal?0x4000u:less?0x0100u:0u));
    pop();
}
}
