#include "recomp/le.hpp"
#include <algorithm>
#include <array>
#include <iomanip>
#include <sstream>

namespace recomp {
namespace {
constexpr std::array<std::uint32_t,64> k{{
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2}};
constexpr std::uint32_t r(std::uint32_t a, unsigned n) { return (a>>n)|(a<<(32-n)); }
}
void Sha256::block(const std::uint8_t* data) {
    auto& s=state_;
    std::array<std::uint32_t,64> w{};
    for (unsigned j=0;j<64;++j) w[j/4]=(w[j/4]<<8)|data[j];
    for (unsigned j=16;j<64;++j) {
        auto a=w[j-15], b=w[j-2];
        w[j]=(r(a,7)^r(a,18)^(a>>3))+w[j-16]+(r(b,17)^r(b,19)^(b>>10))+w[j-7];
    }
    auto a=s[0], b=s[1], c=s[2], d=s[3], e=s[4], f=s[5], g=s[6], h=s[7];
    for (unsigned j=0;j<64;++j) {
        auto t1=h+(r(e,6)^r(e,11)^r(e,25))+((e&f)^(~e&g))+k[j]+w[j];
        auto t2=(r(a,2)^r(a,13)^r(a,22))+((a&b)^(a&c)^(b&c));
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    s[0]+=a; s[1]+=b; s[2]+=c; s[3]+=d; s[4]+=e; s[5]+=f; s[6]+=g; s[7]+=h;
}
void Sha256::add(const void* data, std::size_t size) {
    const auto* from=static_cast<const std::uint8_t*>(data);
    while (size) {
        const std::size_t used=size_%64;
        if (!used && size>=64) {
            block(from);
            from+=64; size-=64; size_+=64;
            continue;
        }
        const auto part=std::min(size,64-used);
        std::copy(from,from+part,block_+used);
        from+=part; size-=part; size_+=part;
        if (size_%64==0) block(block_);
    }
}
std::string Sha256::finish() {
    const std::uint64_t bits=size_*8;
    const std::uint8_t one=128, zero=0;
    add(&one,1);
    while (size_%64!=56) add(&zero,1);
    std::uint8_t length[8];
    for (int i=0;i<8;++i) length[i]=std::uint8_t(bits>>(56-8*i));
    add(length,8);
    std::ostringstream out;
    out<<std::hex<<std::setfill('0');
    for (auto v:state_) out<<std::setw(8)<<v;
    return out.str();
}
std::string sha256(const Bytes& data) {
    Sha256 sum;
    sum.add(data.data(),data.size());
    return sum.finish();
}
}
