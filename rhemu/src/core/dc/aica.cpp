// license:BSD-3-Clause
// copyright-holders:ElSemi, Deunan Knute, R. Belmont
// thanks-to: kingshriek
// RH-Emu — AICA do Dreamcast. Ver aica.hpp.
#include "aica.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rhemu::dc {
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
constexpr int kQuant[8] = {230, 230, 230, 230, 307, 409, 512, 614};
constexpr int32_t kEgMax = 0x3FF << 16;
int clip16(int v) { return std::clamp(v, -32768, 32767); }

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

Aica::Aica() {
    for (int k = 0; k < 64; k++) {
        const auto passo = [](double ms) { return ms > 0 ? (int32_t)(1023 * 1000.0 / (44100.0 * ms) * 65536) : 0; };
        ar_[k] = k >= 62 ? 1024 << 16 : passo(kAtaque[k]), dr_[k] = passo(kDecai[k]);
    }
    for (int k = 0; k < 1024; k++) vol_[k] = (int32_t)std::lround(std::pow(10.0, -k * (3.0 / 32) / 20) * 32768);
    for (int k = 0; k < 32; k++) lfo_[k] = (uint32_t)(kLfo[k] / 44100.0 * 4294967296.0);
    for (int s = 0; s < 8; s++) for (int k = 0; k < 256; k++) plfo_[s][k] = (int32_t)std::lround(std::pow(2.0, kCentos[s] * (k - 128) / 128 / 1200) * 4096);
    reiniciar();
}
void Aica::reiniciar() {
    std::memset(&e, 0, sizeof e);
    for (Canal& c : e.c) c.fase = Solta, c.fim_laco = 1;
    e.ruido = 0x12345678, e.armreset = 1;
    programa_novo_ = true;
}

void Aica::ver_arm() {
    const uint32_t p = e.scipd & reg(0x289C) & 0x7FF;
    if (!p || e.fiq) return;
    int b = 0;
    while (!(p >> b & 1)) b++;
    b = std::min(b, 7);
    e.nivel = (uint8_t)((reg(0x28A8) >> b & 1) | (reg(0x28AC) >> b & 1) << 1 | (reg(0x28B0) >> b & 1) << 2);
    e.fiq = 1;
}

void Aica::taxas(int n) {
    Canal& c = e.c[n];
    const int oit = ((rc(n, 0x18) >> 11 & 15) ^ 8) - 8, krs = rc(n, 0x14) >> 10 & 15;
    const int base = krs == 15 ? 0 : oit + 2 * krs + (rc(n, 0x18) >> 9 & 1);
    const auto t = [&](const int32_t* tab, int r) { return r ? tab[std::clamp(base + 2 * r, 0, 63)] : 0; };
    c.ar = t(ar_, rc(n, 0x10) & 31), c.d1r = t(dr_, rc(n, 0x10) >> 6 & 31), c.d2r = t(dr_, rc(n, 0x10) >> 11 & 31);
    c.rr = t(dr_, rc(n, 0x14) & 31), c.dl = 31 - (rc(n, 0x14) >> 5 & 31);
    const uint32_t f = (rc(n, 0x18) & 0x3FFu) + 0x400;
    c.passo = oit + 2 >= 0 ? f << (oit + 2) : f >> -(oit + 2);
}
void Aica::comecar(int n) {
    Canal& c = e.c[n];
    c.ligado = 1, c.fim_laco = 0, c.pos = 0, c.adpcm = 0;
    c.ant = c.prox = c.ant_laco = 0, c.quant = c.quant_laco = 127;
    taxas(n);
    c.fase = Ataque, c.eg = 0x17F << 16;
    c.fase_f = Ataque, c.filtro = rc(n, 0x2C) & 0x1FFF, c.f1 = c.f2 = 0;
}
void Aica::tecla() {
    for (int n = 0; n < 64; n++) {
        const bool b = rc(n, 0) & 0x4000;
        Canal& c = e.c[n];
        if (b && c.fase == Solta) comecar(n);
        else if (!b && c.fase != Solta) c.fase = Solta, c.fase_f = Solta;
    }
}

