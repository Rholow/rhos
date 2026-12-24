// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
// thanks-to: kingshriek
// RH-Emu — SCSP do Saturn. Ver scsp.hpp.
#include "scsp.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace rhemu::sat {
namespace {
enum : uint8_t { Ataque, Decai1, Decai2, Solta };
constexpr int32_t kMudo = 0x3FF;

int32_t abrir(uint16_t v) {   // o número de 16 bits com expoente da memória do DSP
    const int sinal = v >> 15 & 1;
    int ex = v >> 11 & 15;
    uint32_t u = (v & 0x7FFu) << 11;
    if (ex > 11) ex = 11, u |= (uint32_t)sinal << 22;
    else u |= (uint32_t)(sinal ^ 1) << 22;
    u |= (uint32_t)sinal << 23;
    return (int32_t)(u << 8) >> 8 >> ex;
}
uint16_t fechar(int32_t v) {
    const int sinal = v >> 23 & 1;
    uint32_t t = (uint32_t)(v ^ (int32_t)((uint32_t)v << 1)) & 0xFFFFFF;
    int ex = 0;
    while (ex < 12 && !(t & 0x800000)) t <<= 1, ex++;
    v = ex < 12 ? (int32_t)((uint32_t)v << ex) & 0x3FFFFF : (int32_t)((uint32_t)v << 11);
    return (uint16_t)((v >> 11 & 0x7FF) | sinal << 15 | ex << 11);
}
}  // namespace

void Scsp::reiniciar() {
    std::memset(&e, 0, sizeof e);
    for (Canal& c : e.c) c.fase = Solta, c.eg = kMudo, c.lfo_conta = 1;
    for (int32_t& r : e.recarga) r = -1;
    e.ruido = 1;
    programa_novo_ = true;
}

uint32_t Scsp::nivel() const {
    uint32_t p = e.scipd & reg(0x41E) & 0x7FF, n = 0;
    if (p & 0x700) p |= 0x80;   // do timer B em diante, todos usam o mesmo nível
    for (uint32_t b = 0; b < 8; b++) if (p >> b & 1) n = std::max(n, (uint32_t)((reg(0x424) >> b & 1) | (reg(0x426) >> b & 1) << 1 | (reg(0x428) >> b & 1) << 2));
    return n;
}

