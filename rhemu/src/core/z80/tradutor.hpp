// RH-Emu — tradutor de entrada do Zilog Z80 para a IR comum (S4, D-75).
#pragma once
#include <cstdint>

#include "../jit/executor.hpp"
#include "z80.hpp"

namespace rhemu::z80 {

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "z80"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& ctx) override { z80::instalar_ajudas(ctx); }
    uint32_t versao() const override { return 2; }
    uint32_t desloc_pc() const override { return 0; }
    uint32_t max_instrucoes = 48;
};

}  // namespace rhemu::z80
