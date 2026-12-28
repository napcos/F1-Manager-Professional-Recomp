#pragma once
#include "recomp/host.hpp"
#include "recomp/memory.hpp"
#include "recomp/x87.hpp"
#include <array>
#include <optional>
#include <cstdint>
#include <stdexcept>

namespace recomp::x86 {
enum class Register : unsigned { eax, ecx, edx, ebx, esp, ebp, esi, edi };
// Encoding order for the ModR/M segment field. Only selector values are modeled.
enum class Segment : unsigned { es, cs, ss, ds, fs, gs };
enum class Width : unsigned { byte=8, word=16, dword=32 };
enum class Logic { bit_and, bit_or, bit_xor };
enum class Signedness { unsigned_value, signed_value };
struct Product {std::uint32_t low, high;};
struct Division {std::uint32_t quotient, remainder;};
class DivideError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};
// RET imm16 requests cleanup after the dispatcher verifies the saved frame.
struct GuestReturn { std::uint16_t cleanup; };
// A fragment boundary before executing a direct call. No stack change yet.
class GuestCall : public std::runtime_error {
public:
    GuestCall(std::uint32_t target,std::uint32_t next)
        : std::runtime_error("External guest call"),target_offset(target),next_offset(next) {}
    const std::uint32_t target_offset,next_offset;
};
// A register contains a guest address, not a fragment-relative offset.
class GuestIndirectCall : public std::runtime_error {
public:
    GuestIndirectCall(std::uint32_t address,std::uint32_t next)
        : std::runtime_error("Indirect guest call"),target_address(address),next_offset(next) {}
    const std::uint32_t target_address,next_offset;
};
class GuestBranch : public std::runtime_error {
public:
    explicit GuestBranch(std::uint32_t offset)
        : std::runtime_error("Branch outside fragment"),target_offset(offset) {}
    const std::uint32_t target_offset;
};
class GuestInterrupt : public std::runtime_error {
public:
    GuestInterrupt(std::uint8_t number,std::uint32_t next)
        : std::runtime_error("Guest software interrupt"),vector(number),next_offset(next) {}
    const std::uint8_t vector;
    const std::uint32_t next_offset;
};
enum class Shift { shl, shr, sar };
enum class Rotate { rol, ror, rcl, rcr };
// Order corresponds to the low nibble of the x86 Jcc condition encoding.
enum class Condition : unsigned {
    o, no, b, ae, e, ne, be, a, s, ns, p, np, l, ge, le, g
};
namespace flag {
constexpr std::uint32_t cf=1u<<0, pf=1u<<2, af=1u<<4, zf=1u<<6,
                        sf=1u<<7, interrupt_enable=1u<<9, df=1u<<10, of=1u<<11;
constexpr std::uint32_t arithmetic=cf|pf|af|zf|sf|of;
}

// Architectural data only; no instruction dispatch or game-specific logic.
class CpuState {
public:
    recomp::x87::State fpu;
    std::uint16_t selector(Segment s) const {return selectors_.at(static_cast<unsigned>(s));}
    void set_selector(Segment s,std::uint16_t value) {selectors_.at(static_cast<unsigned>(s))=value;}
    struct Window {std::uint16_t selector; std::uint32_t base,limit;};
    Window es_window{},alternate_es_window{};
    std::optional<Window> ds_window;
    std::uint32_t ds_address(std::uint32_t offset,unsigned bytes) const {
        if(!ds_window) return offset;
        return data_address(Segment::ds,offset,bytes);
    }
    std::uint32_t es_address(std::uint32_t offset,unsigned bytes) const {
        return data_address(Segment::es,offset,bytes);
    }
    std::uint32_t data_address(Segment segment,std::uint32_t offset,unsigned bytes) const {
        const auto& w=segment==Segment::ds && ds_window && selector(segment)==ds_window->selector
                      ?*ds_window:selector(segment)==es_window.selector?es_window:alternate_es_window;
        if(!bytes || w.selector<4 || selector(segment)!=w.selector ||
           offset>w.limit || bytes-1>w.limit-offset ||
           std::uint64_t(w.base)+offset+bytes>0x100000000ULL)
            throw std::runtime_error("Invalid data segment access");
        return w.base+offset;
    }
    // Explicit side storage for an ES:DS save and CS:DS restore pair.
    // The caller must verify that the word is dedicated to this pair.
    struct SelectorSlot {std::uint32_t address; std::uint16_t value;};
    std::optional<SelectorSlot> saved_ds;
    Window cs_window{};
    void bind_ds_slot(const GuestMemory& mem,std::uint32_t address) {
        saved_ds=SelectorSlot{address,mem.read16(address)};
    }
    void save_ds(GuestMemory& mem,std::uint32_t address) {
        if(saved_ds && saved_ds->address==address) {
            (void)mem.read16(address);
            saved_ds->value=selector(Segment::ds);
        } else mem.write16(address,selector(Segment::ds));
    }
    void restore_ds(const GuestMemory& mem,std::uint32_t offset) {
        const auto& w=cs_window;
        if(w.selector<4 || selector(Segment::cs)!=w.selector || offset>=w.limit ||
           std::uint64_t(w.base)+offset+2>0x100000000ULL)
            throw std::runtime_error("Invalid CS access");
        const auto address=w.base+offset;
        const auto word=mem.read16(address);
        set_selector(Segment::ds,saved_ds && saved_ds->address==address?saved_ds->value:word);
    }
    std::uint32_t eip=0;
    std::uint32_t eflags=2;
    std::uint32_t get(Register reg) const;
    void set(Register reg,std::uint32_t value);
    std::uint16_t low16(Register reg) const;
    void set_low16(Register reg,std::uint16_t value);
    std::uint8_t low8(Register reg) const;
    void set_low8(Register reg,std::uint8_t value);
    std::uint8_t high8(Register reg) const;
    void set_high8(Register reg,std::uint8_t value);
    bool has(std::uint32_t flag) const noexcept {return (eflags&flag)!=0;}
private:
    // Order matches the legacy x86 register encoding.
    std::array<std::uint32_t,8> regs_{};
    std::array<std::uint16_t,6> selectors_{};
};