uint16_t Scsp::ler(uint32_t o) {
    o &= 0xFFE;
    if (o < 0x400) return reg(o);
    if (o < 0x430) switch (o) {
        case 0x404: return 0x0900;             // MIDI: nada na entrada, saída vazia
        case 0x408: return e.monitor;
        case 0x416: return reg(o) & 0x6000;    // a DMA acaba na hora
        case 0x41E: return reg(o);
        case 0x420: return (uint16_t)e.scipd;
        case 0x42C: return (uint16_t)e.mcipd;
        default: return 0;
    }
    if (o >= 0x600 && o < 0x680) return (uint16_t)e.pilha[(o - 0x600) / 2];
    if (o >= 0xC00 && o < 0xEC0) {
        const uint32_t k = o >> 2 & 127;
        const int32_t v = o < 0xE00 ? e.d.temp[k] : o < 0xE80 ? e.d.mems[k & 31] : e.d.mixs[k & 15];
        if (o >= 0xE80) return (uint16_t)(o & 2 ? v >> 4 : v & 15);
        return (uint16_t)(o & 2 ? v >> 8 : v & 0xFF);
    }
    if (o >= 0xEC0 && o < 0xEE0) return (uint16_t)e.d.efreg[(o - 0xEC0) / 2];
    if (o >= 0xEE0 && o < 0xEE4) return (uint16_t)e.d.exts[(o - 0xEE0) / 2];
    return reg(o);
}
void Scsp::esc(uint32_t o, uint16_t v, uint16_t mascara) {
    o &= 0xFFE;
    uint16_t& r = e.r[o >> 1];
    r = (uint16_t)((r & ~mascara) | (v & mascara));
    v = r;
    if (o < 0x400) {
        switch (o & 0x1E) {
            case 0x00: if (v & 0x1000) r &= 0xEFFF, e.tecla = 1; break;
            case 0x18: case 0x1A: case 0x1C: case 0x1E: r = 0; break;
            default: break;
        }
        return;
    }
    if (o < 0x430) {
        switch (o) {
            case 0x416: if (v & 0x1000) dma(); break;
            case 0x418: case 0x41A: case 0x41C: e.recarga[(o - 0x418) / 2] = v & 0xFF; break;
            case 0x420: e.scipd |= v & mascara & 0x20; break;
            case 0x422: e.scipd &= ~(uint32_t)(v & mascara); r = 0; break;
            case 0x42C: e.mcipd |= v & mascara & 0x20; break;
            case 0x42E: e.mcipd &= ~(uint32_t)(v & mascara); r = 0; break;
            default: break;
        }
        return;
    }
    if (o >= 0x600 && o < 0x680) { e.pilha[(o - 0x600) / 2] = (int16_t)v; return; }
    if (o >= 0x800 && o < 0xC00) { programa_novo_ = true; return; }
    if (o >= 0xC00 && o < 0xEC0) {
        const uint32_t k = o >> 2 & 127;
        int32_t& d = o < 0xE00 ? e.d.temp[k] : o < 0xE80 ? e.d.mems[k & 31] : e.d.mixs[k & 15];
        if (o >= 0xE80) d = o & 2 ? (d & 15) | (int32_t)((uint32_t)v << 16) >> 12 : (d & ~15) | (v & 15);
        else d = o & 2 ? (d & 0xFF) | (int32_t)((uint32_t)v << 16) >> 8 : (d & ~0xFF) | (v & 0xFF);
    }
}
// Dos registradores para a memória do som e de volta: imediato.
void Scsp::dma() {
    e.r[0x416 / 2] &= 0xEFFF;
    uint32_t m = (uint32_t)(reg(0x414) & 0xF000) << 4 | (reg(0x412) & 0xFFFE), d = reg(0x414) & 0xFFE;
    const bool zero = reg(0x416) & 0x4000, para_ram = reg(0x416) & 0x2000;
    const uint32_t n = (reg(0x416) & 0xFFE) / 2, ini = m;
    for (uint32_t k = 0; k < n; k++, m = (m + 2) & 0xFFFFE, d = (d + 2) & 0xFFE) {
        if (para_ram) {
            const uint16_t v = zero ? 0 : ler(d);
            if (m < kRam) ram_[m] = (uint8_t)(v >> 8), ram_[m + 1] = (uint8_t)v;
        } else if (d < 0x412 || d > 0x416) {
            esc(d, zero ? 0 : (uint16_t)m16(m));
        }
    }
    if (para_ram && sujou) sujou(dono, ini, n * 2);
    e.scipd |= IrqDma, e.mcipd |= IrqDma;
}

