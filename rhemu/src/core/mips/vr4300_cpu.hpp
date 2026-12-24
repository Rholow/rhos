// RH-Emu — interpretador de referência do VR4300 (S5).
#pragma once
#include "../jit/executor.hpp"
#include "../jit/referencia.hpp"
#include "vr4300.hpp"

namespace rhemu::vr4300 {

class Interpretador final : public jit::Referencia {
public:
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
    bool ocupado(const jit::Contexto& c) const override { return c.regs[ATRASO] || (c.pc & kPcInterp); }
    void arrumar(jit::Contexto& c) const override { c.pc &= ~kPcInterp; }
};

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "VR4300"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& c) override { vr4300::instalar_ajudas(c); }
    uint32_t desloc_pc() const override { return 1; }
    bool usa_fp() const override { return true; }
    uint32_t versao() const override { return 2; }
    uint32_t max_instrucoes = 48;
};

}  // namespace rhemu::vr4300
