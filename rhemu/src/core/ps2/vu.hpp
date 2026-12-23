#pragma once
#include "../jit/ir.hpp"
namespace rhemu::vu {
enum Reg : uint16_t { VF = 256 };
inline bool macro_fecha(uint32_t) { return true; }
inline void macro_traduzir(jit::Montador&, uint32_t) {}
}  // namespace rhemu::vu
