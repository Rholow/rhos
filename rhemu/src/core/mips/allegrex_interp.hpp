// RH-Emu — interpretador de referência do Allegrex (modo de comparação e reserva), S5.
#pragma once
#include "../jit/executor.hpp"
#include "../jit/referencia.hpp"
#include "allegrex.hpp"

namespace rhemu::allegrex {

class Interpretador final : public jit::Referencia {
public:
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
    bool ocupado(const jit::Contexto& c) const override { return c.regs[ATRASO] || c.regs[PFX_SUJO]; }
};

}  // namespace rhemu::allegrex
