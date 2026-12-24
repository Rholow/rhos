// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
// thanks-to: kingshriek
// RH-Emu — SCSP do Saturn. Ver scsp.hpp.
#include "scsp.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rhemu::sat {
namespace {
enum : uint8_t { Ataque, Decai1, Decai2, Solta };
// Tempo de cada taxa da curva, em ms.
constexpr double kAtaque[64] = {0, 0, 8100, 6900, 6000, 4800, 4000, 3400, 3000, 2400, 2000, 1700, 1500, 1200, 1000, 860, 760, 600, 500, 430, 380, 300, 250, 220, 190, 150, 130, 110, 95,
    76, 63, 55, 47, 38, 31, 27, 24, 19, 15, 13, 12, 9.4, 7.9, 6.8, 6.0, 4.7, 3.8, 3.4, 3.0, 2.4, 2.0, 1.8, 1.6, 1.3, 1.1, 0.93, 0.85, 0.65, 0.53, 0.44, 0.40, 0.35, 0.0, 0.0};
constexpr double kDecai[64] = {0, 0, 118200, 101300, 88600, 70900, 59100, 50700, 44300, 35500, 29600, 25300, 22200, 17700, 14800, 12700, 11100, 8900, 7400, 6300, 5500, 4400, 3700, 3200, 2800,
    2200, 1800, 1600, 1400, 1100, 920, 790, 690, 550, 460, 390, 340, 270, 230, 200, 170, 140, 110, 98, 85, 68, 57, 49, 43, 34, 28, 25, 22, 18, 14, 12, 11, 8.5, 7.1, 6.1, 5.4, 4.3, 3.6, 3.1};
constexpr float kLfo[32] = {0.17f, 0.19f, 0.23f, 0.27f, 0.34f, 0.39f, 0.45f, 0.55f, 0.68f, 0.78f, 0.92f, 1.10f, 1.39f, 1.60f, 1.87f, 2.27f,
    2.87f, 3.31f, 3.92f, 4.79f, 6.15f, 7.18f, 8.60f, 10.8f, 14.4f, 17.2f, 21.5f, 28.7f, 43.1f, 57.4f, 86.1f, 172.3f};
constexpr float kCentos[8] = {0, 7, 13.5f, 27, 55, 112, 230, 494};
constexpr int32_t kEgMax = 0x3FF << 16;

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

Scsp::Scsp() {
    for (int k = 0; k < 64; k++) {
        const auto passo = [](double ms) { return ms > 0 ? (int32_t)(1023 * 1000.0 / (44100.0 * ms) * 65536) : 0; };
        ar_[k] = k >= 62 ? 1024 << 16 : passo(kAtaque[k]), dr_[k] = passo(kDecai[k]);
    }
    for (int k = 0; k < 1024; k++) vol_[k] = (int32_t)std::lround(std::pow(10.0, -k * (3.0 / 32) / 20) * 32768);
    for (int k = 0; k < 32; k++) lfo_[k] = (uint32_t)(kLfo[k] / 44100.0 * 4294967296.0);
    for (int s = 0; s < 8; s++) for (int k = 0; k < 256; k++) plfo_[s][k] = (int32_t)std::lround(std::pow(2.0, kCentos[s] * (k - 128) / 128 / 1200) * 4096);
    reiniciar();
}
void Scsp::reiniciar() {
    std::memset(&e, 0, sizeof e);
    for (Canal& c : e.c) c.fase = Solta;
    for (int32_t& r : e.recarga) r = -1;
    e.ruido = 0x12345678;
    programa_novo_ = true;
}

uint32_t Scsp::nivel() const {
    uint32_t p = e.scipd & reg(0x41E) & 0x7FF, n = 0;
    if (p & 0x700) p |= 0x80;   // do timer B em diante, todos usam o mesmo nível
    for (uint32_t b = 0; b < 8; b++) if (p >> b & 1) n = std::max(n, (uint32_t)((reg(0x424) >> b & 1) | (reg(0x426) >> b & 1) << 1 | (reg(0x428) >> b & 1) << 2));
    return n;
}

void Scsp::taxas(int n) {
    Canal& c = e.c[n];
    const int oit = ((rc(n, 0x10) >> 11 & 15) ^ 8) - 8, krs = rc(n, 0xA) >> 10 & 15;
    const int base = krs == 15 ? 0 : oit + 2 * krs + (rc(n, 0x10) >> 9 & 1);
    const auto t = [&](const int32_t* tab, int r) { return r ? tab[std::clamp(base + 2 * r, 0, 63)] : 0; };
    c.ar = t(ar_, rc(n, 8) & 31), c.d1r = t(dr_, rc(n, 8) >> 6 & 31), c.d2r = t(dr_, rc(n, 8) >> 11 & 31);
    c.rr = t(dr_, rc(n, 0xA) & 31), c.dl = 31 - (rc(n, 0xA) >> 5 & 31);
    const uint32_t f = (rc(n, 0x10) & 0x3FFu) + 0x400;
    c.passo = oit + 2 >= 0 ? f << (oit + 2) : f >> -(oit + 2);
}
void Scsp::teclas() {
    e.tecla = 0;
    for (int n = 0; n < 32; n++) {
        const bool b = rc(n, 0) & 0x800;
        Canal& c = e.c[n];
        if (b && c.fase == Solta) {
            c.ligado = 1, c.pos = 0, c.volta = c.no_laco = 0;
            taxas(n);
            c.fase = Ataque, c.eg = 0x17F << 16;
        } else if (!b) {
            c.fase = Solta;
        }
    }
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
        const int n = (int)(o >> 5);
        switch (o & 0x1E) {
            case 0x00: if (v & 0x1000) r &= 0xEFFF, e.tecla = 1; break;
            case 0x08: case 0x0A: case 0x10: taxas(n); break;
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

int32_t Scsp::canal(int n) {
    Canal& c = e.c[n];
    const uint32_t r0 = rc(n, 0), sa = (r0 & 15) << 16 | rc(n, 2), fonte = r0 >> 7 & 3, laco = r0 >> 5 & 3;
    const int32_t lsa = rc(n, 4), lea = rc(n, 6);
    const uint16_t troca = (uint16_t)((r0 & 0x200 ? 0x7FFF : 0) ^ (r0 & 0x400 ? 0x8000 : 0));
    const uint32_t r5 = rc(n, 0xA), r6 = rc(n, 0xC);
    int32_t s = 0;
    if (fonte == 1) {
        s = (int16_t)((e.ruido >> 8) ^ troca);
    } else if (fonte == 0) {
        // Som: as duas amostras vizinhas e a fração entre elas, mais a modulação por outros canais.
        int32_t p = c.pos >> 12, fr = c.pos & 0xFFF, soma = 0;
        const uint32_t md = rc(n, 0xE), nivel = md >> 12;
        if (nivel > 4) {
            const int32_t x = e.pilha[(e.conta + (md >> 6 & 63)) & 63] + e.pilha[(e.conta + (md & 63)) & 63];
            const int32_t w = (int32_t)((uint32_t)x << 6) >> (16 - nivel) & ~1;   // com 6 bits de fração
            fr += (w & 63) << 6, soma = (w >> 6) + (fr >> 12), fr &= 0xFFF;
        }
        int32_t q = p + 1;
        if (laco == 1 && q >= lea && c.no_laco) q = lsa;
        const int32_t masc = rc(n, 0x10) & 0x8000 ? std::max(lea, 1) - 1 : 0xFFFF;   // onda curta: a posição dá a volta
        p = (p + soma) & (masc | 0), q = (q + soma) & masc;
        const int32_t a = r0 & 16 ? m8(sa + (uint32_t)p) * 256 : m16((sa & ~1u) + (uint32_t)p * 2);
        const int32_t b = r0 & 16 ? m8(sa + (uint32_t)q) * 256 : m16((sa & ~1u) + (uint32_t)q * 2);
        s = ((int16_t)((uint16_t)a ^ troca) * (4096 - fr) + (int16_t)((uint16_t)b ^ troca) * fr) >> 12;
    } else {
        s = (int16_t)troca;
    }
    // O LFO: altura e volume.
    const uint32_t l = rc(n, 0x12);
    int32_t at = 0;
    uint32_t passo = c.passo;
    if (l & 0xE7) {
        const uint32_t f = c.lfo >> 24;
        if (l & 7) {   // 0 a 255, até 24 dB
            const uint32_t w = l >> 3 & 3, v = w == 0 ? f : w == 1 ? (f < 128 ? 0 : 255) : w == 2 ? (f < 128 ? f * 2 : 511 - f * 2) : e.ruido & 255;
            at = (int32_t)(v >> (7 - (l & 7)));
        }
        if (l & 0xE0) {
            const uint32_t w = l >> 8 & 3;
            const int32_t v = w == 0 ? (int8_t)f : w == 1 ? (f < 128 ? 127 : -128) : w == 2 ? (f < 64 ? (int)f * 2 : f < 192 ? 255 - (int)f * 2 : (int)f * 2 - 511) : (int8_t)e.ruido;
            passo = (uint32_t)((uint64_t)passo * (uint32_t)plfo_[l >> 5 & 7][std::clamp(v, -128, 127) + 128] >> 12);
        }
    }
    if (l & 0x8000) c.lfo = 0;
    else c.lfo += lfo_[l >> 10 & 31];
    // Anda a posição.
    if (fonte == 0) {
        c.pos += c.volta ? -(int32_t)passo : (int32_t)passo;
        int32_t p = c.pos >> 12;
        const auto por = [&](int32_t x) { c.pos = x * 4096 + (c.pos & 0xFFF), p = x; };
        if (!c.no_laco && p >= lsa) {
            c.no_laco = 1;
            if (laco == 2) por(lea - (p - lsa)), c.volta = 1;
        }
        if (c.no_laco) {
            const int32_t t = std::max(lea - lsa, 1);
            switch (laco) {
                case 0: if (p >= lea) c.ligado = 0; break;
                case 1: if (p >= lea) por(lsa + (p - lea) % t); break;
                case 2: if (p < lsa) por(lea - (lsa - p) % t); break;
                default:
                    if (!c.volta && p >= lea) por(std::max(2 * lea - p, lsa)), c.volta = 1;
                    else if (c.volta && p < lsa) por(std::min(2 * lsa - p, std::max(lea, lsa))), c.volta = 0;
            }
        }
    }
    // A curva de volume.
    const bool sem_curva = r5 & 0x8000, preso = c.fase == Ataque && (rc(n, 8) & 0x20);
    const int32_t antes = c.eg;
    const uint8_t fase = c.fase;
    switch (c.fase) {
        case Ataque:
            c.eg = std::min(c.eg + c.ar, kEgMax);
            if (r5 & 0x4000 ? c.no_laco != 0 : c.eg >= kEgMax) c.fase = c.d1r >= 1024 << 16 ? Decai2 : Decai1;
            break;
        case Decai1:
            c.eg = std::max(c.eg - c.d1r, 0);
            if (c.eg >> 21 <= c.dl) c.fase = Decai2;
            break;
        case Decai2: c.eg = std::max(c.eg - c.d2r, 0); break;
        default:
            c.eg -= c.rr;
            if (c.eg <= 0) { c.eg = 0; if (!sem_curva) c.ligado = 0; }
    }
    if ((reg(0x408) >> 11 & 31) == (uint32_t)n) e.monitor = (uint16_t)((c.pos >> 24 & 15) << 7 | fase << 5 | (31 - ((sem_curva || preso ? kEgMax : antes) >> 21)));
    if (r6 & 0x100) return s;   // SDIR: sem curva nem volume
    if (!sem_curva && !preso) {
        if (fase == Ataque) s = (int32_t)((int64_t)s * (c.eg >> 16) >> 10);
        else at += 0x3FF - (c.eg >> 16);
    }
    at += (int32_t)(r6 & 255) << 2;
    return at >= 0x3FF ? 0 : s * vol_[at] >> 15;
}

void Scsp::amostra(int16_t cd_e, int16_t cd_d, int16_t* sai) {
    int32_t es = 0, di = 0;
    // Volume (6 dB por passo; 0 = mudo) e lado, em atenuação.
    const auto somar = [&](int32_t s, uint32_t v, uint32_t p) {
        if (!v || !s) return;
        const int32_t base = (int32_t)(7 - v) * 64, lado = (p & 15) == 15 ? 1024 : (int32_t)(p & 15) * 32;
        const int32_t a = base + (p & 16 ? 0 : lado), b = base + (p & 16 ? lado : 0);
        if (a < 1024) es += s * vol_[a] >> 15;
        if (b < 1024) di += s * vol_[b] >> 15;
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
    if (e.tecla) teclas();
    for (int n = 0; n < 32; n++) {
        const int32_t s = e.c[n].ligado ? std::clamp(canal(n), -32768, 32767) : 0;
        if (!e.c[n].ligado && (reg(0x408) >> 11 & 31) == n) e.monitor = (uint16_t)((e.c[n].pos >> 24 & 15) << 7 | Solta << 5 | 31);
        e.ruido = e.ruido * 1103515245 + 12345;
        // O resultado só chega à pilha quatro canais depois.
        const uint32_t w = e.conta - 4;
        if (!(rc((int)(w & 31), 0xC) & 0x200)) e.pilha[w & 63] = e.atraso[3];
        e.atraso[3] = e.atraso[2], e.atraso[2] = e.atraso[1], e.atraso[1] = e.atraso[0], e.atraso[0] = (int16_t)s;
        e.conta++;
        if (!s) continue;
        const uint32_t m = rc(n, 0x14), v = rc(n, 0x16);
        if (m & 7) e.d.mixs[m >> 3 & 15] += (s * 16) >> (7 - (m & 7));
        somar(s, v >> 13, v >> 8 & 31);
    }
    if (programa_novo_) preparar_dsp();
    if (passos_) dsp();
    std::memset(e.d.mixs, 0, sizeof e.d.mixs);
    for (int k = 0; k < 16; k++) { const uint32_t v = rc(k, 0x16); somar(e.d.efreg[k], v >> 5 & 7, v & 31); }
    // O som do CD entra pelos canais 16 e 17.
    e.d.exts[0] = cd_e, e.d.exts[1] = cd_d;
    somar(cd_e, rc(16, 0x16) >> 5 & 7, rc(16, 0x16) & 31), somar(cd_d, rc(17, 0x16) >> 5 & 7, rc(17, 0x16) & 31);
    const uint32_t mv = reg(0x400) & 15;
    const int32_t g = mv ? vol_[(15 - mv) * 32] : 0;
    sai[0] = (int16_t)std::clamp((int32_t)((int64_t)es * g >> 15), -32768, 32767), sai[1] = (int16_t)std::clamp((int32_t)((int64_t)di * g >> 15), -32768, 32767);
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
    if (!passos_) std::memset(e.d.efreg, 0, sizeof e.d.efreg);
}
void Scsp::dsp() {
    const auto s24 = [](int32_t v) { return (int32_t)((uint32_t)v << 8) >> 8; };
    const uint32_t rbl = 0x2000u << (reg(0x402) >> 7 & 3), rbp = (reg(0x402) & 0x7Fu) << 12;
    int32_t acc = 0, memval = 0, frc = 0, yreg = 0;
    uint32_t adrs = 0;
    Dsp& d = e.d;
    std::memset(d.efreg, 0, sizeof d.efreg);
    for (int k = 0; k < passos_; k++) {
        const PassoDsp& i = prog_[k];
        int32_t ent = i.ira <= 0x1F ? d.mems[i.ira] : i.ira <= 0x2F ? d.mixs[i.ira - 0x20] * 16 : i.ira <= 0x31 ? d.exts[i.ira - 0x30] * 256 : 0;
        ent = s24(ent);
        if (i.iwt) { d.mems[i.iwa] = memval; if (i.ira == i.iwa) ent = memval; }
        const int32_t t = s24(d.temp[(i.tra + d.dec) & 127]);
        int32_t b = i.zero ? 0 : i.bsel ? acc : t;
        if (i.negb) b = -b;
        const int32_t x = i.xsel ? ent : t;
        int32_t y = i.ysel == 0 ? frc : i.ysel == 1 ? (int16_t)reg(0x700 + 2 * (uint32_t)i.coef) >> 3 : i.ysel == 2 ? yreg >> 11 & 0x1FFF : yreg >> 4 & 0xFFF;
        if (i.yrl) yreg = ent;
        const int32_t a2 = (int32_t)((uint32_t)acc << 1);
        const int32_t sh = i.shift == 0 ? std::clamp(acc, -0x800000, 0x7FFFFF) : i.shift == 1 ? std::clamp(a2, -0x800000, 0x7FFFFF) : i.shift == 2 ? s24(a2) : s24(acc);
        y = (int32_t)((uint32_t)y << 19) >> 19;
        acc = (int32_t)((int64_t)x * y >> 12) + b;
        acc = (int32_t)((uint32_t)acc << 6) >> 6;   // 26 bits
        if (i.twt) d.temp[(i.twa + d.dec) & 127] = sh;
        if (i.frcl) frc = i.shift == 3 ? sh & 0xFFF : sh >> 11 & 0x1FFF;
        if (i.mrd || i.mwt) {
            uint32_t a = reg(0x780 + 2 * (uint32_t)i.masa);
            if (!i.table) a += d.dec;
            if (i.adreb) a += adrs & 0xFFF;
            if (i.nxadr) a++;
            a = ((a & (i.table ? 0xFFFF : rbl - 1)) + rbp) * 2 & 0xFFFFE;
            if (k & 1) {   // a memória só atende nos passos ímpares
                if (i.mrd) memval = i.nofl ? m16(a) * 256 : abrir((uint16_t)m16(a));
                if (i.mwt && a < kRam) { const uint16_t v = i.nofl ? (uint16_t)(sh >> 8) : fechar(sh); ram_[a] = (uint8_t)(v >> 8), ram_[a + 1] = (uint8_t)v; }
            }
        }
        if (i.adrl) adrs = i.shift == 3 ? (uint32_t)(sh >> 12) & 0xFFF : (uint32_t)(ent >> 16);
        if (i.ewt) d.efreg[i.ewa] = (int16_t)(d.efreg[i.ewa] + (sh >> 8));
    }
    d.dec--;
}

}  // namespace rhemu::sat
