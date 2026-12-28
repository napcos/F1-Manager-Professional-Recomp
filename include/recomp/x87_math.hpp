#pragma once
#include "recomp/x87.hpp"

namespace recomp::x87 {
enum class Operation { add, subtract, multiply, divide };
// Supports normalized finite operands and signed zeros. Unsupported values,
// exceptional results and reserved precision settings throw before writeback.
Extended80 calculate(Operation, Extended80, Extended80, std::uint16_t control=0x037f);
void apply(State&, Operation, unsigned source_index);
void apply_pop(State&, Operation);
Extended80 from_binary64(std::uint64_t bits);
Extended80 from_integer(std::int64_t);
std::int64_t to_integer(Extended80, std::uint16_t control=0x037f);
}
