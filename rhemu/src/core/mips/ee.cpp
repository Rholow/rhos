#include "ee.hpp"

#include "../ps2/vu.hpp"

#include <bit>
#include <cstring>

namespace rhemu::ee {
using jit::Contexto;

namespace {
uint64_t par(const uint32_t* r, uint32_t k) { return (uint64_t)r[k + 1] << 32 | r[k]; }
void por(uint32_t* r, uint32_t k, uint64_t v) { r[k] = (uint32_t)v, r[k + 1] = (uint32_t)(v >> 32); }
uint64_t sx(uint32_t v) { return (uint64_t)(int64_t)(int32_t)v; }

uint32_t aj_syscall(Contexto* c, uint32_t codigo, uint32_t) {
    if (Ganchos* g = ganchos(c); g && g->syscall) g->syscall(g->dono, codigo);
    return 0;
}
uint32_t aj_parada(Contexto* c, uint32_t i, uint32_t pc) {
    if (Ganchos* g = ganchos(c); g && g->parada) g->parada(g->dono, i, pc);
    return 0;
}
void avisar(Contexto* c) {
    if (Ganchos* g = ganchos(c); g && g->status) g->status(g->dono);
}
// Contadores de desempenho: só contam ciclos (evento 1, em qualquer modo ligado); os outros eventos ficam parados. Enquanto
// um conta, o PCR guarda o valor menos os ciclos de agora.
uint32_t conta_ciclos(const Contexto& c, uint32_t n) {
    const uint32_t p = c.regs[PCCR], ev = p >> (n ? 15 : 5) & 31, modos = p >> (n ? 11 : 1) & 15;
    return (p >> 31) && modos && ev == 1 ? c.ciclos : 0;
}
// a = registrador | seletor << 8 (contadores de desempenho).
uint32_t aj_mfc0(Contexto* c, uint32_t a, uint32_t) {
    const uint32_t k = a & 31, s = a >> 8;
    if (k == C0Count) return contador(*c);
    if (k == C0Perf) {
        if (!(s & 1)) return c->regs[PCCR];
        return c->regs[PCR0 + (s >> 1 & 1)] + conta_ciclos(*c, s >> 1 & 1);
    }
    return c->regs[C0 + k];
}
uint32_t aj_mtc0(Contexto* c, uint32_t a, uint32_t v) {
    uint32_t* z = c->regs + C0;
    const uint32_t k = a & 31, s = a >> 8;
    switch (k) {
        case C0PRId: return 0;
        case C0Count: z[k] = v, c->regs[CONTA_BASE] = c->ciclos; break;
        case C0Compare: z[k] = v, z[C0Cause] &= ~0x8000u; break;
        case C0Perf:
            if (s == 0) {
                for (uint32_t n = 0; n < 2; n++) c->regs[PCR0 + n] += conta_ciclos(*c, n);
                c->regs[PCCR] = v & 0x800FFBFEu;
                for (uint32_t n = 0; n < 2; n++) c->regs[PCR0 + n] -= conta_ciclos(*c, n);
            } else if (s & 1) {
                c->regs[PCR0 + (s >> 1 & 1)] = v - conta_ciclos(*c, s >> 1 & 1);
            }
            break;
        default: z[k] = v;
    }
    if (k == C0Status) avisar(c);
    return 0;
}
uint32_t aj_eret(Contexto* c, uint32_t, uint32_t) {
    uint32_t* z = c->regs + C0;
    uint32_t alvo;
    if (z[C0Status] & kStERL) alvo = z[30], z[C0Status] &= ~kStERL;
    else alvo = z[C0EPC], z[C0Status] &= ~kStEXL;
    avisar(c);
    return alvo & ~3u;
}

// Multiplicações e divisões. `k` = 0 ou 2: qual metade do HI/LO (HI1/LO1).
void mult(uint32_t* r, uint32_t i, uint32_t k, bool sinal, bool acumula) {
    const uint32_t a = r[4 * rs_de(i)], b = r[4 * rt_de(i)];
    uint64_t p = sinal ? (uint64_t)((int64_t)(int32_t)a * (int32_t)b) : (uint64_t)a * b;
    if (acumula) p += (uint64_t)r[HI + k] << 32 | r[LO + k];
    por(r, LO + k, sx((uint32_t)p)), por(r, HI + k, sx((uint32_t)(p >> 32)));
    if (rd_de(i)) por(r, 4 * rd_de(i), sx((uint32_t)p));
}
void dividir(uint32_t a, uint32_t b, bool sinal, uint32_t& q, uint32_t& resto) {
    if (!b) q = sinal && (int32_t)a < 0 ? 1 : ~0u, resto = a;
    else if (!sinal) q = a / b, resto = a % b;
    else if (a == kSinal && b == ~0u) q = a, resto = 0;
    else q = (uint32_t)((int32_t)a / (int32_t)b), resto = (uint32_t)((int32_t)a % (int32_t)b);
}
void divi(uint32_t* r, uint32_t i, uint32_t k, bool sinal) {
    uint32_t q, s;
    dividir(r[4 * rs_de(i)], r[4 * rt_de(i)], sinal, q, s);
    por(r, LO + k, sx(q)), por(r, HI + k, sx(s));
}

uint32_t aj_muldiv(Contexto* c, uint32_t i, uint32_t) {
    uint32_t* r = c->regs;
    const uint32_t f = fn_de(i), rs = 4 * rs_de(i), rt = 4 * rt_de(i), rd = 4 * rd_de(i);
    if (op_de(i) == 0) {
        if (f < 0x1A) mult(r, i, 0, f == 0x18, false);
        else divi(r, i, 0, f == 0x1A);
        return 0;
    }
    switch (f) {
        case 0x00: case 0x01: mult(r, i, 0, f == 0, true); return 0;
        case 0x20: case 0x21: mult(r, i, 2, f == 0x20, true); return 0;
        case 0x18: case 0x19: mult(r, i, 2, f == 0x18, false); return 0;
        case 0x1A: case 0x1B: divi(r, i, 2, f == 0x1A); return 0;
        default: break;
    }
    // MMI2 e MMI3
    const uint32_t s = sa_de(i);
    const bool sem = f == 0x29;
    int16_t a[8], b[8];
    std::memcpy(a, r + rs, 16), std::memcpy(b, r + rt, 16);
    const auto p = [&](int k) { return (uint32_t)(a[k] * b[k]); };
    if (s == 0x00 || s == 0x04 || s == 0x0C) {  // PMADDW, PMSUBW, PMULTW e os sem sinal
        uint32_t saida[4];
        for (uint32_t k = 0; k < 4; k += 2) {
            const uint32_t x = r[rs + k], y = r[rt + k];
            const uint64_t m = sem ? (uint64_t)x * y : (uint64_t)((int64_t)(int32_t)x * (int32_t)y);
            const uint64_t ac = (uint64_t)r[HI + k] << 32 | r[LO + k];
            const uint64_t v = s == 0 ? ac + m : s == 4 ? ac - m : m;
            por(r, LO + k, sx((uint32_t)v)), por(r, HI + k, sx((uint32_t)(v >> 32)));
            saida[k] = (uint32_t)v, saida[k + 1] = (uint32_t)(v >> 32);
        }
        if (rd) std::memcpy(r + rd, saida, 16);
        return 0;
    }
    if (s == 0x0D) {  // PDIVW, PDIVUW
        for (uint32_t k = 0; k < 4; k += 2) {
            uint32_t q, t;
            dividir(r[rs + k], r[rt + k], !sem, q, t);
            por(r, LO + k, sx(q)), por(r, HI + k, sx(t));
        }
        return 0;
    }
    if (s == 0x1D) {  // PDIVBW: as 4 palavras pela meia-palavra de baixo de rt
        const int32_t d = b[0];
        uint32_t q[4], t[4];
        for (int k = 0; k < 4; k++) dividir(r[rs + (uint32_t)k], (uint32_t)d, true, q[k], t[k]), t[k] = d ? (uint32_t)(int32_t)(int16_t)t[k] : t[k];
        std::memcpy(r + LO, q, 16), std::memcpy(r + HI, t, 16);
        return 0;
    }
    uint32_t lo[4], hi[4];
    std::memcpy(lo, r + LO, 16), std::memcpy(hi, r + HI, 16);
    switch (s) {
        case 0x10: case 0x14: case 0x1C:  // PMADDH, PMSUBH, PMULTH: lo = 0,1,4,5; hi = 2,3,6,7
            for (int k = 0; k < 8; k++) {
                uint32_t* onde = k & 2 ? hi : lo;   // em dois passos: ver a P-22
                uint32_t& d = onde[(k & 1) | (k >> 1 & 2)];
                d = s == 0x10 ? d + p(k) : s == 0x14 ? d - p(k) : p(k);
            }
            break;
        case 0x11: case 0x15:  // PHMADH, PHMSBH: soma ou diferença dos pares; a outra palavra fica com o produto ímpar
            for (int k = 0; k < 8; k += 2) {
                uint32_t* d = k & 2 ? hi : lo;
                const int e = k >> 1 & 2;
                d[e] = s == 0x11 ? p(k + 1) + p(k) : p(k + 1) - p(k);
                d[e + 1] = s == 0x11 ? p(k + 1) : ~p(k + 1);
            }
            break;
        default: aj_parada(c, i, c->pc); return 0;
    }
    std::memcpy(r + LO, lo, 16), std::memcpy(r + HI, hi, 16);
    if (rd) r[rd] = lo[0], r[rd + 1] = hi[0], r[rd + 2] = lo[2], r[rd + 3] = hi[2];
    return 0;
}

uint32_t sat(int64_t v, int64_t mn, int64_t mx) { return (uint32_t)(v < mn ? mn : v > mx ? mx : v); }
uint32_t aj_mmi(Contexto* c, uint32_t i, uint32_t) {
    uint32_t* r = c->regs;
    const uint32_t f = fn_de(i), s = sa_de(i), rs = 4 * rs_de(i), rt = 4 * rt_de(i), rd = 4 * rd_de(i);
    const uint32_t* hi = r + HI; const uint32_t* lo = r + LO;
    uint32_t d[4] = {};
    if (f == 0x04) {  // PLZCW
        for (uint32_t k = 0; k < 2; k++) {
            const uint32_t v = r[rs + k];
            d[k] = (uint32_t)std::countl_zero((int32_t)v < 0 ? ~v : v) - 1;
        }
        if (rd) r[rd] = d[0], r[rd + 1] = d[1];
        return 0;
    }
    if (f == 0x28 && s == 0x1B) {  // QFSRV
        uint8_t b[32];
        std::memcpy(b, r + rt, 16), std::memcpy(b + 16, r + rs, 16);
        std::memcpy(d, b + (r[SA] & 15), 16);
    } else if (f == 0x30) {  // PMFHL
        const auto h = [](const uint32_t* w, int k) { return w[k / 2] >> (k & 1) * 16 & 0xFFFF; };
        const auto sh = [](uint32_t v) { return sat((int32_t)v, -32768, 32767) & 0xFFFF; };
        switch (s) {
            case 0: d[0] = lo[0], d[1] = hi[0], d[2] = lo[2], d[3] = hi[2]; break;
            case 1: d[0] = lo[1], d[1] = hi[1], d[2] = lo[3], d[3] = hi[3]; break;
            case 2:
                for (uint32_t k = 0; k < 2; k++) por(d, 2 * k, (uint64_t)(int64_t)(int32_t)sat((int64_t)((uint64_t)hi[2 * k] << 32 | lo[2 * k]), -0x80000000ll, 0x7FFFFFFFll));
                break;
            case 3:
                d[0] = h(lo, 0) | h(lo, 2) << 16, d[1] = h(hi, 0) | h(hi, 2) << 16;
                d[2] = h(lo, 4) | h(lo, 6) << 16, d[3] = h(hi, 4) | h(hi, 6) << 16;
                break;
            case 4:
                d[0] = sh(lo[0]) | sh(lo[1]) << 16, d[1] = sh(hi[0]) | sh(hi[1]) << 16;
                d[2] = sh(lo[2]) | sh(lo[3]) << 16, d[3] = sh(hi[2]) | sh(hi[3]) << 16;
                break;
            default: return 0;
        }
    } else if (f == 0x31) {  // PMTHL.LW
        if (s == 0) r[LO] = r[rs], r[HI] = r[rs + 1], r[LO + 2] = r[rs + 2], r[HI + 2] = r[rs + 3];
        return 0;
    } else if (f == 0x09 || f == 0x29) {  // PSLLVW, PSRLVW, PSRAVW
        for (uint32_t k = 0; k < 4; k += 2) {
            const uint32_t v = r[rt + k], n = r[rs + k] & 31;
            por(d, k, sx(f == 0x29 ? (uint32_t)((int32_t)v >> n) : s == 2 ? v << n : v >> n));
        }
    } else {
        aj_parada(c, i, c->pc);
        return 0;
    }
    if (rd) std::memcpy(r + rd, d, 16);
    return 0;
}

uint32_t aj_desal(Contexto* c, uint32_t i, uint32_t ea) {
    uint32_t* r = c->regs;
    const uint32_t n = 8 * (ea & 7), rt = 4 * rt_de(i);
    const uint64_t m = par(r, TMP), t = par(r, rt);
    uint64_t v;
    switch (op_de(i)) {
        case 0x1A: v = m << (56 - n) | (n == 56 ? 0 : t & (~0ull >> (n + 8))); if (rt) por(r, rt, v); break;        // LDL
        case 0x1B: v = m >> n | (n ? t & ~(~0ull >> n) : 0); if (rt) por(r, rt, v); break;                           // LDR
        case 0x2C: por(r, TMP, t >> (56 - n) | (n == 56 ? 0 : m & (~0ull << (n + 8)))); break;                       // SDL
        default: por(r, TMP, t << n | (n ? m & ((1ull << n) - 1) : 0)); break;                                       // SDR
    }
    return 0;
}
}  // namespace

uint32_t contador(Contexto& c) {
    uint32_t& v = c.regs[C0 + C0Count];
    v += c.ciclos - c.regs[CONTA_BASE];
    c.regs[CONTA_BASE] = c.ciclos;
    return v;
}
void instalar_ajudas(Contexto& c) {
    c.ajudas[AjSyscall] = aj_syscall;
    c.ajudas[AjParada] = aj_parada;
    c.ajudas[AjMfc0] = aj_mfc0;
    c.ajudas[AjMtc0] = aj_mtc0;
    c.ajudas[AjMulDiv] = aj_muldiv;
    c.ajudas[AjMmi] = aj_mmi;
    c.ajudas[AjDesal] = aj_desal;
    c.ajudas[AjEret] = aj_eret;
    vu::instalar_ajudas(c, AjVu);
}
void reiniciar(Contexto& c, uint32_t pc) {
    std::memset(c.regs, 0, sizeof c.regs);
    vu::reiniciar(c);
    c.pc = pc;
    c.regs[C0 + C0Status] = 0x70010C01;  // como o kernel deixa um programa: IE e EIE ligados, COP0/1/2 liberados
    c.regs[C0 + C0PRId] = 0x2E20;
    c.regs[C0 + C0Config] = 0x440;
    c.regs[FCR31] = 0x01000001;
    c.regs[CONTA_BASE] = c.ciclos;
    c.fp_modo = kModoFp;
}
}  // namespace rhemu::ee
