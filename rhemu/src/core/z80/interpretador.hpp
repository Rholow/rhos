// RH-Emu — referência do Z80: o z80.h do floooh/chips (zlib, third_party/chips), ciclo a ciclo, ligado ao
// barramento do executor (memória em 0..0xFFFF, portas em 0x10000 + porta). S4, D-75.
#pragma once
#include <string>

#include "../jit/referencia.hpp"
#include "z80.hpp"

namespace rhemu::z80 {

class Interpretador final : public jit::Referencia {
public:
    Interpretador();
    ~Interpretador() override;
    Interpretador(const Interpretador&) = delete;
    Interpretador& operator=(const Interpretador&) = delete;
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;

private:
    void* cpu_;
};

}  // namespace rhemu::z80
