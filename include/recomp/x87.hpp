#pragma once
#include "recomp/host.hpp"
#include <array>
#include <cstdint>

namespace recomp::x87 {
// Explicit 80-bit payload; not a host long double or a packed C++ struct.
struct Extended80 {
    std::uint64_t significand=0;
    std::uint16_t sign_exponent=0;
    static Extended80 from_bytes(const std::array<std::uint8_t,10>&);
    std::array<std::uint8_t,10> to_bytes() const;
};
enum class Tag : std::uint8_t { valid=0, zero=1, special=2, empty=3 };
Tag classify(Extended80 value);
class State {
public:
    State() {reset();}
    void reset() noexcept;
    std::uint16_t control_word() const noexcept {return control_;}
    void set_control_word(std::uint16_t value) noexcept {control_=value;}
    std::uint16_t status_word() const noexcept {return status_;}
    std::uint16_t tag_word() const noexcept;
    unsigned top() const noexcept;
    Tag tag(unsigned logical_index) const;
    Extended80 st(unsigned logical_index) const;
    // Checked data-stack operations only, not FLD/FST or architectural
    // exception/masking semantics.
    void push(Extended80);
    Extended80 pop();
    void set_st(unsigned logical_index,Extended80);
    void divide_pop();
    void compare_pop(Extended80 operand);
    void compare_pop_twice();
private:
    unsigned physical(unsigned logical_index) const;
    void set_top(unsigned value) noexcept;
    std::array<Extended80,8> registers_{};
    std::array<Tag,8> tags_{};
    std::uint16_t control_=0x037f;
    std::uint16_t status_=0;
};
}
