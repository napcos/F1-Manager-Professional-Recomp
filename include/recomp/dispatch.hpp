#pragma once
#include "recomp/cpu.hpp"
#include <map>
#include <functional>
#include <string>
#include <vector>

namespace recomp::x86 {
using Fragment=std::uint32_t(*)(CpuState&,GuestMemory&,std::size_t);
using FragmentTable=std::map<Address32,Fragment>;

// Only explicitly registered entries can execute. A normal fragment return
// represents RET. The outermost return leaves the caller's stack untouched.
inline std::uint32_t dispatch(const FragmentTable& table,Address32 pc,CpuState& c,
                              GuestMemory& mem,std::size_t steps,std::size_t block_limit,
                              const std::function<bool(CpuState&,const GuestInterrupt&)>& interrupt={}) {
    struct Frame {Address32 sp,next;};
    std::vector<Frame> frames;
    auto resolve=[&](Address32 address) {
        const auto it=table.find(address);
        if(it==table.end() || !it->second)
            throw std::runtime_error("Unregistered guest fragment: "+std::to_string(address));
        return it->second;
    };
    auto call=[&](Address32 target,Address32 next) {
        resolve(target);
        resolve(next);
        push32(c,mem,next);
        frames.push_back({c.get(Register::esp),next});
        pc=target;
    };
    while(steps) {
        --steps;
        std::uint32_t result=0;
        unsigned cleanup=0;
        try {
            result=resolve(pc)(c,mem,block_limit);
        } catch(const GuestReturn& e) {
            if(frames.empty()) throw;
            cleanup=e.cleanup;
        } catch(const GuestCall& e) {
            call(pc+e.target_offset,pc+e.next_offset);
            continue;
        } catch(const GuestIndirectCall& e) {
            call(e.target_address,pc+e.next_offset);
            continue;
        } catch(const GuestInterrupt& e) {
            if(!interrupt) throw;
            resolve(pc+e.next_offset);
            if(!interrupt(c,e)) throw;
            pc+=e.next_offset;
            continue;
        } catch(const GuestBranch& e) {
            pc+=e.target_offset;
            continue;
        }
        if(frames.empty()) return result;
        const auto frame=frames.back();
        if(c.get(Register::esp)!=frame.sp || mem.read32(frame.sp)!=frame.next)
            throw std::runtime_error("Invalid guest return frame");
        pc=pop32(c,mem);
        c.set(Register::esp,c.get(Register::esp)+cleanup);
        frames.pop_back();
    }
    throw std::runtime_error("Fragment dispatch limit exceeded");
}
}
