#pragma once
#include "recomp/cpu.hpp"
#include <map>

namespace recomp::dpmi {
// Caller supplies exact guest selectors. This does not allocate host descriptors.
using Bases=std::map<std::uint16_t,std::uint32_t>;
inline bool reply_base(x86::CpuState& c,const x86::GuestInterrupt& event,const Bases& bases) {
    using x86::Register;
    if(event.vector!=0x31 || c.low16(Register::eax)!=6) return false;
    const auto selector=c.low16(Register::ebx);
    const auto found=bases.find(selector);
    if(selector<4 || found==bases.end()) {
        c.eflags|=x86::flag::cf;
        c.set_low16(Register::eax,0x8022);
    } else {
        c.eflags&=~x86::flag::cf;
        c.set_low16(Register::ecx,static_cast<std::uint16_t>(found->second>>16));
        c.set_low16(Register::edx,static_cast<std::uint16_t>(found->second));
    }
    return true;
}
}
