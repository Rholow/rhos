// RH-Emu — referência do 68000: o Musashi (MIT, third_party/musashi), uma instrução por passo, ligado ao
// barramento do executor (S4, D-77).
#pragma once
#include <string>

#include "../jit/referencia.hpp"
#include "m68k.hpp"

namespace rhemu::m68k {

class Interpretador final : public jit::Referencia {
public:
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
};

}  // namespace rhemu::m68k
