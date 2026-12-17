// RH-Emu — interpretador 6502 de referência (instrução por instrução).
//
// Escrito à parte do tradutor (só a tabela de opcodes é comum) para que o modo de comparação
// (D-50) ache erros no tradutor de entrada, no otimizador e no gerador. Também é a CPU do NES quando o
// tradutor está desligado e a reserva do executor para código fora da RAM/ROM.
#pragma once
#include <cstdint>
#include <string>

#include "../jit/referencia.hpp"
#include "tabela.hpp"

namespace rhemu::cpu6502 {

class Interpretador final : public jit::Referencia {
public:
    // bcd: 6502 NMOS com modo decimal; sem bcd: 2A03 do NES (a flag D existe mas não muda a conta).
    explicit Interpretador(bool bcd = false) : bcd_(bcd) {}

    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;

    static uint8_t montar_p(const jit::Contexto& c, bool b);
    static void aplicar_p(jit::Contexto& c, uint8_t p);
    // Interrupção entre instruções: empilha PC e P, liga I, lê o vetor. 7 ciclos.
    static void interromper(jit::Contexto& c, jit::Barramento& b, bool nmi);
    // Reset: S -= 3, I = 1, PC = vetor $FFFC. 7 ciclos.
    static void reset(jit::Contexto& c, jit::Barramento& b);

private:
    bool bcd_;
};

}  // namespace rhemu::cpu6502