// Um passo da curva de volume e a tecla do canal n.
void Scsp::curva(int n) {
    Canal& c = e.c[n];
    const uint32_t r4 = rc(n, 8), r5 = rc(n, 0xA), krs = r5 >> 10 & 15, t = e.conta >> 5;
    const int oitava = (int)((rc(n, 0x10) >> 11 & 15) ^ 8) - 8;
    const uint32_t soma = krs == 15 ? 0 : (uint32_t)std::clamp((int)krs + oitava, 0, 15);
    const uint32_t taxa = c.fase == Ataque ? r4 & 31 : c.fase == Decai1 ? r4 >> 6 & 31 : c.fase == Decai2 ? r4 >> 11 & 31 : r5 & 31;
    const uint32_t v = std::min(taxa + soma, 31u);
    const int32_t antes = c.eg;
    if (taxa && !(c.fase == Ataque && taxa + soma >= 32)) {
        // Até a taxa 24, passos iguais, cada vez mais juntos; daí em diante, uma amostra sim e outra não, cada vez maiores.
        const uint32_t k = v < 24 ? (24 - v) >> 1 : 0, z = (uint32_t)std::countr_zero(t | 0x80000000u);
        const bool anda = v >= 24 ? !(t & 1) : v & 1 ? z == k + 1 || z == k + 2 : z == k;
        if (anda) {
            const uint32_t m = std::clamp(v, 24u, 30u), d = (32 - m) / 2 + (m & t >> 1 & 1);
            c.eg = std::clamp(antes + ((c.fase == Ataque ? ~antes : 16) >> d), 0, kMudo);
        }
    }
    if (c.fase == Decai1) { if ((uint32_t)antes >> 5 == (r5 >> 5 & 31)) c.fase = Decai2; }
    else if (c.fase == Ataque) { if (r5 & 0x4000 ? c.no_laco != 0 : antes == 0) c.fase = Decai1; }

    const bool aperta = rc(n, 0) & 0x800;
    if (!e.tecla || (c.fase == Solta) != aperta) return;
    if (!aperta) return void(c.fase = Solta);
    c.pos = 0, c.no_laco = c.volta = 0, c.toca = 1, c.fase = Ataque;
    c.eg = (r4 & 31) + soma >= 32 ? 0 : 0x280;
}
// O laço: sem ele, o som acaba em LEA; normal, de trás para a frente ou indo e voltando.
void Scsp::posicao(int n) {
    Canal& c = e.c[n];
    const uint32_t laco = rc(n, 0) >> 5 & 3, lsa = rc(n, 4), lea = rc(n, 6);
    uint32_t p = c.pos >> 14;
    if (!c.no_laco) {
        if (((p + 1) & 0xFFFF) <= lsa) return;
        if (laco == 2) p -= lsa + lea, c.volta = 1;
        c.no_laco = 1;
    } else {
        const uint32_t q = (c.volta ? 0u - p : p + 1) & 0xFFFF;   // a amostra seguinte
        if (c.volta ? q > (laco & 2 ? lsa : lea) : q <= lea) return;
        if (laco == 0) c.toca = 0;
        if (laco == 3) p += c.volta ? 2 * lsa : 0u - 2 * lea, c.volta ^= 1;
        else p += c.volta && !(laco & 2) ? lea - lsa : lsa - lea;
    }
    c.pos = (p & 0xFFFF) << 14 | (c.pos & 0x3FFF);
}

