#pragma once
#include "recomp/cpu.hpp"
#include <optional>

namespace recomp::dos {
struct Version {
    std::uint8_t major,minor,oem,flags;
};

// INT 21h/AH=30h only. Model a zero serial number and preserve upper halves.
// Leave unknown requests untouched so a caller can stop or delegate them.
inline bool reply_version(x86::CpuState& c,const x86::GuestInterrupt& event,Version v) {
    using x86::Register;
    if(event.vector!=0x21 || c.high8(Register::eax)!=0x30) return false;
    const auto request=c.low8(Register::eax);
    if(request>1) return false;
    c.set_low8(Register::eax,v.major);
    c.set_high8(Register::eax,v.minor);
    c.set_low8(Register::ebx,0);
    c.set_high8(Register::ebx,request?v.flags:v.oem);
    c.set_low16(Register::ecx,0);
    return true;
}

// nullopt means absent. A present extender may report a zero kernel selector.
inline bool reply_dos4g(x86::CpuState& c,const x86::GuestInterrupt& event,
                        std::optional<std::uint16_t> kernel) {
    using x86::Register;
    if(event.vector!=0x21 || c.low16(Register::eax)!=0xff00 ||
       c.low16(Register::edx)!=0x0078) return false;
    c.set_low8(Register::eax,kernel?1:0);
    if(kernel) c.set_selector(x86::Segment::gs,*kernel);
    return true;
}
}
