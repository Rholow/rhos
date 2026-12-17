// RH-Emu — interpretador de referência do R3000A (modo de comparação e reserva), S4.
#pragma once
#include "../jit/referencia.hpp"
#include "r3000.hpp"

namespace rhemu::mips {

class Interpretador final : public jit::Referencia {
public:
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
    bool ocupado(const jit::Contexto& c) const override { return c.regs[ATRASO] || c.regs[PEND_REG]; }
};

std::string desmontar_r3000(uint32_t inst, uint32_t pc);

}  // namespace rhemu::mips
