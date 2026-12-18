// RH-Emu — tradutor de entrada do 6502 para a IR da S2 (NES: 2A03; e o 6502 NMOS com modo decimal).
#pragma once
#include <cstdint>

#include "../jit/executor.hpp"
#include "tabela.hpp"

namespace rhemu::cpu6502 {

class Tradutor final : public jit::Tradutor {
public:
    explicit Tradutor(bool bcd = false) : bcd_(bcd) {}
    const char* nome() const override { return bcd_ ? "6502" : "2a03"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& ctx) override;
    // Sobe quando a IR gerada para o 6502 muda (o cache em disco de outra versão é descartado).
    uint32_t versao() const override { return 2; }

    static constexpr uint32_t kMaxInstrucoes = 32;
    enum Ajuda : uint16_t { AjAdcBcd = 0, AjSbcBcd = 1 };

private:
    bool bcd_;
};

}  // namespace rhemu::cpu6502
