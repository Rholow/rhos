// RH-Emu — interpretador de referência do SH-2 e do SH-4 (modo de comparação e reserva), S5.
#pragma once
#include "../jit/executor.hpp"
#include "../jit/referencia.hpp"
#include "sh.hpp"

namespace rhemu::sh {

template <Modelo K>
class InterpretadorSh final : public jit::Referencia {
public:
    bool mmu = false;   // SH-4 com a MMU ligada: confere kFaltou depois de cada acesso
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
    bool ocupado(const jit::Contexto& c) const override { return c.regs[ATRASO]; }
};
using InterpretadorSh2 = InterpretadorSh<Modelo::Sh2>;
using InterpretadorSh4 = InterpretadorSh<Modelo::Sh4>;

}  // namespace rhemu::sh
