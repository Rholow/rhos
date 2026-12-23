// RH-Emu — os três contadores do PlayStation (S4b, D-84). As regras de sincronismo, volta e interrupção vêm do ares
// (ISC, third_party/ares/ORIGEM.md); aqui eles andam em saltos, só quando alguém olha ou quando há um evento.
#pragma once
#include <cstdint>

#include "irq.hpp"

namespace rhemu::ps1 {

class Gpu;

class Tempos {
public:
    struct Contador {
        uint16_t cont, alvo, modo;  // modo: bits 0–9 como no registrador
        bool livre;                 // modo 3: já viu a borda e corre solto
        bool parado, irq_feita, zerar, linha_alta, viu_alvo, viu_fim;
        uint8_t espera;
    };
    struct Estado {
        Contador c[3];
        uint64_t t;         // tempo da CPU até onde os contadores já andaram
        uint64_t pontos;    // relógio de pontos da GPU já contado
        uint8_t div8;
    } e{};

    Tempos(Irq& i, Gpu& g) : irq_(i), gpu_(g) {}
    void reiniciar();
    void andar(uint64_t t);
    void borda_h(bool apagado, uint64_t t);  // HBlank começou ou acabou
    void borda_v(bool apagado, uint64_t t);
    uint32_t ler(uint32_t reg);              // reg = endereço & 0x3F
    void escrever(uint32_t reg, uint32_t v);
    uint64_t proximo() const;                // próxima interrupção possível (nunca depois da verdadeira)

private:
    void passos(int n, uint32_t k);
    void irq(int n);
    bool sinc(int n) const { return (e.c[n].modo & 1) && !e.c[n].livre; }
    bool corre(int n) const { return !(sinc(n) && e.c[n].parado); }
    uint32_t ate_irq(int n) const;
    Irq& irq_;
    Gpu& gpu_;
};

}  // namespace rhemu::ps1