int32_t Scsp::canal(int n) {
    Canal& c = e.c[n];
    const uint32_t r0 = rc(n, 0), fonte = r0 >> 7 & 3, r6 = rc(n, 0xC), r8 = rc(n, 0x10), l = rc(n, 0x12);
    const uint16_t troca = (uint16_t)((r0 & 0x200 ? 0x7FFF : 0) ^ (r0 & 0x400 ? 0x8000 : 0));
    int32_t s = (int16_t)((fonte == 1 ? e.ruido << 8 : 0) ^ troca);
    uint32_t mon = 0;
    if (c.toca) {
        const uint32_t p = c.volta ? ~c.pos : c.pos, a = p >> 14 & 0xFFFF;
        mon = a >> 12 << 7;
        if (fonte == 0) {
            // As duas amostras vizinhas, com 6 bits de fração, mais a modulação por dois resultados da pilha. O endereço da
            // segunda sai com a fração do canal seguinte (defeito do chip, que se ouve na modulação).
            const uint32_t md = rc(n, 0xE), nivel = md >> 12, fr = p >> 8 & 63;
            const Canal& v = e.c[(n + 1) & 31];
            int32_t mod = 0;
            if (nivel > 4) mod = (int32_t)((uint32_t)(e.pilha[(e.conta + (md >> 6 & 63)) & 63] + e.pilha[(e.conta + (md & 63)) & 63]) << 6) >> (16 - nivel) & ~1;
            const auto desvio = [&](uint32_t f) { return (uint32_t)((int32_t)((uint32_t)(mod + (int32_t)f) >> 6 << 21) >> 21); };
            const uint32_t curto = rc(n, 6) & 0x780, masc = (r8 & 0x8000) && curto ? (1u << std::countr_zero(curto)) - 1 : ~0u;
            const uint32_t p0 = (desvio(fr) + a) & masc, p1 = (desvio((v.volta ? ~v.pos : v.pos) >> 8 & 63) + ((a + 1) & 0xFFFF)) & masc;
            const uint32_t f = ((uint32_t)mod + fr) & 63, sa = (r0 & 15) << 16 | rc(n, 2);
            const int32_t s0 = r0 & 16 ? m8(sa + p0) : m16((sa & ~1u) + p0 * 2), s1 = r0 & 16 ? m8(sa + p1) : m16((sa & ~1u) + p1 * 2);
            s = (int16_t)(((int16_t)((uint16_t)s0 ^ troca) * (int32_t)(64 - f) + (int16_t)((uint16_t)s1 ^ troca) * (int32_t)f) >> 6);
        }
        int32_t desafina = 0;
        if (const uint32_t q = l >> 5 & 7) {
            const uint32_t w = c.lfo;
            const int32_t v2 = (l >> 8 & 3) == 0 ? (int8_t)(w & ~1u) : (l >> 8 & 3) == 1 ? (w & 0x80 ? -128 : 126)
                             : (l >> 8 & 3) == 2 ? (int8_t)(((w & 63) ^ (w & 64 ? 63 : 0) ^ (w & 128 ? 127 : 0)) << 1) : (int8_t)(e.ruido & ~1u);
            desafina = ((int32_t)(0x40 ^ (r8 & 0x7FF) >> 4) * (v2 >> (7 - q))) >> 6;
        }
        c.pos = (c.pos + (((uint32_t)((int32_t)(0x400 ^ (r8 & 0x7FF)) + desafina) << ((r8 >> 11 & 15) ^ 8)) >> 4)) & 0x3FFFFFFF;
    }
    // O LFO anda entre a altura e o volume.
    if (!--c.lfo_conta) c.lfo++, c.lfo_conta = (uint16_t)(((8 - (l >> 10 & 3)) << 7 >> (l >> 12 & 7)) - 4);
    if (l & 0x8000) c.lfo = 0;
    e.ruido = e.ruido >> 1 | ((e.ruido >> 5 ^ e.ruido) & 1) << 16;

    int32_t at = (c.fase == Ataque && (rc(n, 8) & 0x20)) || (rc(n, 0xA) & 0x8000) ? 0 : c.eg;
    if ((reg(0x408) >> 11 & 31) == (uint32_t)n) e.monitor = (uint16_t)(mon | (uint32_t)c.fase << 5 | (uint32_t)at >> 5);
    if (r6 & 0x100) return s;   // SDIR: sem curva nem volume
    at += (int32_t)(r6 & 255) << 2;
    if (const uint32_t q = l & 7) {
        const uint32_t w = c.lfo;
        at += (int32_t)(((l >> 3 & 3) == 0 ? w & 0xFE : (l >> 3 & 3) == 1 ? (w & 0x80 ? 0xFE : 0) : (l >> 3 & 3) == 2 ? (w & 0x80 ? ~w & 0x7F : w) << 1 : e.ruido & 0xFE) >> (7 - q));
    }
    at = std::min(at, kMudo);
    return s * ((at & 63) ^ 127) >> ((at >> 6) + 7);   // 6 dB a cada 64, em linha reta entre eles
}

