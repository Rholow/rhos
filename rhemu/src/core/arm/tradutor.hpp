// RH-Emu — tradutor de entrada do ARM7TDMI (GBA), ARM e Thumb, para a IR comum (S4, D-72).
#pragma once
#include <cstdint>

#include "../jit/executor.hpp"
#include "arm7.hpp"
#include "novas.hpp"

namespace rhemu::arm {

class Tradutor : public jit::Tradutor {
public:
    explicit Tradutor(Variante v = Variante::V4T) : variante(v) {}
    const Variante variante;
    const char* nome() const override { return variante == Variante::V4T ? "arm7tdmi" : variante == Variante::V5TE ? "arm946e-s" : "arm11"; }
    bool usa_fp() const override { return variante == Variante::V6K; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& ctx) override { instalar_novas(ctx); }
    uint32_t versao() const override { return 4; }
    uint32_t desloc_pc() const override { return 0; }  // Thumb vai como endereço|1

    uint32_t max_instrucoes = 64;
};

}  // namespace rhemu::arm