uint32_t Aica::ler(uint32_t o) {
    o &= 0x7FFC;
    if (o >= 0x4800) return 0;
    switch (o) {
        case 0x2808: return 0x0900;             // MIDI: nada na entrada, saída vazia
        case 0x2810: {
            Canal& c = e.c[reg(0x280C) >> 8 & 63];
            uint32_t v = (uint32_t)c.fim_laco << 15;
            c.fim_laco = 0;
            if (reg(0x280C) & 0x4000) return v | (uint32_t)c.fase_f << 13 | (uint32_t)(c.filtro & 0x1FF8);
            const int at = c.ligado ? 0x3FF - (c.eg >> 16) : 0x3FF;
            return v | (uint32_t)c.fase << 13 | (uint32_t)(at << 3);
        }
        case 0x2814: { const Canal& c = e.c[reg(0x280C) >> 8 & 63]; return (c.pos >> 12) & 0xFFFF; }
        case 0x2890: case 0x2894: case 0x2898: return (reg(o) & 0x700u) | (e.timer[(o - 0x2890) / 4] >> 8 & 0xFF);
        case 0x28A0: return e.scipd;
        case 0x28B8: return e.mcipd;
        case 0x2C00: return (reg(o) & 0xFF00u) | e.armreset;
        case 0x2D00: return e.nivel;
        case 0x2D04: return e.fiq;
    }
    if (o >= 0x4000 && o < 0x4580) {
        const uint32_t k = (o >> 3) & 127;
        const int32_t v = o < 0x4400 ? e.d.temp[k] : o < 0x4500 ? e.d.mems[k & 31] : e.d.mixs[k & 15];
        if (o >= 0x4500) return o & 4 ? (uint32_t)v >> 4 & 0xFFFF : (uint32_t)v & 15;
        return o & 4 ? (uint32_t)v >> 8 & 0xFFFF : (uint32_t)v & 0xFF;
    }
    if (o >= 0x4580 && o < 0x45C0) return (uint16_t)e.d.efreg[(o - 0x4580) / 4];
    if (o >= 0x45C0 && o < 0x45C8) return (uint16_t)e.d.exts[(o - 0x45C0) / 4];
    return reg(o);
}
void Aica::esc(uint32_t o, uint32_t v, uint32_t mascara) {
    o &= 0x7FFC;
    if (o >= 0x4800) return;
    uint16_t& r = e.r[o >> 2];
    r = (uint16_t)((r & ~mascara) | (v & mascara));
    v = r;
    if (o < 0x2000) {
        const int n = (int)(o >> 7);
        switch (o & 0x7F) {
            case 0x00: if (v & 0x8000) r &= 0x7FFF, tecla(); break;
            case 0x10: case 0x14: case 0x18: taxas(n); break;
            case 0x1C: if (v & 0x8000) e.c[n].lfo = 0; break;
        }
        return;
    }
    if (o >= 0x3400 && o < 0x3C00) { programa_novo_ = true; return; }
    if (o >= 0x4000 && o < 0x4580) {
        const uint32_t k = (o >> 3) & 127;
        int32_t& d = o < 0x4400 ? e.d.temp[k] : o < 0x4500 ? e.d.mems[k & 31] : e.d.mixs[k & 15];
        if (o >= 0x4500) d = o & 4 ? (d & 15) | (int32_t)(v << 16) >> 12 : (d & ~15) | (int32_t)(v & 15);
        else d = o & 4 ? (d & 0xFF) | (int32_t)(v << 16) >> 8 : (d & ~0xFF) | (int32_t)(v & 0xFF);
        return;
    }
    switch (o) {
        case 0x288C: if (v & 1) dma(); break;
        case 0x2890: case 0x2894: case 0x2898: e.timer[(o - 0x2890) / 4] = (v & 0xFF) << 8; break;
        case 0x289C: ver_arm(); break;
        case 0x28A0: if (v & 0x20) e.scipd |= 0x20, ver_arm(); break;
        case 0x28A4: e.scipd &= ~v; ver_arm(); break;
        case 0x28B8: if (v & 0x20) e.mcipd |= 0x20; break;
        case 0x28BC: e.mcipd &= ~v; break;
        case 0x2C00: e.armreset = v & 1; break;
        case 0x2D04: if (v & 1) e.fiq = 0, ver_arm(); break;
    }
}
// Do chip para a memória dele e de volta: imediato.
void Aica::dma() {
    uint32_t m = (uint32_t)(reg(0x2880) & 0xFE00) << 7 | (reg(0x2884) & 0xFFFC), d = reg(0x2888) & 0x7FFC;
    const bool zero = reg(0x2888) & 0x8000, do_chip = reg(0x288C) & 0x8000;
    const uint32_t n = (reg(0x288C) & 0x7FFC) / 4;
    for (uint32_t k = 0; k < n; k++, m += 4, d += 4) {
        const uint32_t a = m & (kRam - 4);
        if (do_chip) {
            const uint32_t v = zero ? 0 : ler(d);
            ram_[a] = (uint8_t)v, ram_[a + 1] = (uint8_t)(v >> 8), ram_[a + 2] = ram_[a + 3] = 0;
        } else if (d != 0x288C) {
            esc(d, zero ? 0 : (uint32_t)(ram_[a] | ram_[a + 1] << 8));
        }
    }
    e.r[0x288C >> 2] &= 0xFFFE;
    pedir(IrqDma);
}

