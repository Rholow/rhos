#include "novas.hpp"

#include <bit>
#include <cmath>
#include <cstring>

#include "../jit/fp_host.hpp"

namespace rhemu::arm {
using jit::Contexto;

Nova decodificar(uint32_t i, Variante v) {
    if (v == Variante::V4T) return Nova::Nenhuma;
    const bool v6 = v == Variante::V6K;
    const uint32_t cp = i >> 8 & 15, h = i >> 20 & 255, op2 = i >> 4 & 15;
    if (i >> 28 == 15) {
        if ((i & 0x0E000000) == 0x0A000000) return Nova::BlxImm;
        if ((i & 0x0D70F000) == 0x0550F000) return Nova::Nada;  // PLD
        if (v6 && (i & 0x0FF10020) == 0x01000000) return Nova::Cps;
        if (v6 && (i & 0x0FFFFDFF) == 0x01010000) return Nova::Nada;  // SETEND
        if (v6) return Nova::SoRef;                              // SRS, RFE, CLREX
        return Nova::Indefinida;
    }
    if ((i & 0x0FFFFFF0) == 0x012FFF30) return Nova::BlxReg;
    if ((i & 0x0FFF0FF0) == 0x016F0F10) return Nova::Midia;       // CLZ
    if ((i & 0x0F900FF0) == 0x01000050) return Nova::Midia;       // QADD...
    if ((i & 0x0FF000F0) == 0x01200070) return Nova::Indefinida;  // BKPT
    if ((i & 0x0F900090) == 0x01000080) return h == 0x16 || h == 0x10 ? Nova::MulMeia : Nova::Midia;
    if ((i & 0x0E1000F0) == 0x000000D0) return Nova::LdrD;
    if ((i & 0x0E1000F0) == 0x000000F0) return Nova::StrD;
    if (v6 && (i & 0x0FF000F0) == 0x00400090) return Nova::Midia;  // UMAAL
    if (v6 && (i & 0x0F800FF0) == 0x01800F90) return Nova::SoRef;  // LDREX, STREX
    if (v6 && (i & 0x0FFFFF00) == 0x0320F000) return Nova::Nada;   // NOP, YIELD, WFE...
    if ((i & 0x0F000000) == 0x0F000000) return v6 ? Nova::Swi : Nova::Nenhuma;
    if (v6 && (i & 0x0E000010) == 0x06000010) {
        if (h == 0x68 || (h >= 0x6A && h <= 0x6C) || h == 0x6E || h == 0x6F) {
            if (op2 == 7) return Nova::Estende;
            if (h == 0x6B && op2 == 3) return Nova::Rev;
            if (h == 0x6B && op2 == 11) return Nova::Rev16;
            if (h == 0x6F && op2 == 11) return Nova::Revsh;
            if ((op2 & 3) == 1 && h != 0x6C) return Nova::Midia;
            return op2 == 3 || (op2 == 11 && h == 0x68) ? Nova::Midia : Nova::Indefinida;
        }
        if (h > 0x60 && h < 0x68 && h != 0x64) return op2 < 8 || op2 == 9 || op2 == 15 ? Nova::Midia : Nova::Indefinida;
        if ((h == 0x70 || h == 0x74) && op2 < 8) return Nova::Midia;
        if (h == 0x75 && (op2 < 4 || op2 >= 12)) return op2 < 4 && (i >> 12 & 15) == 15 && !(i & 0x20) ? Nova::SmMul : Nova::Midia;
        if (h == 0x78 && op2 == 1) return Nova::Midia;
        return Nova::Indefinida;
    }
    if ((i & 0x0C000000) != 0x0C000000) return Nova::Nenhuma;
    if (v6 && (cp == 10 || cp == 11)) {
        if ((i & 0x0F000010) == 0x0E000000) return Nova::VfpConta;
        if ((i & 0x0F000010) == 0x0E000010) return Nova::VfpReg;
        if ((i & 0x0FE00000) == 0x0C400000) return Nova::VfpDois;
        return (i & 0x01200000) == 0x01000000 ? Nova::VfpMemUm : Nova::VfpMemVarios;
    }
    return (i & 0x0F000010) == 0x0E000010 ? Nova::Cop : Nova::Indefinida;
}

NovaT decodificar_thumb(uint32_t i, Variante v) {
    if (v == Variante::V4T) return NovaT::Nenhuma;
    if ((i & 0xF801) == 0xE800) return NovaT::BlxSufixo;
    if ((i & 0xFF87) == 0x4780) return NovaT::BlxReg;
    if (v != Variante::V6K) return NovaT::Nenhuma;
    if ((i & 0xFF00) == 0xB200) return NovaT::Estende;
    if ((i & 0xFFC0) == 0xBA00) return NovaT::Rev;
    if ((i & 0xFFC0) == 0xBA40) return NovaT::Rev16;
    if ((i & 0xFFC0) == 0xBAC0) return NovaT::Revsh;
    if ((i & 0xFFE8) == 0xB660) return NovaT::Cps;
    if ((i & 0xFFF7) == 0xB650) return NovaT::Nada;
    if ((i & 0xFF00) == 0xDF00) return NovaT::Swi;
    return NovaT::Nenhuma;
}

namespace {
int32_t meia(uint32_t v, uint32_t alta) { return (int16_t)(alta ? v >> 16 : v); }
int32_t satura(int64_t v, uint32_t bits, uint32_t& q) {  // com sinal
    const int64_t lim = (int64_t)1 << (bits - 1);
    if (v >= lim) return q = Q_BIT, (int32_t)(lim - 1);
    if (v < -lim) return q = Q_BIT, (int32_t)-lim;
    return (int32_t)v;
}
uint32_t satura_u(int64_t v, uint32_t bits, uint32_t& q) {
    const int64_t lim = ((int64_t)1 << bits) - 1;
    if (v < 0) return q = Q_BIT, 0;
    if (v > lim) return q = Q_BIT, (uint32_t)lim;
    return (uint32_t)v;
}

// SADD16 ... UHSUB8. `p`: 1 S, 2 Q, 3 SH, 5 U, 6 UQ, 7 UH.
uint32_t paralela(Contexto& c, uint32_t p, uint32_t op, uint32_t a, uint32_t b) {
    const bool sinal = p < 4;
    const uint32_t larg = op >= 8 ? 8 : 16, mask = (1u << larg) - 1;
    uint32_t r = 0, ge = 0, q = 0;
    for (uint32_t k = 0; k < 32 / larg; k++) {
        const bool cruza = op == 3 || op == 5;
        const uint32_t x = a >> (k * larg) & mask, y = b >> ((cruza ? 1 - k : k) * larg) & mask;
        const bool sub = op == 7 || op == 15 || (op == 3 && k == 0) || (op == 5 && k == 1);
        const int32_t xs = sinal ? (larg == 8 ? (int32_t)(int8_t)x : (int32_t)(int16_t)x) : (int32_t)x;
        const int32_t ys = sinal ? (larg == 8 ? (int32_t)(int8_t)y : (int32_t)(int16_t)y) : (int32_t)y;
        int32_t v = sub ? xs - ys : xs + ys;
        const bool g = sinal || sub ? v >= 0 : v > (int32_t)mask;
        if (g) ge |= (larg == 8 ? 1u : 3u) << (k * larg / 8);
        if ((p & 3) == 2) v = sinal ? satura(v, larg, q) : (int32_t)satura_u(v, larg, q);
        if ((p & 3) == 3) v >>= 1;
        r |= ((uint32_t)v & mask) << (k * larg);
    }
    if ((p & 3) == 1) c.regs[CTRL] = (c.regs[CTRL] & ~0xF0000u) | ge << 16;
    return r;
}

double par(const uint32_t* r, uint32_t k) {
    const uint64_t v = (uint64_t)r[k + 1] << 32 | r[k];
    double d;
    std::memcpy(&d, &v, 8);
    return d;
}
void por_par(uint32_t* r, uint32_t k, double d) {
    uint64_t v;
    std::memcpy(&v, &d, 8);
    if (std::isnan(d)) v = 0x7FF8000000000000ull;
    r[k] = (uint32_t)v, r[k + 1] = (uint32_t)(v >> 32);
}
float simples(uint32_t v) { float f; std::memcpy(&f, &v, 4); return f; }
uint32_t bits(float f) {
    if (std::isnan(f)) return jit::kNanPadrao;
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}
// Para inteiro, saturando; NaN dá 0.
uint32_t inteiro(double x, bool sinal, uint32_t modo) {
    if (x != x) return 0;
    double f = std::floor(x);
    const double d = x - f;
    switch (modo & 3) {
        case 0: if (d > 0.5 || (d == 0.5 && std::fmod(f, 2) != 0)) f += 1; break;
        case 1: if (x < 0 && d != 0) f += 1; break;
        case 2: if (d != 0) f += 1; break;
        default: break;
    }
    if (sinal) return f >= 2147483647.0 ? 0x7FFFFFFFu : f <= -2147483648.0 ? 0x80000000u : (uint32_t)(int32_t)f;
    return f >= 4294967295.0 ? 0xFFFFFFFFu : f <= 0 ? 0 : (uint32_t)f;
}
uint32_t aj_midia(Contexto* c, uint32_t i, uint32_t) { return midia(*c, i), 0; }
uint32_t aj_vfp(Contexto* c, uint32_t i, uint32_t) { return vfp(*c, i), 0; }
uint32_t aj_fpscr(Contexto* c, uint32_t v, uint32_t) { return por_fpscr(*c, v), 0; }
uint32_t aj_cop_ler(Contexto* c, uint32_t i, uint32_t) {
    const Ganchos* g = static_cast<const Ganchos*>(c->usuario);
    return g && g->ler ? g->ler(g->dono, i) : 0;
}
uint32_t aj_cop_esc(Contexto* c, uint32_t i, uint32_t v) {
    if (const Ganchos* g = static_cast<const Ganchos*>(c->usuario); g && g->esc) g->esc(g->dono, i, v);
    return 0;
}
}  // namespace

void midia(Contexto& c, uint32_t i) {
    uint32_t* r = c.regs;
    const uint32_t A = i >> 16 & 15, D = i >> 12 & 15, S = i >> 8 & 15, M = i & 15, h = i >> 20 & 255, op2 = i >> 4 & 15;
    uint32_t q = 0;
    const uint32_t rm = r[M], rs = r[S];
    const auto soma_q = [&](int64_t v) { if (v != (int32_t)v) q = Q_BIT; return (uint32_t)v; };
    if (h == 0x04) {  // UMAAL
        const uint64_t v = (uint64_t)rm * rs + r[A] + r[D];
        r[D] = (uint32_t)v, r[A] = (uint32_t)(v >> 32);
    } else if (h == 0x16 && op2 == 1) {
        r[D] = (uint32_t)std::countl_zero(rm);
    } else if (h < 0x20 && op2 == 5) {
        const int32_t n = (int32_t)r[A], b = h & 4 ? satura((int64_t)n * 2, 32, q) : n;
        r[D] = (uint32_t)satura(h & 2 ? (int64_t)(int32_t)rm - b : (int64_t)(int32_t)rm + b, 32, q);
    } else if (h < 0x20) {
        const int32_t y = meia(rs, i & 0x40);
        const int64_t p = (int64_t)meia(rm, i & 0x20) * y, w = (int64_t)(int32_t)rm * y >> 16;
        if (h == 0x10) r[A] = soma_q(p + (int32_t)r[D]);
        else if (h == 0x12) r[A] = i & 0x20 ? (uint32_t)w : soma_q(w + (int32_t)r[D]);
        else if (h == 0x16) r[A] = (uint32_t)p;
        else {
            const uint64_t v = ((uint64_t)r[A] << 32 | r[D]) + (uint64_t)p;
            r[D] = (uint32_t)v, r[A] = (uint32_t)(v >> 32);
        }
    } else if (h < 0x68) {
        r[D] = paralela(c, h & 7, op2, r[A], rm);
    } else if (h < 0x70) {
        const uint32_t n = i >> 7 & 31;
        if (h == 0x68 && op2 == 11) {
            const uint32_t ge = r[CTRL] >> 16;
            uint32_t m = 0;
            for (int k = 0; k < 4; k++) if (ge >> k & 1) m |= 0xFFu << (8 * k);
            r[D] = (r[A] & m) | (rm & ~m);
        } else if (h == 0x68) {
            if (i & 0x40) r[D] = (r[A] & 0xFFFF0000u) | ((uint32_t)((int32_t)rm >> (n ? n : 31)) & 0xFFFF);
            else r[D] = (r[A] & 0xFFFF) | ((rm << n) & 0xFFFF0000u);
        } else if ((op2 & 3) == 1) {
            const int32_t v = i & 0x40 ? (int32_t)rm >> (n ? n : 31) : (int32_t)(rm << n);
            const uint32_t b = i >> 16 & 31;
            r[D] = h & 4 ? satura_u(v, b, q) : (uint32_t)satura(v, b + 1, q);
        } else {
            const uint32_t b = i >> 16 & 15;
            const auto um = [&](uint32_t alta) { return (h & 4 ? satura_u(meia(rm, alta), b, q) : (uint32_t)satura(meia(rm, alta), b + 1, q)) & 0xFFFF; };
            const uint32_t lo = um(0), hi = um(1);
            r[D] = hi << 16 | lo;
        }
    } else if (h == 0x78) {
        uint32_t v = D == 15 ? 0 : r[D];
        for (int k = 0; k < 32; k += 8) v += (uint32_t)std::abs((int32_t)(rm >> k & 255) - (int32_t)(rs >> k & 255));
        r[A] = v;
    } else if (h == 0x75) {
        const uint64_t p = (uint64_t)((int64_t)(int32_t)rm * (int32_t)rs), a = D == 15 ? 0 : (uint64_t)r[D] << 32;
        r[A] = (uint32_t)(((op2 & 8 ? a - p : a + p) + (i & 0x20 ? 0x80000000u : 0)) >> 32);
    } else {
        const uint32_t y = i & 0x20 ? rs >> 16 | rs << 16 : rs;
        const int64_t p1 = (int64_t)meia(rm, 0) * meia(y, 0), p2 = (int64_t)meia(rm, 1) * meia(y, 1), p = i & 0x40 ? p1 - p2 : p1 + p2;
        if (h == 0x74) {
            const uint64_t v = ((uint64_t)r[A] << 32 | r[D]) + (uint64_t)p;
            r[D] = (uint32_t)v, r[A] = (uint32_t)(v >> 32);
        } else r[A] = soma_q(p + (D == 15 ? 0 : (int32_t)r[D]));
    }
    r[CTRL] |= q;
}

void por_fpscr(Contexto& c, uint32_t v) {
    c.regs[FPSCR] = v & 0xF7F79F9F;
    c.fp_modo = modo_fp(v);
}

void vfp(Contexto& c, uint32_t i) {
    uint32_t* r = c.regs;
    const bool dup = i >> 8 & 1;
    const uint32_t op = (i >> 20 & 8) | (i >> 19 & 6) | (i >> 6 & 1);  // p, q r, s
    const uint32_t D = dup ? vd(i, 12) : vs(i, 12, 22), N = dup ? vd(i, 16) : vs(i, 16, 7), M = dup ? vd(i, 0) : vs(i, 0, 5);
    const auto L = [&](uint32_t k) { return dup ? par(r, k) : (double)simples(r[k]); };
    const auto E = [&](double v) { if (dup) por_par(r, D, v); else r[D] = bits((float)v); };
    if (op < 9) {
        if (dup) {
            volatile double x = par(r, N);
            const double y = par(r, M), d = par(r, D);
            switch (op) {
                case 0: x = x * y; x = d + x; break;
                case 1: x = x * y; x = d - x; break;
                case 2: x = x * y; x = x - d; break;
                case 3: x = x * y; x = -d - x; break;
                case 4: x = x * y; break;
                case 5: x = x * y; break;
                case 6: x = x + y; break;
                case 7: x = x - y; break;
                default: x = x / y;
            }
            E(x);
            if (op == 5) r[D + 1] ^= 0x80000000u;  // o sinal troca até no NaN
        } else {
            volatile float x = simples(r[N]);
            const float y = simples(r[M]), d = simples(r[D]);
            bool nega = false;
            switch (op) {
                case 0: x = x * y; x = d + x; break;
                case 1: x = x * y; x = d - x; break;
                case 2: x = x * y; x = x - d; break;
                case 3: x = x * y; x = -d - x; break;
                case 4: x = x * y; break;
                case 5: x = x * y; nega = true; break;
                case 6: x = x + y; break;
                case 7: x = x - y; break;
                default: x = x / y;
            }
            r[D] = bits(x) ^ (nega ? 0x80000000u : 0);
        }
        return;
    }
    const uint32_t f = (i >> 15 & 30) | (i >> 7 & 1);  // Fn e o bit N
    switch (f) {
        case 0: r[D] = r[M]; if (dup) r[D + 1] = r[M + 1]; break;
        case 1: if (dup) { const uint32_t a = r[M + 1] & 0x7FFFFFFF; r[D] = r[M], r[D + 1] = a; } else r[D] = r[M] & 0x7FFFFFFF; break;
        case 2: if (dup) { const uint32_t a = r[M + 1] ^ 0x80000000u; r[D] = r[M], r[D + 1] = a; } else r[D] = r[M] ^ 0x80000000u; break;
        case 3:
            if (dup) { volatile double x = par(r, M); x = std::sqrt((double)x); E(x); }
            else { volatile float x = simples(r[M]); x = std::sqrt((float)x); r[D] = bits(x); }
            break;
        case 8: case 9: case 10: case 11: {
            const double a = L(D), b = f >= 10 ? 0.0 : L(M);
            const uint32_t v = a != a || b != b ? 3 : a == b ? 6 : a < b ? 8 : 2;
            r[FPSCR] = (r[FPSCR] & 0x0FFFFFFF) | v << 28;
            break;
        }
        case 15:  // FCVTSD, FCVTDS: o tamanho do destino é o outro
            if (dup) { volatile float x = (float)par(r, M); r[vs(i, 12, 22)] = bits(x); }
            else por_par(r, vd(i, 12), (double)simples(r[vs(i, 0, 5)]));
            break;
        case 16: case 17: {
            const uint32_t v = r[vs(i, 0, 5)];
            if (dup) por_par(r, D, f & 1 ? (double)(int32_t)v : (double)v);
            else { volatile float x = f & 1 ? (float)(int32_t)v : (float)v; r[D] = bits(x); }
            break;
        }
        case 24: case 25: case 26: case 27: r[vs(i, 12, 22)] = inteiro(L(M), f & 2, f & 1 ? 1 : c.fp_modo); break;
        default: break;
    }
}

void instalar_novas(Contexto& c) {
    instalar_ajudas(c);
    c.ajudas[AjMidia] = aj_midia, c.ajudas[AjVfp] = aj_vfp, c.ajudas[AjFpscr] = aj_fpscr, c.ajudas[AjCopLer] = aj_cop_ler, c.ajudas[AjCopEsc] = aj_cop_esc;
}
void reiniciar(Contexto& c, uint32_t pc, Variante v) {
    reiniciar(c, pc, false);
    for (uint32_t k = kRegsVisiveis; k < kRegsNovos; k++) c.regs[k] = 0;
    c.regs[EM_BIOS] = 0, c.regs[BIOS_ABERTA] = 0;
    c.regs[CPSR_MAIS] = v == Variante::V6K ? 0x080F0300 : v == Variante::V5TE ? Q_BIT : 0;
    if (v == Variante::V6K) c.regs[CTRL] = M_USR, por_fpscr(c, 0x03C00000);
    else c.regs[VETOR] = 0xFFFF0000;
}

}  // namespace rhemu::arm
