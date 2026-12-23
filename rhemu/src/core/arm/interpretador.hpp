// RH-Emu — interpretador de referência do ARM7TDMI (modo de comparação e reserva), S4.
#pragma once
#include <string>

#include "../jit/executor.hpp"
#include "../jit/referencia.hpp"
#include "arm7.hpp"
#include "novas.hpp"

namespace rhemu::arm {

class Interpretador : public jit::Referencia {
public:
    explicit Interpretador(Variante v = Variante::V4T) : variante(v) {}
    const Variante variante;
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
    const jit::Mapa* mapa = nullptr;  // S4b: de onde vem o código, quando Mapa::codigo está em uso
};

std::string desmontar_arm(uint32_t inst, uint32_t pc);
std::string desmontar_thumb(uint32_t inst, uint32_t pc);

}  // namespace rhemu::arm
