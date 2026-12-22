// RH-Emu — tradutor de entrada do SM83 (Game Boy e Color) para a IR comum (S4, D-76).
#pragma once
#include "../jit/executor.hpp"
#include "sm83.hpp"

namespace rhemu::sm83 {

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "sm83"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& ctx) override { sm83::instalar_ajudas(ctx); }
    uint32_t versao() const override { return 2; }  // 2: cada acesso no ciclo de máquina certo (S4b)
    uint32_t desloc_pc() const override { return 0; }
    uint32_t max_instrucoes = 48;
};

}  // namespace rhemu::sm83
