// RH-Emu — tradutor de entrada do SH-2 e do SH-4 para a IR comum (S5).
#pragma once
#include "../jit/executor.hpp"
#include "sh.hpp"

namespace rhemu::sh {

template <Modelo K>
class TradutorSh final : public jit::Tradutor {
public:
    const char* nome() const override { return K == Modelo::Sh4 ? mmu ? "SH-4 com MMU" : "SH-4" : "SH-2"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& c) override { sh::instalar_ajudas<K>(c); }
    uint32_t desloc_pc() const override { return 1; }
    bool usa_fp() const override { return K == Modelo::Sh4; }
    uint32_t versao() const override { return K == Modelo::Sh4 ? 2 : 1; }
    uint32_t max_instrucoes = 48;
    bool mmu = false;   // SH-4: o código confere kFaltou depois de cada acesso, e o PC calculado pode não caber (outro cache)
};
using TradutorSh2 = TradutorSh<Modelo::Sh2>;
using TradutorSh4 = TradutorSh<Modelo::Sh4>;

}  // namespace rhemu::sh
