// RH-Emu — tradutor de entrada do 6502 (NES: 2A03; e o 6502 NMOS com modo decimal).
#pragma once
#include <cstdint>

#include "../tradutor/despachante.h"

namespace rh::cpu {

class Mos6502 : public tr::TradutorEntrada {
public:
    enum class Variante : uint8_t { NMOS, R2A03 };  // 2A03: flag D existe mas não muda a conta
    enum Reg : uint16_t { A = 0, X, Y, S, N, V, D, I, Z, C, CICLOS, kRegs };
    enum Ajuda : uint16_t { AjAdc = 0, AjSbc = 1, AjIlegal = 2 };

    // `espiar` lê um byte do console sem efeito colateral (código).
    Mos6502(Variante v, tr::FnLer espiar, void* usuario) : var_(v), espiar_(espiar), usuario_(usuario) {}

    const char* nome() const override { return var_ == Variante::NMOS ? "6502" : "2a03"; }
    uint32_t versao() const override { return 1; }
    uint32_t bits_endereco() const override { return 16; }
    bool traduzir(uint32_t pc, tr::Bloco& b) override;
    void ler_codigo(uint32_t end, uint32_t n, uint8_t* dst) override;
    void instalar_ajudas(tr::Contexto& ctx) override;

    // Monta e aplica o registrador P (flags) a partir dos registradores separados.
    static uint8_t montar_p(const tr::Contexto& ctx, bool b);
    static void aplicar_p(tr::Contexto& ctx, uint8_t p);
    // Interrupção (fora dos blocos): empilha PC e P, liga I, pula para o vetor. Devolve o novo PC.
    static uint32_t interromper(tr::Contexto& ctx, uint32_t pc, bool nmi);
    static uint32_t reset(tr::Contexto& ctx);  // lê o vetor $FFFC

    static constexpr uint32_t kMaxInstrucoesPorBloco = 48;

private:
    uint8_t espiar(uint32_t e) const { return (uint8_t)espiar_(usuario_, e & 0xFFFF); }
    Variante var_;
    tr::FnLer espiar_;
    void* usuario_;
};

}  // namespace rh::cpu
