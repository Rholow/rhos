// RH-Emu — tradutor de entrada do WDC 65C816 (SNES) para a IR comum (S4, D-73).
#pragma once
#include <cstdint>

#include "../jit/executor.hpp"
#include "w65816.hpp"

namespace rhemu::w65816 {

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return sa1 ? "65c816-sa1" : "65c816"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& ctx) override { w65816::instalar_ajudas(ctx); }
    uint32_t versao() const override { return 2; }
    uint32_t desloc_pc() const override { return 0; }

    uint32_t max_instrucoes = 48;
    bool sa1 = false;   // D-419: os ciclos da CPU do SA-1
};

}  // namespace rhemu::w65816
