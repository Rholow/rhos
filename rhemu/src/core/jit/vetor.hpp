// RH-Emu — as operações vetoriais da IR (S6), uma a uma, em C++: o interpretador da IR usa estas, e o gerador ARM64 tem de
// dar o mesmo resultado (tests/teste_vetor.cpp).
#pragma once
#include "ir.hpp"

namespace rhemu::jit {

struct Vet {
    uint32_t w[4];
    bool operator==(const Vet&) const = default;
};
// Operações V128 -> V128 e as que tiram um I32 (o valor vem em w[0]). `x` é o operando I32 de VSplat e VPoe.
Vet vetor_avaliar(const Inst& in, const Vet& a, const Vet& b, const Vet& c, uint32_t x);
// Expoente 255 -> maior número finito com o mesmo sinal.
inline uint32_t prender(uint32_t v) { return (v & 0x7F800000u) == 0x7F800000u ? (v & 0x80000000u) | 0x7F7FFFFFu : v; }
// Máximo e mínimo pela ordem dos bits.
inline uint32_t maior_ps2(uint32_t a, uint32_t b) {
    const int32_t x = (int32_t)a, y = (int32_t)b;
    return (x < 0 && y < 0) ? (x < y ? a : b) : (x > y ? a : b);
}
inline uint32_t menor_ps2(uint32_t a, uint32_t b) {
    const int32_t x = (int32_t)a, y = (int32_t)b;
    return (x < 0 && y < 0) ? (x > y ? a : b) : (x < y ? a : b);
}

}  // namespace rhemu::jit