int32_t Aica::canal(int n) {
    Canal& c = e.c[n];
    const uint32_t r0 = rc(n, 0), sa = (r0 & 0x7F) << 16 | rc(n, 4), lsa = rc(n, 8), tipo = r0 >> 7 & 3;
    const uint32_t lea = rc(n, 0xC) ? rc(n, 0xC) : 0x10000;   // a posição tem 16 bits: 0 é a volta completa
    int32_t s;
    // Som: as duas amostras vizinhas e a fração entre elas.
    const uint32_t p = c.pos >> 12;
    const int32_t fr = (int32_t)(c.pos & 0xFFF);
    if (r0 & 0x400) {
        e.ruido = e.ruido * 1103515245 + 12345;
        s = (int16_t)(e.ruido >> 16);
    } else {
        uint32_t q = p + 1;
        const bool laco = r0 & 0x200;
        if (q >= lea) q = laco ? lsa : p;
        int32_t a, b;
        if (tipo == 0) a = m16((sa & ~1u) + p * 2), b = m16((sa & ~1u) + q * 2);
        else if (tipo == 1) a = (int8_t)m8(sa + p) * 256, b = (int8_t)m8(sa + q) * 256;
        else {
            while (c.adpcm < p + 2 && c.adpcm < 0x10002) {
                if (c.adpcm == lsa) c.ant_laco = c.prox, c.quant_laco = c.quant;
                const uint32_t d = m8(sa + (c.adpcm >> 1)) >> (c.adpcm & 1 ? 4 : 0) & 15;
                int32_t x = c.quant * (int32_t)((d & 7) * 2 + 1) / 8;
                x = std::min(x, 0x7FFF);
                c.ant = c.prox;
                c.prox = clip16(c.prox + (d & 8 ? -x : x));
                c.quant = std::clamp(c.quant * kQuant[d & 7] >> 8, 127, 0x6000);
                c.adpcm++;
            }
            a = c.ant, b = q == p + 1 ? c.prox : c.ant;
        }
        s = (a * (4096 - fr) + b * fr) >> 12;
    }
    // O LFO: altura e volume.
    const uint32_t l = rc(n, 0x1C);
    int32_t at = 0;
    uint32_t passo = c.passo;
    if (l & 0xE7) {
        const uint32_t f = c.lfo >> 24;
        const auto onda = [&](uint32_t w) -> int32_t {   // 0 a 255
            switch (w) {
                case 0: return (int32_t)f;
                case 1: return f < 128 ? 0 : 255;
                case 2: return (int32_t)(f < 128 ? f * 2 : 511 - f * 2);
                default: return (int32_t)(e.ruido >> 24);
            }
        };
        if (l & 7) at = onda(l >> 3 & 3) >> (7 - (l & 7));   // até 24 dB
        if (l & 0xE0) {
            const uint32_t w = l >> 8 & 3;
            int32_t v = w == 0 ? (int8_t)f : w == 1 ? (f < 128 ? 127 : -128) : w == 2 ? (f < 64 ? (int)f * 2 : f < 192 ? 255 - (int)f * 2 : (int)f * 2 - 511) : (int8_t)(e.ruido >> 24);
            passo = (uint32_t)((uint64_t)passo * (uint32_t)plfo_[l >> 5 & 7][std::clamp(v, -128, 127) + 128] >> 12);
        }
        if ((l >> 8 & 3) == 3 || (l >> 3 & 3) == 3) e.ruido = e.ruido * 1103515245 + 12345;
    }
    c.lfo += lfo_[l >> 10 & 31];
    // Anda a posição.
    c.pos += passo;
    uint32_t np = c.pos >> 12;
    if (np >= lsa && (rc(n, 0x14) & 0x4000) && c.fase == Ataque) c.fase = Decai1;
    if (np >= lea) {
        c.fim_laco = 1;
        if (r0 & 0x200) {
            const uint32_t t = lea > lsa ? lea - lsa : 1;
            while (np >= lea) np -= t;
            if (np + t < np) np = lsa;
            c.pos = np << 12 | (c.pos & 0xFFF);
            if (tipo >= 2) {   // volta ao que o ADPCM tinha no começo da repetição (o modo 3 continua de onde está)
                c.adpcm = lsa;
                if (tipo == 2) c.prox = c.ant_laco, c.quant = c.quant_laco;
            }
        } else {
            c.ligado = 0, c.fase = Solta;
        }
    }
    // O filtro passa-baixas.
    const uint32_t r28 = rc(n, 0x28);
    if (!(r28 & 0x20)) {
        const auto alvo = [&](int k) { return (int32_t)(rc(n, 0x2C + 4 * (uint32_t)k) & 0x1FFF); };
        const uint32_t fr1 = rc(n, 0x40), fr2 = rc(n, 0x44);
        const uint32_t taxa[4] = {fr1 >> 8 & 31, fr1 & 31, fr2 >> 8 & 31, fr2 & 31};
        const int32_t v = alvo(c.fase_f + 1), pf = std::max(1, dr_[taxa[c.fase_f] * 2] >> 13);
        if (taxa[c.fase_f]) c.filtro = c.filtro < v ? std::min(c.filtro + pf, v) : std::max(c.filtro - pf, v);
        if (c.filtro == v && c.fase_f < Decai2) c.fase_f++;
        const int32_t f = ((c.filtro & 0xFF) | 0x100) << 4 >> (((c.filtro >> 8) & 31) ^ 31), q = 0xE00 + 0x80 * (int32_t)(r28 & 31);
        const int32_t y = clip16((int32_t)(((int64_t)f * s + (int64_t)(0x2000 - f + q) * c.f1 - (int64_t)q * c.f2) >> 13));
        if (c.filtro < 0x1FF8) c.f2 = c.f1, c.f1 = y, s = y;
        else c.f2 = c.f1, c.f1 = s;
    }
    // A curva de volume.
    switch (c.fase) {
        case Ataque:
            c.eg += c.ar;
            if (c.eg >= kEgMax) { c.eg = kEgMax; if (!(rc(n, 0x14) & 0x4000)) c.fase = Decai1; }
            break;
        case Decai1:
            c.eg = std::max(c.eg - c.d1r, 0);
            if (c.eg >> 21 <= c.dl) c.fase = Decai2;
            break;
        case Decai2: c.eg = std::max(c.eg - c.d2r, 0); break;
        default:
            c.eg -= c.rr;
            if (c.eg <= 0) c.eg = 0, c.ligado = 0, c.fim_laco = 1;
    }
    if (r28 & 0x40) return s;   // VOFF: sem curva nem volume
    if (c.fase == Ataque) s = (int32_t)((int64_t)s * (c.eg >> 16) >> 10);
    else at += 0x3FF - (c.eg >> 16);
    at += (int32_t)(r28 >> 8) << 2;
    return at >= 0x3FF ? 0 : s * vol_[at] >> 15;
}

