#include "sh.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../jit/fp_host.hpp"

namespace rhemu::sh {
using jit::Contexto;

namespace {
uint32_t bits(float f) {
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return std::isnan(f) ? jit::kNanPadrao : v;
}
double par(const uint32_t* r, uint32_t n) {
    const uint64_t v = (uint64_t)r[FR + (n & 14)] << 32 | r[FR + (n | 1)];
    double d;
    std::memcpy(&d, &v, 8);
    return d;
}
void por_par(uint32_t* r, uint32_t n, double d) {
    uint64_t v;
    std::memcpy(&v, &d, 8);
    if (std::isnan(d)) v = 0x7FF8000000000000ull;
    r[FR + (n & 14)] = (uint32_t)(v >> 32), r[FR + (n | 1)] = (uint32_t)v;
}
uint32_t aj_fpscr(Contexto* c, uint32_t v, uint32_t) { return por_fpscr(*c, v), 0; }
uint32_t aj_frchg(Contexto* c, uint32_t, uint32_t) {
    std::swap_ranges(c->regs + FR, c->regs + FR + 16, c->regs + XF);
    c->regs[FPSCR] ^= kFpFR;
    return 0;
}
uint32_t aj_macl(Contexto* c, uint32_t a, uint32_t b) {
    uint32_t* r = c->regs;
    const int64_t p = (int64_t)(int32_t)a * (int32_t)b, m = (int64_t)((uint64_t)r[MACH] << 32 | r[MACL]);
    int64_t s;
    if (r[SR] & kSrS) {  // satura em 48 bits
        const int64_t m48 = (int64_t)((uint64_t)m << 16) >> 16, lim = (int64_t)1 << 47;
        s = std::clamp(m48 + p, -lim, lim - 1);
    } else {
        s = (int64_t)((uint64_t)m + (uint64_t)p);
    }
    r[MACH] = (uint32_t)((uint64_t)s >> 32), r[MACL] = (uint32_t)s;
    return 0;
}
uint32_t aj_macw(Contexto* c, uint32_t a, uint32_t b) {
    uint32_t* r = c->regs;
    const int64_t p = (int64_t)(int16_t)a * (int16_t)b;
    if (r[SR] & kSrS) {  // satura em 32 bits; MACH guarda que estourou
        const int64_t s = (int64_t)(int32_t)r[MACL] + p;
        if (s > INT32_MAX) r[MACL] = 0x7FFFFFFF, r[MACH] |= 1;
        else if (s < INT32_MIN) r[MACL] = 0x80000000u, r[MACH] |= 1;
        else r[MACL] = (uint32_t)s;
    } else {
        const uint64_t s = ((uint64_t)r[MACH] << 32 | r[MACL]) + (uint64_t)p;
        r[MACH] = (uint32_t)(s >> 32), r[MACL] = (uint32_t)s;
    }
    return 0;
}
// Contas com PR = 1 (pares de registradores como double). É raro nos jogos.
uint32_t aj_dobro(Contexto* c, uint32_t i, uint32_t) {
    uint32_t* r = c->regs;
    const uint32_t n = i >> 8 & 15, m = i >> 4 & 15;
    volatile double x = par(r, n);
    const double y = par(r, m);
    switch (i & 15) {
        case 0: x = x + y, por_par(r, n, x); break;
        case 1: x = x - y, por_par(r, n, x); break;
        case 2: x = x * y, por_par(r, n, x); break;
        case 3: x = x / y, por_par(r, n, x); break;
        case 4: r[T] = x == y; break;
        case 5: r[T] = x > y; break;
        case 13:
            switch (m) {
                case 2: x = (double)(int32_t)r[FPUL], por_par(r, n, x); break;
                case 3: r[FPUL] = x != x || x <= -2147483648.0 ? 0x80000000u : x >= 2147483647.0 ? 0x7FFFFFFFu : (uint32_t)(int32_t)x; break;
                case 6: x = std::sqrt((double)x), por_par(r, n, x); break;
                case 10: { float f; std::memcpy(&f, &r[FPUL], 4); por_par(r, n, f); break; }
                case 11: { volatile float f = (float)x; r[FPUL] = bits(f); break; }
                default: break;
            }
            break;
        default: break;
    }
    return 0;
}
uint32_t aj_fsca(Contexto* c, uint32_t n, uint32_t) {
    const uint64_t modo = jit::fp_guardar();
    jit::fp_aplicar(jit::FpPerto);
    const uint32_t a = c->regs[FPUL] & 0xFFFF;
    const double x = (double)a * (6.283185307179586476925 / 65536);
    // Nos quartos de volta o chip dá valores exatos.
    const float s = (a & 0x7FFF) == 0 ? 0.f : (float)std::sin(x), k = (a & 0x7FFF) == 0x4000 ? 0.f : (float)std::cos(x);
    c->regs[FR + (n & 14)] = bits(s), c->regs[FR + (n | 1)] = bits(k);
    jit::fp_repor(modo);
    return 0;
}
uint32_t aj_ilegal(Contexto* c, uint32_t i, uint32_t pc) {
    if (const Ganchos* g = static_cast<const Ganchos*>(c->usuario); g && g->parada) g->parada(g->dono, i, pc & ~kPcModo);
    return 0;
}
uint32_t aj_pc_errado(Contexto* c, uint32_t pc, uint32_t) {
    if (const Ganchos* g = static_cast<const Ganchos*>(c->usuario); g && g->pc_errado) g->pc_errado(g->dono, pc);
    c->regs[jit::kRegCodigoEscrito] |= kFaltou;
    return 0;
}
uint32_t aj_dormir(Contexto* c, uint32_t, uint32_t) {
    c->regs[DORME] = 1;
    if (const Ganchos* g = static_cast<const Ganchos*>(c->usuario); g && g->dormiu) g->dormiu(g->dono);
    return 0;
}
uint32_t aj_trapa4(Contexto* c, uint32_t cod, uint32_t pc) {
    if (const Ganchos* g = static_cast<const Ganchos*>(c->usuario); g && g->trapa) g->trapa(g->dono, cod);
    c->pc = pc + 2;
    excecao_sh4(*c, 0x100);
    return c->pc & ~kPcModo;
}
template <Modelo K> uint32_t aj_sr(Contexto* c, uint32_t v, uint32_t) {
    por_sr(*c, v, K);
    if (const Ganchos* g = static_cast<const Ganchos*>(c->usuario); g && g->mudou_sr) g->mudou_sr(g->dono);
    return 0;
}
uint32_t nada(Contexto*, uint32_t, uint32_t) { return 0; }
}  // namespace

void por_sr(Contexto& c, uint32_t v, Modelo k) {
    uint32_t* r = c.regs;
    if (k == Modelo::Sh4) {
        // O banco 1 só vale no modo privilegiado.
        const auto banco = [](uint32_t s) { return (s & kSrMD) && (s & kSrRB); };
        if (banco(r[SR]) != banco(v)) std::swap_ranges(r, r + 8, r + RB);
        v &= v & kSrMD ? 0x700083F3 : 0x500083F3;
    } else {
        v &= 0x3F3;
    }
    r[T] = v & 1, r[Q] = v >> 8 & 1, r[M] = v >> 9 & 1;
    r[SR] = v & ~0x301u;
}
void por_fpscr(Contexto& c, uint32_t v) {
    uint32_t* r = c.regs;
    v &= 0x003FFFFF;
    if ((r[FPSCR] ^ v) & kFpFR) std::swap_ranges(r + FR, r + FR + 16, r + XF);
    r[FPSCR] = v;
    c.fp_modo = modo_fp(v);
}
void excecao_sh4(Contexto& c, uint32_t desloc) {
    uint32_t* r = c.regs;
    r[SPC] = pc_real(c), r[SSR] = sr_de(r), r[SGR] = r[15];
    por_sr(c, r[SSR] | kSrMD | kSrRB | kSrBL, Modelo::Sh4);
    c.pc = ((r[VBR] + desloc) & ~kPcModo) | modo_pc(r[FPSCR]);
    r[DORME] = 0;
}
void reiniciar(Contexto& c, uint32_t pc, Modelo k) {
    std::memset(c.regs, 0, sizeof c.regs);
    c.regs[SR] = k == Modelo::Sh4 ? 0x700000F0 : 0xF0;
    c.pc = pc;
    if (k == Modelo::Sh4) c.regs[FPSCR] = 0x00040001;
    c.fp_modo = modo_fp(c.regs[FPSCR]);
}
template <Modelo K> void instalar_ajudas(Contexto& c) {
    c.ajudas[AjSr] = aj_sr<K>, c.ajudas[AjFpscr] = aj_fpscr, c.ajudas[AjFrchg] = aj_frchg;
    c.ajudas[AjMacL] = aj_macl, c.ajudas[AjMacW] = aj_macw, c.ajudas[AjDobro] = aj_dobro, c.ajudas[AjFsca] = aj_fsca;
    c.ajudas[AjTrapa] = K == Modelo::Sh4 ? aj_trapa4 : nada;
    c.ajudas[AjIlegal] = aj_ilegal, c.ajudas[AjDormir] = aj_dormir, c.ajudas[AjPcErrado] = aj_pc_errado;
}
template void instalar_ajudas<Modelo::Sh2>(Contexto&);
template void instalar_ajudas<Modelo::Sh4>(Contexto&);

}  // namespace rhemu::sh