// Results are width-masked. Flags outside the documented arithmetic subset
// remain unchanged. Logic operations preserve undefined AF deterministically.
std::uint32_t add(CpuState&,Width,std::uint32_t,std::uint32_t,bool carry=false);
std::uint32_t sub(CpuState&,Width,std::uint32_t,std::uint32_t,bool borrow=false);
std::uint32_t logic(CpuState&,Width,Logic,std::uint32_t,std::uint32_t);
std::uint32_t inc(CpuState&,Width,std::uint32_t);
std::uint32_t dec(CpuState&,Width,std::uint32_t);
// Undefined flags are preserved as a deterministic software policy.
std::uint32_t shift(CpuState&,Width,Shift,std::uint32_t,unsigned count);
std::uint32_t rotate(CpuState&,Width,Rotate,std::uint32_t,unsigned count);
void compare(CpuState&,Width,std::uint32_t,std::uint32_t);
// Read and write in guest order, including overlapping copies. On a fault
// only fully completed iterations have advanced the indices and count.
inline void string_store(CpuState& c,GuestMemory& mem,std::size_t& budget,
                         bool copy,bool repeat,unsigned width=1) {
    if(width!=1 && !(copy && width==4)) throw std::invalid_argument("Invalid string width");
    while(!repeat || c.get(Register::ecx)) {
        if(repeat && !budget) throw std::runtime_error("String budget exhausted");
        const auto src=c.get(Register::esi),dst=c.get(Register::edi);
        if(width==4) {
            const auto value=mem.read32(c.data_address(Segment::ds,src,4));
            mem.write32(c.es_address(dst,4),value);
        } else {
            const auto value=copy?mem.read8(c.data_address(Segment::ds,src,1)):c.low8(Register::eax);
            mem.write8(c.es_address(dst,1),value);
        }
        const auto delta=c.has(flag::df)?0u-width:width;
        if(copy) c.set(Register::esi,src+delta);
        c.set(Register::edi,dst+delta);
        if(!repeat) break;
        c.set(Register::ecx,c.get(Register::ecx)-1u);
        --budget;
    }
}
inline void stosd(CpuState& c,GuestMemory& mem,std::size_t& budget,bool repeat) {
    while(!repeat || c.get(Register::ecx)) {
        if(repeat && !budget) throw std::runtime_error("Store budget exhausted");
        const auto dst=c.get(Register::edi);
        mem.write32(c.es_address(dst,4),c.get(Register::eax));
        c.set(Register::edi,c.has(flag::df)?dst-4u:dst+4u);
        if(!repeat) break;
        --budget;
        c.set(Register::ecx,c.get(Register::ecx)-1u);
    }
}
// Each completed comparison consumes one unit, including a mismatch.
inline void repe_scasb(CpuState& c,const GuestMemory& mem,std::size_t& budget) {
    while(const auto count=c.get(Register::ecx)) {
        if(!budget) throw std::runtime_error("Scan budget exhausted");
        const auto pos=c.get(Register::edi);
        const auto byte=mem.read8(c.es_address(pos,1));
        compare(c,Width::byte,c.low8(Register::eax),byte);
        c.set(Register::edi,c.has(flag::df)?pos-1u:pos+1u);
        c.set(Register::ecx,count-1u);
        --budget;
        if(!c.has(flag::zf)) break;
    }
}
void test_bits(CpuState&,Width,std::uint32_t,std::uint32_t);
bool condition(const CpuState&,Condition);
Product multiply(CpuState&,Width,Signedness,std::uint32_t,std::uint32_t);
Division divide(Width,Signedness,std::uint32_t high,std::uint32_t low,std::uint32_t divisor);
void multiply_accumulator(CpuState&,Width,Signedness,std::uint32_t operand);
void divide_accumulator(CpuState&,Width,Signedness,std::uint32_t operand);
void push32(CpuState&,GuestMemory&,std::uint32_t);
std::uint32_t pop32(CpuState&,const GuestMemory&);
}
