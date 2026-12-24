// license:BSD-3-Clause
// copyright-holders:Angelo Salese, Mariusz Wojcieszek
// RH-Emu — o DSP do SCU. Ver scu_dsp.hpp.
#include "scu_dsp.hpp"

namespace rhemu::sat {
namespace {
constexpr uint64_t k48 = 0xFFFFFFFFFFFFull;
uint64_t estende(uint32_t v) { return (uint64_t)(int64_t)(int32_t)v & k48; }
int32_t sinal(uint32_t v, int bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }
}  // namespace

uint32_t ScuDsp::ler_ctrl() {
    const uint32_t v = (e.pc & 255) | (uint32_t)e.ligado << 16 | (uint32_t)e.fim << 18 | (uint32_t)e.v << 19 | (uint32_t)e.c << 20 | (uint32_t)e.z << 21 | (uint32_t)e.s << 22 | (uint32_t)(e.t0 != 0) << 23;
    e.v = e.fim = 0;
    return v;
}
void ScuDsp::esc_ctrl(uint32_t v) {
    if (v & 1u << 25) e.pausa = 1;
    if (v & 1u << 26) e.pausa = 0;
    if ((v & 0x8000) && !e.ligado) e.pc = v & 255, e.depois = 0;
    if (!e.ligado && (v & 1u << 17) && !(v & 1u << 16)) passo();
    e.ligado = v >> 16 & 1;
}
bool ScuDsp::condicao(uint32_t c) const {
    if (!(c & 0x40)) return true;
    const bool r = ((c & 1) && e.z) || ((c & 2) && e.s) || ((c & 4) && e.c) || ((c & 8) && e.t0);
    return r == (c >> 5 & 1);
}
void ScuDsp::por(uint32_t d, uint32_t v) {
    switch (d) {
        case 0: case 1: case 2: case 3: e.ram[d][e.ct[d]] = v, e.ct[d] = (e.ct[d] + 1) & 63; break;
        case 4: e.rx = (int32_t)v; break;
        case 5: e.p = estende(v); break;
        case 6: e.ra0 = v & 0x1FFFFFF; break;
        case 7: e.wa0 = v & 0x1FFFFFF; break;
        case 10: e.lop = v & 0xFFF; break;
        case 11: e.top = v & 255; break;
        case 12: case 13: case 14: case 15: e.ct[d - 12] = v & 63; break;
        default: break;
    }
}

void ScuDsp::conta(uint32_t i) {
    const uint32_t a = (uint32_t)e.a, p = (uint32_t)e.p;
    const auto fecha = [&](uint32_t r, bool c) { e.alu = (e.a & 0xFFFF00000000ull) | r, e.z = !r, e.s = r >> 31, e.c = c; };
    e.alu = e.a;
    switch (i >> 26 & 15) {
        case 1: fecha(a & p, false); break;
        case 2: fecha(a | p, false); break;
        case 3: fecha(a ^ p, false); break;
        case 4: { const uint32_t r = a + p; fecha(r, r < a); e.v |= ((r ^ a) & (r ^ p)) >> 31; break; }
        case 5: { const uint32_t r = a - p; fecha(r, a < p); e.v |= ((a ^ p) & (a ^ r)) >> 31; break; }
        case 6: {
            const uint64_t r = e.a + e.p;
            e.alu = r & k48, e.z = !e.alu, e.s = r >> 47 & 1, e.c = r >> 48 & 1, e.v |= ((r ^ e.a) & (r ^ e.p)) >> 47 & 1;
            break;
        }
        case 8: fecha((uint32_t)((int32_t)a >> 1), a & 1); break;
        case 9: fecha(a >> 1 | a << 31, a & 1); break;
        case 10: fecha(a << 1, a >> 31); break;
        case 11: fecha(a << 1 | a >> 31, a >> 31); break;
        case 15: fecha(a << 8 | a >> 24, a >> 24 & 1); break;
        default: break;
    }
    const uint64_t alu = e.alu, mul = (uint64_t)((int64_t)e.rx * e.ry) & k48;
    uint32_t anda = 0;
    const auto fonte = [&](uint32_t s) { if (s & 4) anda |= 1u << (s & 3); return e.ram[s & 3][e.ct[s & 3]]; };
    const uint32_t x = i >> 20 & 7, y = i >> 14 & 7;
    // As leituras das três vias veem a memória de antes da instrução.
    uint32_t vx = 0, vy = 0, vd = 0;
    const bool usa_x = (i & 1u << 25) || (i >> 23 & 3) == 3, usa_y = (i & 1u << 19) || (i >> 17 & 3) == 3;
    if (usa_x) vx = fonte(x);
    if (usa_y) vy = fonte(y);
    const uint32_t modo = i >> 12 & 3, s = i & 15, d = i >> 8 & 15;
    if (modo == 1) vd = (uint32_t)sinal(i, 8);
    else if (modo == 3) vd = s < 8 ? fonte(s) : s == 9 ? (uint32_t)alu : s == 10 ? (uint32_t)(alu >> 16) : ~0u;
    if (i & 1u << 25) e.rx = (int32_t)vx;
    if ((i >> 23 & 3) == 2) e.p = mul;
    else if ((i >> 23 & 3) == 3) e.p = estende(vx);
    if (i & 1u << 19) e.ry = (int32_t)vy;
    if ((i >> 17 & 3) == 1) e.a = 0;
    else if ((i >> 17 & 3) == 2) e.a = alu;
    else if ((i >> 17 & 3) == 3) e.a = estende(vy);
    if (modo & 1) {
        if (d < 4) { e.ram[d][e.ct[d]] = vd; anda |= 1u << d; }
        else if (d >= 12) { anda &= ~(1u << (d - 12)); por(d, vd); }
        else por(d, vd);
    }
    for (int k = 0; k < 4; k++) if (anda >> k & 1) e.ct[k] = (e.ct[k] + 1) & 63;
}

void ScuDsp::dma(uint32_t i) {
    const uint32_t modo = i >> 15 & 7, m = i >> 8 & 7;
    uint32_t n = i & 255;
    if (i & 0x2000) {
        const uint32_t r = i & 3;
        n = e.ram[r][e.ct[r]] & 255;
        if (i & 4) e.ct[r] = (e.ct[r] + 1) & 63;
    }
    if (!n) n = 256;
    const bool sai = i & 0x1000, fica = i & 0x4000;
    uint32_t a = ((sai ? e.wa0 : e.ra0) << 2) & 0x07FFFFFF;
    const bool b = a >= 0x05A00000 && a < 0x05FF0000, c = a >= 0x06000000;
    if (sai) {
        const uint32_t soma = (1u << modo) & ~1u;
        for (uint32_t k = 0; k < n; k++) {
            uint32_t v = ~0u;
            if (m < 4) v = e.ram[m][e.ct[m]], e.ct[m] = (e.ct[m] + 1) & 63;
            if (b) esc(dono, a, v >> 16, 16), a += soma, esc(dono, a, v & 0xFFFF, 16), a += soma;
            else esc(dono, a & ~3u, v, 32), a += soma;
        }
        if (!fica) e.wa0 = (a + 2) >> 2;
    } else {
        const uint32_t soma = b ? 4 : modo & 2 ? 4 : 0;
        for (uint32_t k = 0; k < n; k++, a += soma) {
            const uint32_t v = c || !b ? ler(dono, a & ~3u, 32) : ler(dono, a, 16) << 16 | ler(dono, a + 2, 16);
            if (m < 4) e.ram[m][e.ct[m]] = v, e.ct[m] = (e.ct[m] + 1) & 63;
            else if (m == 4) e.prog[(e.pc + k) & 255] = v;   // programa novo, a partir de onde está
        }
        if (!fica) e.ra0 = (a + 2) >> 2;
    }
    e.t0 = n + 2;
}

void ScuDsp::passo() {
    uint32_t i;
    if (e.depois) i = e.prog[e.depois - 1], e.depois = 0;
    else i = e.prog[e.pc], e.pc = (e.pc + 1) & 255;
    if (e.t0) e.t0--;
    const auto salta = [&](uint32_t para) { e.depois = e.pc + 1, e.pc = para & 255; };
    switch (i >> 30) {
        case 0: conta(i); break;
        case 2: {
            const uint32_t d = i >> 26 & 15;
            if (!condicao(i >> 19 & 0x7F & (i & 1u << 25 ? 0x7F : 0))) break;
            const uint32_t v = (uint32_t)(i & 1u << 25 ? sinal(i, 19) : sinal(i, 25));
            if (d == 12) e.top = e.pc, salta(v);
            else if (d < 11) por(d, v);
            break;
        }
        case 3:
            switch (i >> 28 & 3) {
                case 0:
                    if (e.t0) {   // outra DMA ainda anda: espera
                        e.pc = (e.pc + 255) & 255;
                        break;
                    }
                    dma(i);
                    break;
                case 1: if (condicao(i >> 19 & 0x7F)) salta(i); break;
                case 2:
                    if (i >> 27 & 1) {   // LPS: repete a próxima instrução
                        if (e.lop) e.lop--, salta(e.pc - 1);
                    } else if (e.lop) e.lop--, salta(e.top);
                    break;
                default:
                    e.ligado = 0;
                    if (i >> 27 & 1) e.fim = 1, irq(dono);
                    break;
            }
            break;
        default: break;
    }
}
void ScuDsp::andar(uint32_t n) {
    if (e.pausa) return;
    for (; n && e.ligado; n--) passo();
    e.t0 = e.t0 > n ? e.t0 - n : 0;
}

}  // namespace rhemu::sat