void Aica::amostra(int16_t cd_e, int16_t cd_d, int16_t* sai) {
    int32_t es = 0, di = 0;
    const bool mono = reg(0x2800) & 0x8000;
    // Volume (3 dB por passo; 0 = mudo) e lado, em atenuação.
    const auto somar = [&](int32_t s, uint32_t r) {
        const uint32_t v = r >> 8 & 15, p = mono ? 0 : r & 31;
        if (!v || !s) return;
        const int32_t base = (int32_t)(15 - v) * 32, lado = (p & 15) == 15 ? 1024 : (int32_t)(p & 15) * 32;
        const int32_t a = base + (p & 16 ? 0 : lado), b = base + (p & 16 ? lado : 0);
        if (a < 1024) es += s * vol_[a] >> 15;
        if (b < 1024) di += s * vol_[b] >> 15;
    };
    for (int n = 0; n < 64; n++) {
        if (!e.c[n].ligado) continue;
        const int32_t s = canal(n);
        const uint32_t m = rc(n, 0x20);
        if (m >> 4 & 15) e.d.mixs[m & 15] += (int32_t)((int64_t)s * 16 * vol_[(15 - (m >> 4 & 15)) * 32] >> 15);
        somar(s, rc(n, 0x24));
    }
    e.d.exts[0] = cd_e, e.d.exts[1] = cd_d;
    if (programa_novo_) preparar_dsp();
    if (passos_) dsp();
    std::memset(e.d.mixs, 0, sizeof e.d.mixs);
    for (uint32_t k = 0; k < 16; k++) somar(e.d.efreg[k], reg(0x2000 + 4 * k));
    somar(cd_e, reg(0x2040)), somar(cd_d, reg(0x2044));
    const uint32_t mv = reg(0x2800) & 15;
    const int32_t g = mv ? vol_[(15 - mv) * 32] : 0;
    es = (int32_t)((int64_t)es * g >> 15), di = (int32_t)((int64_t)di * g >> 15);
    if (reg(0x2800) & 0x100) es >>= 2, di >>= 2;
    sai[0] = (int16_t)clip16(es), sai[1] = (int16_t)clip16(di);
    // Os três contadores e o pedido a cada amostra.
    uint32_t p = IrqAmostra;
    for (uint32_t k = 0; k < 3; k++) {
        e.timer[k] += 256u >> (reg(0x2890 + 4 * k) >> 8 & 7);
        if (e.timer[k] >= 0x10000) e.timer[k] &= 0xFFFF, p |= (uint32_t)IrqTimerA << k;
    }
    pedir(p);
}