void Scsp::amostra(int16_t cd_e, int16_t cd_d, int16_t* sai) {
    int32_t es = 0, di = 0;
    // Volume (6 dB por passo; 0 = mudo) e o lado que fica mais baixo (3 dB por passo).
    const auto somar = [&](int32_t s, uint32_t v, uint32_t p) {
        if (!v || !s) return;
        const int32_t cheio = 0x80 << v;
        int32_t menos = cheio >> ((p & 15) >> 1);
        if (p & 1) menos -= menos >> 2;
        if ((p & 15) == 15) menos = 0;
        es += s * (p & 16 ? cheio : menos) >> 14, di += s * (p & 16 ? menos : cheio) >> 14;
    };
    // Os três contadores e o pedido a cada amostra.
    const uint32_t passo = e.conta >> 5;
    uint32_t p = IrqAmostra;
    for (uint32_t k = 0; k < 3; k++) {
        if (passo & ((1u << (reg(0x418 + 2 * k) >> 8 & 7)) - 1)) continue;
        if (e.recarga[k] >= 0) e.timer[k] = (uint8_t)e.recarga[k], e.recarga[k] = -1;
        else e.timer[k]++;
        if (e.timer[k] == 0xFF) p |= (uint32_t)IrqTimerA << k;
    }
    e.scipd |= p, e.mcipd |= p;

    e.d.exts[0] = cd_e, e.d.exts[1] = cd_d;
    if (programa_novo_) preparar_dsp();
    if (passos_) dsp();
    std::memset(e.d.mixs, 0, sizeof e.d.mixs);
    for (int n = 0; n < 32; n++) {
        Canal& c = e.c[n];
        const bool sempre = rc(n, 0xA) & 0x8000;
        if (c.eg >= 0x3C0 && !sempre) c.toca = 0;
        // Solto e mudo, não há o que calcular (quase todos os canais, quase sempre).
        c.quieto = c.fase == Solta && c.eg == kMudo && !sempre && !(rc(n, 0) & 0x680) && !(rc(n, 0xC) & 0x100);
        if (!c.quieto || e.tecla) curva(n);
        if (c.fase != Solta) c.quieto = 0;
        posicao(n);
    }
    e.tecla = 0;
    for (int n = 0; n < 32; n++) {
        Canal& c = e.c[n];
        int32_t s = 0;
        if (!c.quieto) {
            s = canal(n);
        } else {
            const uint32_t l = rc(n, 0x12);
            if (!--c.lfo_conta) c.lfo++, c.lfo_conta = (uint16_t)(((8 - (l >> 10 & 3)) << 7 >> (l >> 12 & 7)) - 4);
            if (l & 0x8000) c.lfo = 0;
            e.ruido = e.ruido >> 1 | ((e.ruido >> 5 ^ e.ruido) & 1) << 16;
            if ((reg(0x408) >> 11 & 31) == n) e.monitor = Solta << 5 | 31;
        }
        // O resultado só chega à pilha quatro canais depois.
        const uint32_t w = e.conta - 4;
        if (!(rc((int)(w & 31), 0xC) & 0x200)) e.pilha[w & 63] = e.atraso[3];
        e.atraso[3] = e.atraso[2], e.atraso[2] = e.atraso[1], e.atraso[1] = e.atraso[0], e.atraso[0] = (int16_t)s;
        e.conta++;
        const uint32_t v = rc(n, 0x16);
        if (s) {
            const uint32_t m = rc(n, 0x14);
            if (m & 7) { int32_t& x = e.d.mixs[m >> 3 & 15]; x = (int32_t)((uint32_t)(x + ((s * 16) >> (7 - (m & 7)))) << 12) >> 12; }
            somar(s, v >> 13, v >> 8 & 31);
        }
        // Os 16 resultados do DSP saem pelos canais 0 a 15; o som do CD, pelos 16 e 17.
        if (n < 18) somar(n < 16 ? e.d.efreg[n] : e.d.exts[n & 1], v >> 5 & 7, v & 31);
    }
    const uint32_t mv = reg(0x400) & 15;
    int32_t g = mv ? 2 << (mv >> 1) : 0;
    if (!(mv & 1)) g -= g >> 2;
    sai[0] = (int16_t)std::clamp((int32_t)((int64_t)es * g >> 8), -32768, 32767), sai[1] = (int16_t)std::clamp((int32_t)((int64_t)di * g >> 8), -32768, 32767);
}

