// RH-Emu — tradutor de entrada do ARM7TDMI (GBA), ARM e Thumb, para a IR comum (S4, D-72).
#pragma once
#include <cstdint>

#include "../jit/executor.hpp"
#include "arm7.hpp"

namespace rhemu::arm {

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "arm7tdmi"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& ctx) override { arm::instalar_ajudas(ctx); }
    uint32_t versao() const override { return 4; }
    uint32_t desloc_pc() const override { return 0; }  // Thumb vai como endereço|1

    uint32_t max_instrucoes = 64;
};

}  // namespace rhemu::arm
