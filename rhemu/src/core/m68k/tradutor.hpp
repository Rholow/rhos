// RH-Emu — tradutor de entrada do Motorola 68000 (Mega Drive) para a IR comum (S4, D-77). O que ele não traduz
// (exceções, BCD, MOVEP, DIVU/DIVS, RTE, STOP, MOVE para o SR…) o executor roda pela referência (Musashi).
#pragma once
#include "../jit/executor.hpp"
#include "m68k.hpp"

namespace rhemu::m68k {

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "m68k"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& ctx) override { m68k::instalar_ajudas(ctx); }
    uint32_t versao() const override { return 1; }
    uint32_t desloc_pc() const override { return 0; }
    uint32_t max_instrucoes = 32;
};

}  // namespace rhemu::m68k