void Scsp::preparar_dsp() {
    programa_novo_ = false;
    passos_ = 0;
    for (int k = 0; k < 128; k++) {
        const uint16_t* i = &e.r[(0x800 >> 1) + k * 4];
        if (i[0] | i[1] | i[2] | i[3]) passos_ = k + 1;
        const auto b = [&](int w, int d, int m) { return (uint8_t)(i[w] >> d & m); };
        prog_[k] = {b(0, 8, 127), b(0, 7, 1), b(0, 0, 127), b(1, 15, 1), b(1, 13, 3), b(1, 6, 63), b(1, 5, 1), b(1, 0, 31), b(2, 15, 1), b(2, 14, 1), b(2, 13, 1), b(2, 12, 1),
                    b(2, 8, 15), b(2, 7, 1), b(2, 6, 1), b(2, 4, 3), b(2, 3, 1), b(2, 2, 1), b(2, 1, 1), b(2, 0, 1), b(3, 8, 1), b(3, 9, 63), b(3, 2, 31), b(3, 1, 1), b(3, 0, 1)};
    }
    passos_ = passos_ ? std::min(passos_ + 1, 128) : 0;   // mais um passo vazio, que é o estado em que os outros vazios deixam
}
// Cada passo usa o resultado da conta do passo anterior. A memória leva dois: pedida num passo, lida no seguinte e guardada
// (IWT) no terceiro.
void Scsp::dsp() {
    const auto s24 = [](int32_t v) { return (int32_t)((uint32_t)v << 8) >> 8; };
    const uint32_t tam = 0x2000u << (reg(0x402) >> 7 & 3), base = (reg(0x402) & 0x7Fu) << 12;
    Dsp& d = e.d;
    for (int k = 0; k < passos_; k++) {
        const PassoDsp& i = prog_[k];
        if (i.ira < 0x20) d.ent = s24(d.mems[i.ira]);
        else if (i.ira < 0x30) d.ent = d.mixs[i.ira & 15] * 16;
        else if (i.ira < 0x32) d.ent = d.exts[i.ira & 1] * 256;
        int32_t y = i.ysel == 0 ? d.frc : i.ysel == 1 ? (int16_t)reg(0x700 + 2 * (uint32_t)i.coef) >> 3 : i.ysel == 2 ? d.yreg >> 11 & 0x1FFF : d.yreg >> 4 & 0xFFF;
        y = (int32_t)((uint32_t)y << 19) >> 19;
        if (i.yrl) d.yreg = d.ent & 0xFFFFFF;
        const bool dobro = i.shift == 1 || i.shift == 2, corta = i.shift < 2;
        int32_t sh = dobro ? d.acc * 2 : d.acc;
        sh = corta ? std::clamp(sh, -0x800000, 0x7FFFFF) : s24(sh);
        if (i.frcl) d.frc = i.shift == 3 ? sh & 0xFFF : sh >> 11 & 0x1FFF;
        const int32_t t = s24(d.temp[(i.tra + d.dec) & 127]);
        int32_t b = i.zero ? 0 : i.bsel ? d.acc : t;
        if (i.negb) b = -b;
        d.acc = (int32_t)((uint32_t)((int32_t)((int64_t)y * (i.xsel ? d.ent : t) >> 12) + b) << 6) >> 6;   // 26 bits
        if (i.ewt) d.efreg[i.ewa] = (int16_t)(sh >> 8);
        if (i.twt) d.temp[(i.twa + d.dec) & 127] = sh;
        if (i.iwt) d.mems[i.iwa] = d.lido;
        if (d.pende == 3) { if (d.ende < kRam) ram_[d.ende] = (uint8_t)(d.escrito >> 8), ram_[d.ende + 1] = (uint8_t)d.escrito; }
        else if (d.pende) d.lido = d.pende == 2 ? m16(d.ende) * 256 : abrir((uint16_t)m16(d.ende));
        d.pende = 0;
        if (i.mrd || i.mwt) {
            uint32_t a = reg(0x780 + 2 * (uint32_t)i.masa) + i.nxadr;
            if (i.adreb) a += (uint32_t)((int32_t)((uint32_t)d.adrs << 20) >> 20);
            a = i.table ? a & 0xFFFF : (a + d.dec) & (tam - 1);
            d.ende = (a + base) * 2 & 0xFFFFE;
            d.pende = i.mrd ? i.nofl ? 2 : 1 : 3;
            if (i.mwt) d.escrito = i.nofl ? (uint16_t)(sh >> 8) : fechar(sh);
        }
        if (i.adrl) d.adrs = (i.shift == 3 ? sh >> 12 : d.ent >> 16) & 0xFFF;
    }
    if (!d.dec) d.dec = tam;
    d.dec--;
}

}  // namespace rhemu::sat
