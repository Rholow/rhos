// RH-Emu — ponto flutuante do aparelho no modo do console (S5): arredondamento, denormais e NaN padrão.
// Usado pelo interpretador da IR, pelas referências e pelas ajudas; o gerador ARM64 usa o mesmo FPCR.
#pragma once
#include <cstdint>

#include "ir.hpp"

namespace rhemu::jit {

// Bits de Contexto::fp_modo.
enum FpModo : uint32_t { FpPerto = 0, FpZero = 1, FpMais = 2, FpMenos = 3, FpSemDenormal = 4 };

constexpr uint32_t kNanPadrao = 0x7FC00000u;

// FPCR do ARM64 para um modo: RMode (bits 22-23: 0 perto, 1 +inf, 2 -inf, 3 zero), FZ (24) e DN (25).
constexpr uint32_t fpcr_do_modo(uint32_t m) {
    constexpr uint32_t arm[4] = {0, 3, 1, 2};
    return arm[m & 3] << 22 | (m >> 2 & 1) << 24 | 1u << 25;
}

void fp_aplicar(uint32_t modo);  // muda o modo do aparelho, nesta thread
uint64_t fp_guardar();
void fp_repor(uint64_t estado);

// Entra no modo do console e volta ao do app no fim do escopo.
class FpDoConsole {
public:
    FpDoConsole(bool usa, uint32_t modo) : usa_(usa) {
        if (usa_) antes_ = fp_guardar(), fp_aplicar(modo);
    }
    ~FpDoConsole() { if (usa_) fp_repor(antes_); }
    FpDoConsole(const FpDoConsole&) = delete;
    FpDoConsole& operator=(const FpDoConsole&) = delete;

private:
    bool usa_;
    uint64_t antes_ = 0;
};

// As contas da IR (e das referências), no modo de agora.
uint32_t fp_avaliar(const Inst& in, uint32_t a, uint32_t b, uint32_t c);
uint32_t fp_conta(Op op, uint32_t a, uint32_t b = 0, uint32_t c = 0, uint16_t aux = 0);

}  // namespace rhemu::jit
