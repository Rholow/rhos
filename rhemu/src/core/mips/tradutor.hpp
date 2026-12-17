// RH-Emu — tradutor de entrada do MIPS R3000A (PS1) para a IR comum (S4, D-71).
#pragma once
#include <cstdint>

#include "../jit/executor.hpp"
#include "r3000.hpp"

namespace rhemu::mips {

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "r3000"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& ctx) override { mips::instalar_ajudas(ctx); }
    uint32_t versao() const override { return 1; }
    // O PC desalinhado (busca com erro de endereço) também é um "bloco": desloc 0.
    uint32_t desloc_pc() const override { return 0; }

    uint32_t max_instrucoes = 64;  // testes de uma instrução usam 2 (a instrução e o NOP seguinte)
};

}  // namespace rhemu::mips
