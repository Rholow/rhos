// RH-Emu — tradutor de entrada do MIPS Allegrex (PSP) para a IR comum (S5, D-86).
#pragma once
#include <cstdint>

#include "../jit/executor.hpp"
#include "allegrex.hpp"

namespace rhemu::allegrex {

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "allegrex"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& ctx) override { allegrex::instalar_ajudas(ctx); }
    uint32_t desloc_pc() const override { return 2; }
    uint32_t versao() const override { return 1; }
    bool usa_fp() const override { return true; }

    uint32_t max_instrucoes = 48;
};

}  // namespace rhemu::allegrex
