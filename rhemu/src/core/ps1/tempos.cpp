#include "tempos.hpp"

#include <algorithm>

#include "gpu.hpp"

namespace rhemu::ps1 {

void Tempos::reiniciar() {
    e = Estado{};
    for (Contador& c : e.c) c.linha_alta = true;
}

void Tempos::irq(int n) {
    Contador& c = e.c[n];
    if (c.irq_feita) return;
    if (!(c.modo & 0x80)) {
        irq_.pulsar(IrqT0 + n);
    } else {
        c.linha_alta = !c.linha_alta;
        irq_.linha(IrqT0 + n, !c.linha_alta);
    }
    if (!(c.modo & 0x40)) c.irq_feita = true;
}

void Tempos::passos(int n, uint32_t k) {
    Contador& c = e.c[n];
    if (sinc(n) && c.parado) return;
    while (k) {
        if (c.zerar) {
            c.zerar = false;
            c.cont = 0;
            k--;
            // Voltas inteiras sem interrupção a contar: pula de uma vez.
            const uint32_t volta = c.alvo + 1u;
            if (k > volta * 2 && !((c.modo & 0x10) && !c.irq_feita)) k %= volta;
            continue;
        }
        uint32_t ao_alvo = (uint16_t)(c.alvo - c.cont), ao_fim = (uint16_t)(0xFFFF - c.cont);
        if (!ao_alvo) ao_alvo = 0x10000;
        if (!ao_fim) ao_fim = 0x10000;
        const uint32_t p = std::min({k, ao_alvo, ao_fim});
        c.cont = (uint16_t)(c.cont + p);
        k -= p;
        if (p == ao_alvo) {
            c.viu_alvo = true;
            if (c.modo & 0x10) irq(n);
        }
        if (p == ao_fim) {
            c.viu_fim = true;
            if (c.modo & 0x20) irq(n);
        }
        if (p == ao_alvo && (c.modo & 8)) {
            if (n == 2 && (c.modo & 0x200)) c.cont = 0;
            else c.zerar = true;
        }
    }
}

void Tempos::andar(uint64_t t) {
    if (t <= e.t) return;
    const uint64_t d = t - e.t;
    e.t = t;
    uint32_t k[3];
    for (int n = 0; n < 3; n++) {
        const uint32_t w = (uint32_t)std::min<uint64_t>(d, e.c[n].espera);
        e.c[n].espera -= (uint8_t)w;
        k[n] = (uint32_t)(d - w);
    }
    const uint64_t pontos = gpu_.pontos(t);
    if (!(e.c[0].modo & 0x100)) passos(0, k[0]);
    else if (pontos > e.pontos) passos(0, (uint32_t)(pontos - e.pontos));
    e.pontos = pontos;
    if (!(e.c[1].modo & 0x100)) passos(1, k[1]);
    const bool anda2 = !(e.c[2].modo & 1) || (e.c[2].modo >> 1 & 3) == 1 || (e.c[2].modo >> 1 & 3) == 2;
    const uint32_t s = e.div8 + k[2];
    e.div8 = (uint8_t)(s & 7);
    // O contador 2 não tem borda: parado = modos 0 e 3 com sincronismo.
    if (anda2) passos(2, e.c[2].modo & 0x200 ? s / 8 : k[2]);
}

void Tempos::borda_h(bool a, uint64_t t) {
    andar(t);
    Contador& c = e.c[0];
    if (sinc(0)) switch (c.modo >> 1 & 3) {
        case 0: c.parado = a; break;
        case 1: if (a) c.cont = 0; break;
        case 2: if (a) c.cont = 0; c.parado = !a; break;
        case 3: if (a) c.parado = false, c.livre = true; break;
    }
    if ((e.c[1].modo & 0x100) && a) passos(1, 1);
}

void Tempos::borda_v(bool a, uint64_t t) {
    andar(t);
    Contador& c = e.c[1];
    if (sinc(1)) switch (c.modo >> 1 & 3) {
        case 0: c.parado = a; break;
        case 1: if (a) c.cont = 0; break;
        case 2: if (a) c.cont = 0; c.parado = !a; break;
        case 3: if (a) c.parado = false, c.livre = true; break;
    }
}

uint32_t Tempos::ler(uint32_t reg) {
    const uint32_t n = reg >> 4 & 3;
    if (n == 3) return 0;
    Contador& c = e.c[n];
    switch (reg & 0xC) {
        case 0: return c.cont;
        case 4: {
            const uint32_t v = (c.modo & 0x3FFu) | (uint32_t)c.linha_alta << 10 | (uint32_t)c.viu_alvo << 11 | (uint32_t)c.viu_fim << 12;
            c.viu_alvo = c.viu_fim = false;
            return v;
        }
        case 8: return c.alvo;
        default: return 0;
    }
}

void Tempos::escrever(uint32_t reg, uint32_t v) {
    const uint32_t n = reg >> 4 & 3;
    if (n == 3) return;
    Contador& c = e.c[n];
    switch (reg & 0xC) {
        case 0:
            c.cont = (uint16_t)v;
            c.zerar = false;
            c.espera = 1;
            break;
        case 4: {
            c.modo = v & 0x3FF;
            c.livre = false;
            c.linha_alta = true;
            irq_.baixar(IrqT0 + (int)n);
            const bool ap = n == 0 ? gpu_.hblank(e.t) : gpu_.vblank();
            const int m = c.modo >> 1 & 3;
            c.parado = (c.modo & 1) && (m == 0 ? ap : m == 2 ? !ap : m == 3);
            if (n == 2) c.parado = false;
            c.cont = 0;
            c.irq_feita = c.zerar = false;
            c.espera = 1;
            break;
        }
        case 8: c.alvo = (uint16_t)v; break;
        default: break;
    }
}

uint32_t Tempos::ate_irq(int n) const {
    const Contador& c = e.c[n];
    if (!(c.modo & 0x30) || c.irq_feita) return 0;
    if (c.zerar) return 1;
    uint32_t ao_alvo = (uint16_t)(c.alvo - c.cont), ao_fim = (uint16_t)(0xFFFF - c.cont);
    if (!ao_alvo) ao_alvo = 0x10000;
    if (!ao_fim) ao_fim = 0x10000;
    uint32_t p = 0x10000;
    if (c.modo & 0x10) p = std::min(p, ao_alvo);
    if (c.modo & 0x20) p = std::min(p, ao_fim);
    return p;
}

uint64_t Tempos::proximo() const {
    uint64_t r = ~0ull;
    for (int n = 0; n < 3; n++) {
        const uint32_t p = ate_irq(n);
        if (!p) continue;
        const Contador& c = e.c[n];
        if (n < 2 && sinc(n)) r = std::min(r, gpu_.proxima_borda());  // a borda pode soltar ou zerar o contador
        if (n < 2 && !corre(n)) continue;
        if (n == 0 && (c.modo & 0x100)) r = std::min(r, gpu_.quando_ponto(e.pontos + p));
        else if (n == 1 && (c.modo & 0x100)) r = std::min(r, gpu_.quando_hblank(p));
        else if (n == 2) {
            const int m = c.modo >> 1 & 3;
            if ((c.modo & 1) && m != 1 && m != 2) continue;
            r = std::min(r, e.t + c.espera + (c.modo & 0x200 ? (uint64_t)p * 8 - e.div8 : p));
        } else {
            r = std::min(r, e.t + c.espera + p);
        }
    }
    return r;
}

}  // namespace rhemu::ps1
