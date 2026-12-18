// RH-Emu — referência do SM83: interpretador próprio, escrito à parte do tradutor, pela documentação pública
// (Pan Docs, "Game Boy: Complete Technical Reference"); conferido pelos SingleStepTests sm83 (S4, D-76).
#pragma once
#include <string>

#include "../jit/referencia.hpp"
#include "sm83.hpp"

namespace rhemu::sm83 {

class Interpretador final : public jit::Referencia {
public:
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
};

}  // namespace rhemu::sm83