void Aica::preparar_dsp() {
    programa_novo_ = false;
    passos_ = 0;
    for (int k = 0; k < 128; k++) {
        const uint16_t* i = &e.r[(0x3400 >> 2) + k * 4];
        if (i[0] | i[1] | i[2] | i[3]) passos_ = k + 1;
        const auto b = [&](int w, int d, int m) { return (uint8_t)(i[w] >> d & m); };
        prog_[k] = {b(0, 9, 127), b(0, 8, 1), b(0, 1, 127), b(1, 15, 1), b(1, 13, 3), b(1, 7, 63), b(1, 6, 1), b(1, 1, 31), b(2, 15, 1), b(2, 14, 1), b(2, 13, 1), b(2, 12, 1),
                    b(2, 8, 15), b(2, 7, 1), b(2, 6, 1), b(2, 4, 3), b(2, 3, 1), b(2, 2, 1), b(2, 1, 1), b(2, 0, 1), b(3, 15, 1), b(3, 9, 63), b(3, 8, 1), b(3, 7, 1)};
    }
    if (!passos_) std::memset(e.d.efreg, 0, sizeof e.d.efreg);
}
void Aica::dsp() {
    const auto s24 = [](int32_t v) { return (int32_t)((uint32_t)v << 8) >> 8; };
    const uint32_t rbl = 0x2000u << (reg(0x2804) >> 13 & 3), rbp = (reg(0x2804) & 0xFFFu) << 10;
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
        int32_t y = i.ysel == 0 ? frc : i.ysel == 1 ? (int16_t)reg(0x3000 + 4 * (uint32_t)k) >> 3 : i.ysel == 2 ? yreg >> 11 & 0x1FFF : yreg >> 4 & 0xFFF;
        if (i.yrl) yreg = ent;
        const int32_t a2 = (int32_t)((uint32_t)acc << 1);
        const int32_t sh = i.shift == 0 ? std::clamp(acc, -0x800000, 0x7FFFFF) : i.shift == 1 ? std::clamp(a2, -0x800000, 0x7FFFFF) : i.shift == 2 ? s24(a2) : s24(acc);
        y = (int32_t)((uint32_t)y << 19) >> 19;
        acc = (int32_t)((int64_t)x * y >> 12) + b;
        if (i.twt) d.temp[(i.twa + d.dec) & 127] = sh;
        if (i.frcl) frc = i.shift == 3 ? sh & 0xFFF : sh >> 11 & 0x1FFF;
        if (i.mrd || i.mwt) {
            uint32_t a = reg(0x3200 + 4 * (uint32_t)i.masa);
            if (!i.table) a += d.dec;
            if (i.adreb) a += adrs & 0xFFF;
            if (i.nxadr) a++;
            a = ((a & (i.table ? 0xFFFF : rbl - 1)) + rbp) * 2 & (kRam - 2);
            if (k & 1) {   // a memória só atende nos passos ímpares
                if (i.mrd) memval = i.nofl ? m16(a) * 256 : abrir((uint16_t)m16(a));
                if (i.mwt) { const uint16_t v = i.nofl ? (uint16_t)(sh >> 8) : fechar(sh); ram_[a] = (uint8_t)v, ram_[a + 1] = (uint8_t)(v >> 8); }
            }
        }
        if (i.adrl) adrs = i.shift == 3 ? (uint32_t)(sh >> 12) & 0xFFF : (uint32_t)(ent >> 16);
        if (i.ewt) d.efreg[i.ewa] = (int16_t)(d.efreg[i.ewa] + (sh >> 8));
    }
    d.dec--;
}

}  // namespace rhemu::dc
