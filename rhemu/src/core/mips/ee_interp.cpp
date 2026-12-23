// RH-Emu — interpretador de referência do EE (S6): contas de 64 bits de uma vez e a MMI elemento por elemento.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "../jit/fp_host.hpp"
#include "../jit/vetor.hpp"
#include "../ps2/vu.hpp"
#include "ee.hpp"

namespace rhemu::ee {
using jit::Contexto;
using jit::Op;

namespace {
union Q {
    uint64_t d[2];
    uint32_t w[4]; int32_t sw[4];
    uint16_t h[8]; int16_t sh[8];
    uint8_t b[16]; int8_t sb[16];
};
template <class T, class F>
void cada(T* d, const T* a, const T* b, int n, F f) {
    for (int k = 0; k < n; k++) d[k] = (T)f((int64_t)a[k], (int64_t)b[k]);
}
int64_t prende(int64_t v, int64_t mn, int64_t mx) { return std::clamp(v, mn, mx); }

// MMI0..MMI3 que não passam pelas ajudas. Devolve false se não existe.
bool mmi(uint32_t f, uint32_t sa, const Q& s, const Q& t, Contexto& c, Q& d) {
    const auto soma = [](int64_t a, int64_t b) { return a + b; };
    const auto sub = [](int64_t a, int64_t b) { return a - b; };
    const auto maior = [](int64_t a, int64_t b) { return a > b ? -1 : 0; };
    const auto igual = [](int64_t a, int64_t b) { return a == b ? -1 : 0; };
    const auto mx = [](int64_t a, int64_t b) { return std::max(a, b); };
    const auto mn = [](int64_t a, int64_t b) { return std::min(a, b); };
    const uint32_t* r = c.regs;
    switch (f << 8 | sa) {
        case 0x0800: cada(d.w, s.w, t.w, 4, soma); break;
        case 0x0801: cada(d.w, s.w, t.w, 4, sub); break;
        case 0x0802: cada(d.sw, s.sw, t.sw, 4, maior); break;
        case 0x0803: cada(d.sw, s.sw, t.sw, 4, mx); break;
        case 0x0804: cada(d.h, s.h, t.h, 8, soma); break;
        case 0x0805: cada(d.h, s.h, t.h, 8, sub); break;
        case 0x0806: cada(d.sh, s.sh, t.sh, 8, maior); break;
        case 0x0807: cada(d.sh, s.sh, t.sh, 8, mx); break;
        case 0x0808: cada(d.b, s.b, t.b, 16, soma); break;
        case 0x0809: cada(d.b, s.b, t.b, 16, sub); break;
        case 0x080A: cada(d.sb, s.sb, t.sb, 16, maior); break;
        case 0x0810: cada(d.sw, s.sw, t.sw, 4, [](int64_t a, int64_t b) { return prende(a + b, INT32_MIN, INT32_MAX); }); break;
        case 0x0811: cada(d.sw, s.sw, t.sw, 4, [](int64_t a, int64_t b) { return prende(a - b, INT32_MIN, INT32_MAX); }); break;
        case 0x0814: cada(d.sh, s.sh, t.sh, 8, [](int64_t a, int64_t b) { return prende(a + b, -32768, 32767); }); break;
        case 0x0815: cada(d.sh, s.sh, t.sh, 8, [](int64_t a, int64_t b) { return prende(a - b, -32768, 32767); }); break;
        case 0x0818: cada(d.sb, s.sb, t.sb, 16, [](int64_t a, int64_t b) { return prende(a + b, -128, 127); }); break;
        case 0x0819: cada(d.sb, s.sb, t.sb, 16, [](int64_t a, int64_t b) { return prende(a - b, -128, 127); }); break;
        case 0x0812: for (int k = 0; k < 2; k++) d.w[2 * k] = t.w[k], d.w[2 * k + 1] = s.w[k]; break;
        case 0x0816: for (int k = 0; k < 4; k++) d.h[2 * k] = t.h[k], d.h[2 * k + 1] = s.h[k]; break;
        case 0x081A: for (int k = 0; k < 8; k++) d.b[2 * k] = t.b[k], d.b[2 * k + 1] = s.b[k]; break;
        case 0x0813: for (int k = 0; k < 2; k++) d.w[k] = t.w[2 * k], d.w[k + 2] = s.w[2 * k]; break;
        case 0x0817: for (int k = 0; k < 4; k++) d.h[k] = t.h[2 * k], d.h[k + 4] = s.h[2 * k]; break;
        case 0x081B: for (int k = 0; k < 8; k++) d.b[k] = t.b[2 * k], d.b[k + 8] = s.b[2 * k]; break;
        case 0x081E: for (int k = 0; k < 4; k++) { const uint32_t v = t.w[k]; d.w[k] = (v & 31) << 3 | (v & 0x3E0) << 6 | (v & 0x7C00) << 9 | (v & 0x8000) << 16; } break;
        case 0x081F: for (int k = 0; k < 4; k++) { const uint32_t v = t.w[k]; d.w[k] = (v >> 3 & 31) | (v >> 6 & 0x3E0) | (v >> 9 & 0x7C00) | (v >> 16 & 0x8000); } break;
        case 0x2801: for (int k = 0; k < 4; k++) d.w[k] = t.w[k] == 0x80000000u ? 0x7FFFFFFFu : (uint32_t)std::abs(t.sw[k]); break;
        case 0x2802: cada(d.sw, s.sw, t.sw, 4, igual); break;
        case 0x2803: cada(d.sw, s.sw, t.sw, 4, mn); break;
        case 0x2804: for (int k = 0; k < 4; k++) d.h[k] = (uint16_t)(s.h[k] - t.h[k]), d.h[k + 4] = (uint16_t)(s.h[k + 4] + t.h[k + 4]); break;
        case 0x2805: for (int k = 0; k < 8; k++) d.h[k] = t.h[k] == 0x8000 ? 0x7FFF : (uint16_t)std::abs(t.sh[k]); break;
        case 0x2806: cada(d.sh, s.sh, t.sh, 8, igual); break;
        case 0x2807: cada(d.sh, s.sh, t.sh, 8, mn); break;
        case 0x280A: cada(d.sb, s.sb, t.sb, 16, igual); break;
        case 0x2810: cada(d.w, s.w, t.w, 4, [](int64_t a, int64_t b) { return std::min<int64_t>(a + b, 0xFFFFFFFFll); }); break;
        case 0x2811: cada(d.w, s.w, t.w, 4, [](int64_t a, int64_t b) { return std::max<int64_t>(a - b, 0); }); break;
        case 0x2814: cada(d.h, s.h, t.h, 8, [](int64_t a, int64_t b) { return std::min<int64_t>(a + b, 0xFFFF); }); break;
        case 0x2815: cada(d.h, s.h, t.h, 8, [](int64_t a, int64_t b) { return std::max<int64_t>(a - b, 0); }); break;
        case 0x2818: cada(d.b, s.b, t.b, 16, [](int64_t a, int64_t b) { return std::min<int64_t>(a + b, 0xFF); }); break;
        case 0x2819: cada(d.b, s.b, t.b, 16, [](int64_t a, int64_t b) { return std::max<int64_t>(a - b, 0); }); break;
        case 0x2812: for (int k = 0; k < 2; k++) d.w[2 * k] = t.w[k + 2], d.w[2 * k + 1] = s.w[k + 2]; break;
        case 0x2816: for (int k = 0; k < 4; k++) d.h[2 * k] = t.h[k + 4], d.h[2 * k + 1] = s.h[k + 4]; break;
        case 0x281A: for (int k = 0; k < 8; k++) d.b[2 * k] = t.b[k + 8], d.b[2 * k + 1] = s.b[k + 8]; break;
        case 0x0908: std::memcpy(&d, r + HI, 16); break;
        case 0x0909: std::memcpy(&d, r + LO, 16); break;
        case 0x090A: for (int k = 0; k < 4; k++) d.h[2 * k] = t.h[k], d.h[2 * k + 1] = s.h[k + 4]; break;
        case 0x090E: d.d[0] = t.d[0], d.d[1] = s.d[0]; break;
        case 0x0912: d.d[0] = s.d[0] & t.d[0], d.d[1] = s.d[1] & t.d[1]; break;
        case 0x0913: d.d[0] = s.d[0] ^ t.d[0], d.d[1] = s.d[1] ^ t.d[1]; break;
        case 0x091A: for (int k = 0; k < 8; k += 4) d.h[k] = t.h[k + 2], d.h[k + 1] = t.h[k + 1], d.h[k + 2] = t.h[k], d.h[k + 3] = t.h[k + 3]; break;
        case 0x091B: for (int k = 0; k < 8; k++) d.h[k] = t.h[k ^ 3]; break;
        case 0x091E: d.w[0] = t.w[2], d.w[1] = t.w[1], d.w[2] = t.w[0], d.w[3] = t.w[3]; break;
        case 0x091F: d.w[0] = t.w[1], d.w[1] = t.w[2], d.w[2] = t.w[0], d.w[3] = t.w[3]; break;
        case 0x290A: for (int k = 0; k < 4; k++) d.h[2 * k] = t.h[2 * k], d.h[2 * k + 1] = s.h[2 * k]; break;
        case 0x290E: d.d[0] = s.d[1], d.d[1] = t.d[1]; break;
        case 0x2912: d.d[0] = s.d[0] | t.d[0], d.d[1] = s.d[1] | t.d[1]; break;
        case 0x2913: d.d[0] = ~(s.d[0] | t.d[0]), d.d[1] = ~(s.d[1] | t.d[1]); break;
        case 0x291A: for (int k = 0; k < 8; k += 4) d.h[k] = t.h[k], d.h[k + 1] = t.h[k + 2], d.h[k + 2] = t.h[k + 1], d.h[k + 3] = t.h[k + 3]; break;
        case 0x291B: for (int k = 0; k < 8; k++) d.h[k] = t.h[k & 4]; break;
        case 0x291E: d.w[0] = t.w[0], d.w[1] = t.w[2], d.w[2] = t.w[1], d.w[3] = t.w[3]; break;
        default: return false;
    }
    return true;
}
bool mmi_por_ajuda(uint32_t f, uint32_t sa) {
    if (f == 9) return sa == 2 || sa == 3;
    if (f == 0x29) return sa == 3;
    return f == 0x28 && sa == 0x1B;
}
bool mmi_muldiv(uint32_t f, uint32_t sa) {
    if (f == 9) return sa == 0 || sa == 4 || sa == 0x0C || sa == 0x0D || sa == 0x10 || sa == 0x11 || sa == 0x14 || sa == 0x15 || sa == 0x1C || sa == 0x1D;
    return f == 0x29 && (sa == 0 || sa == 0x0C || sa == 0x0D);
}

uint32_t conta(Op op, uint32_t a, uint32_t b) { return jit::fp_conta(op, jit::prender(a), jit::prender(b)); }

void fpu(Contexto& c, uint32_t i) {
    uint32_t* f = c.regs + FPR;
    uint32_t& fcr = c.regs[FCR31];
    uint32_t& acc = c.regs[ACC];
    const uint32_t a = f[rd_de(i)], b = f[rt_de(i)];
    uint32_t& d = f[sa_de(i)];
    const auto perto = [&](auto g) { jit::fp_aplicar(kModoFpPerto); const uint32_t v = jit::prender(g()); jit::fp_aplicar(c.fp_modo); return v; };
    const auto zero = [](uint32_t v) { return !(v & 0x7F800000u); };
    if (rs_de(i) == 20) { d = jit::fp_conta(Op::FDeInt, a); return; }
    switch (fn_de(i)) {
        case 0x00: d = conta(Op::FSoma, a, b); break;
        case 0x01: d = conta(Op::FSub, a, b); break;
        case 0x02: d = conta(Op::FMul, a, b); break;
        case 0x03: {
            fcr &= ~(kFcrI | kFcrD);
            if (zero(b)) fcr |= zero(a) ? kFcrI | kFcrSI : kFcrD | kFcrSD, d = ((a ^ b) & kSinal) | kFMax;
            else d = perto([&] { return conta(Op::FDiv, a, b); });
            break;
        }
        case 0x04: {
            fcr &= ~(kFcrI | kFcrD);
            if ((b & kSinal) && !zero(b)) fcr |= kFcrI | kFcrSI;
            d = zero(b) ? b & kSinal : perto([&] { return jit::fp_conta(Op::FRaiz, jit::prender(b & ~kSinal)); });
            break;
        }
        case 0x05: d = a & ~kSinal; break;
        case 0x06: d = a; break;
        case 0x07: d = a ^ kSinal; break;
        case 0x16: {
            fcr &= ~(kFcrI | kFcrD);
            if (zero(b)) { fcr |= kFcrD | kFcrSD, d = (a & kSinal) | kFMax; break; }
            if (b & kSinal) fcr |= kFcrI | kFcrSI;
            d = perto([&] { return conta(Op::FDiv, a, jit::fp_conta(Op::FRaiz, jit::prender(b & ~kSinal))); });
            break;
        }
        case 0x18: acc = conta(Op::FSoma, a, b); break;
        case 0x19: acc = conta(Op::FSub, a, b); break;
        case 0x1A: acc = conta(Op::FMul, a, b); break;
        case 0x1C: d = jit::fp_conta(Op::FSoma, acc, conta(Op::FMul, a, b)); break;
        case 0x1D: d = jit::fp_conta(Op::FSub, acc, conta(Op::FMul, a, b)); break;
        case 0x1E: acc = jit::fp_conta(Op::FSoma, acc, conta(Op::FMul, a, b)); break;
        case 0x1F: acc = jit::fp_conta(Op::FSub, acc, conta(Op::FMul, a, b)); break;
        case 0x24: d = jit::fp_conta(Op::FParaInt, jit::prender(a), 0, 0, 1); break;
        case 0x28: d = jit::maior_ps2(a, b); break;
        case 0x29: d = jit::menor_ps2(a, b); break;
        case 0x30: fcr &= ~kFcrC; break;
        case 0x32: case 0x34: case 0x36: {
            const Op o = fn_de(i) == 0x32 ? Op::FIgual : fn_de(i) == 0x34 ? Op::FMenor : Op::FMenorIg;
            fcr = (fcr & ~kFcrC) | (conta(o, a, b) ? kFcrC : 0);
            break;
        }
        default: break;
    }
}
}  // namespace

void Interpretador::passo(Contexto& c, jit::Barramento& bus) {
    uint32_t* r = c.regs;
    const uint32_t pc = c.pc & ~3u;
    uint32_t prox = r[ATRASO] ? r[ATRASO_ALVO] : pc + 4;
    r[ATRASO] = r[ATRASO_ALVO] = 0;
    const uint32_t i = bus.ler(pc, 32);
    c.ciclos += ciclos_de(i);
    const uint32_t rs = rs_de(i), rt = rt_de(i), rd = rd_de(i), sa = sa_de(i), fn = fn_de(i), op = op_de(i);
    const auto par = [&](uint32_t k) { return (uint64_t)r[k + 1] << 32 | r[k]; };
    const auto por = [&](uint32_t k, uint64_t v) { r[k] = (uint32_t)v, r[k + 1] = (uint32_t)(v >> 32); };
    const auto w = [&](uint32_t k, uint64_t v) { if (k) por(4 * k, v); };
    const auto w32 = [&](uint32_t k, uint32_t v) { w(k, (uint64_t)(int64_t)(int32_t)v); };
    const auto q = [&](uint32_t k) { Q v; std::memcpy(&v, r + 4 * k, 16); return v; };
    const auto wq = [&](uint32_t k, const Q& v) { if (k) std::memcpy(r + 4 * k, &v, 16); };
    const uint64_t s = par(4 * rs), t = par(4 * rt), imm = (uint64_t)(int64_t)(int16_t)i;
    const uint32_t s32 = (uint32_t)s, t32 = (uint32_t)t, ea = s32 + (uint32_t)imm, rel = pc + 4 + ((uint32_t)imm << 2);
    const auto desvio = [&](bool tomado, uint32_t alvo, bool provavel = false) {
        if (!tomado && provavel) { prox = pc + 8; return; }
        r[ATRASO] = 1, r[ATRASO_ALVO] = tomado ? alvo : pc + 8;
    };
    const auto ler64 = [&](uint32_t e) { const uint64_t a = bus.ler(e, 32); return a | (uint64_t)bus.ler(e + 4, 32) << 32; };
    const auto esc64 = [&](uint32_t e, uint64_t v) { bus.esc(e, (uint32_t)v, 32), bus.esc(e + 4, (uint32_t)(v >> 32), 32); };
    const auto parar = [&] { c.ajudas[AjParada](&c, i, pc); };
    const auto trap = [&](bool v) { if (v) parar(); };

    switch (op) {
        case 0x00:
            switch (fn) {
                case 0x00: w32(rd, t32 << sa); break;
                case 0x02: w32(rd, t32 >> sa); break;
                case 0x03: w32(rd, (uint32_t)((int32_t)t32 >> sa)); break;
                case 0x04: w32(rd, t32 << (s32 & 31)); break;
                case 0x06: w32(rd, t32 >> (s32 & 31)); break;
                case 0x07: w32(rd, (uint32_t)((int32_t)t32 >> (s32 & 31))); break;
                case 0x08: desvio(true, s32); break;
                case 0x09: w32(rd, pc + 8), desvio(true, s32); break;
                case 0x0A: if (!t) w(rd, s); break;
                case 0x0B: if (t) w(rd, s); break;
                case 0x0C: c.ajudas[AjSyscall](&c, i >> 6 & 0xFFFFF, 0); break;
                case 0x0D: parar(); break;
                case 0x0F: break;
                case 0x10: w(rd, par(HI)); break;
                case 0x11: por(HI, s); break;
                case 0x12: w(rd, par(LO)); break;
                case 0x13: por(LO, s); break;
                case 0x14: w(rd, t << (s32 & 63)); break;
                case 0x16: w(rd, t >> (s32 & 63)); break;
                case 0x17: w(rd, (uint64_t)((int64_t)t >> (s32 & 63))); break;
                case 0x18: case 0x19: case 0x1A: case 0x1B: c.ajudas[AjMulDiv](&c, i, 0); break;
                case 0x20: case 0x21: w32(rd, s32 + t32); break;
                case 0x22: case 0x23: w32(rd, s32 - t32); break;
                case 0x24: w(rd, s & t); break;
                case 0x25: w(rd, s | t); break;
                case 0x26: w(rd, s ^ t); break;
                case 0x27: w(rd, ~(s | t)); break;
                case 0x28: w(rd, r[SA]); break;
                case 0x29: r[SA] = s32 & 15; break;
                case 0x2A: w(rd, (int64_t)s < (int64_t)t); break;
                case 0x2B: w(rd, s < t); break;
                case 0x2C: case 0x2D: w(rd, s + t); break;
                case 0x2E: case 0x2F: w(rd, s - t); break;
                case 0x30: trap((int64_t)s >= (int64_t)t); break;
                case 0x31: trap(s >= t); break;
                case 0x32: trap((int64_t)s < (int64_t)t); break;
                case 0x33: trap(s < t); break;
                case 0x34: trap(s == t); break;
                case 0x36: trap(s != t); break;
                case 0x38: w(rd, t << sa); break;
                case 0x3A: w(rd, t >> sa); break;
                case 0x3B: w(rd, (uint64_t)((int64_t)t >> sa)); break;
                case 0x3C: w(rd, t << (sa + 32)); break;
                case 0x3E: w(rd, t >> (sa + 32)); break;
                case 0x3F: w(rd, (uint64_t)((int64_t)t >> (sa + 32))); break;
                default: parar();
            }
            break;
        case 0x01:
            if ((rt & 0x0C) == 0) {
                const bool neg = (int64_t)s < 0;
                if (rt & 16) w32(31, pc + 8);
                desvio(rt & 1 ? !neg : neg, rel, rt & 2);
            } else switch (rt) {
                case 8: trap((int64_t)s >= (int64_t)imm); break;
                case 9: trap(s >= imm); break;
                case 10: trap((int64_t)s < (int64_t)imm); break;
                case 11: trap(s < imm); break;
                case 12: trap(s == imm); break;
                case 14: trap(s != imm); break;
                case 0x18: r[SA] = (s32 ^ (uint32_t)imm) & 15; break;
                case 0x19: r[SA] = ((s32 ^ (uint32_t)imm) & 7) * 2; break;
                default: parar();
            }
            break;
        case 0x02: desvio(true, ((pc + 4) & 0xF0000000u) | (i & 0x3FFFFFF) << 2); break;
        case 0x03: w32(31, pc + 8), desvio(true, ((pc + 4) & 0xF0000000u) | (i & 0x3FFFFFF) << 2); break;
        case 0x04: case 0x14: desvio(s == t, rel, op & 16); break;
        case 0x05: case 0x15: desvio(s != t, rel, op & 16); break;
        case 0x06: case 0x16: desvio((int64_t)s <= 0, rel, op & 16); break;
        case 0x07: case 0x17: desvio((int64_t)s > 0, rel, op & 16); break;
        case 0x08: case 0x09: w32(rt, s32 + (uint32_t)imm); break;
        case 0x0A: w(rt, (int64_t)s < (int64_t)imm); break;
        case 0x0B: w(rt, s < imm); break;
        case 0x0C: w(rt, s & (i & 0xFFFF)); break;
        case 0x0D: w(rt, s | (i & 0xFFFF)); break;
        case 0x0E: w(rt, s ^ (i & 0xFFFF)); break;
        case 0x0F: w32(rt, i << 16); break;
        case 0x10:
            if (rs == 0) w32(rt, c.ajudas[AjMfc0](&c, rd | (i & 0x3F) << 8, 0));
            else if (rs == 4) c.ajudas[AjMtc0](&c, rd | (i & 0x3F) << 8, t32);
            else if (rs == 8) desvio((bus.ler(0x1000E0F0, 32) & 1) == (rt & 1), rel, rt & 2);  // CPCOND0: o DMAC acabou o que se espera
            else if (rs == 16 && fn == 0x18) prox = c.ajudas[AjEret](&c, 0, 0);
            else if (rs == 16 && fn == 0x38) c.ajudas[AjMtc0](&c, C0Status, r[C0 + C0Status] | kStEIE);
            else if (rs == 16 && fn == 0x39) c.ajudas[AjMtc0](&c, C0Status, r[C0 + C0Status] & ~kStEIE);
            else if (rs != 16) parar();
            break;
        case 0x11:
            switch (rs) {
                case 0: w32(rt, r[FPR + rd]); break;
                case 2: w32(rt, rd < 16 ? 0x2E30 : r[FCR31]); break;
                case 4: r[FPR + rd] = t32; break;
                case 6: if (rd == 31) r[FCR31] = (t32 & 0x0083C078) | 0x01000001; break;
                case 8: desvio((r[FCR31] >> 23 & 1) == (rt & 1), rel, rt & 2); break;
                case 16: case 20: fpu(c, i); break;
                default: parar();
            }
            break;
        case 0x12:
            if (rs == 8) desvio(!(rt & 1), rel, rt & 2);  // a VU1 nunca está ocupada para o EE
            else vu::macro_interpretar(c, i, bus);
            break;
        case 0x36: { uint32_t v[4]; for (uint32_t k = 0; k < 4; k++) v[k] = bus.ler((ea & ~15u) + 4 * k, 32); if (rt) std::memcpy(r + vu::VF + 4 * rt, v, 16); break; }
        case 0x3E: for (uint32_t k = 0; k < 4; k++) bus.esc((ea & ~15u) + 4 * k, r[vu::VF + 4 * rt + k], 32); break;
        case 0x18: case 0x19: w(rt, s + imm); break;
        case 0x1A: case 0x1B: {
            const uint64_t v = ler64(ea & ~7u);
            por(TMP, v);
            c.ajudas[AjDesal](&c, i, ea);
            break;
        }
        case 0x1C:
            switch (fn) {
                case 0x00: case 0x01: case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x20: case 0x21: c.ajudas[AjMulDiv](&c, i, 0); break;
                case 0x04: case 0x30: case 0x31: c.ajudas[AjMmi](&c, i, 0); break;
                case 0x10: w(rd, par(HI + 2)); break;
                case 0x11: por(HI + 2, s); break;
                case 0x12: w(rd, par(LO + 2)); break;
                case 0x13: por(LO + 2, s); break;
                case 0x34: { Q v = q(rt); for (auto& x : v.h) x = (uint16_t)(x << (sa & 15)); wq(rd, v); break; }
                case 0x36: { Q v = q(rt); for (auto& x : v.h) x = (uint16_t)(x >> (sa & 15)); wq(rd, v); break; }
                case 0x37: { Q v = q(rt); for (auto& x : v.sh) x = (int16_t)(x >> (sa & 15)); wq(rd, v); break; }
                case 0x3C: { Q v = q(rt); for (auto& x : v.w) x <<= sa; wq(rd, v); break; }
                case 0x3E: { Q v = q(rt); for (auto& x : v.w) x >>= sa; wq(rd, v); break; }
                case 0x3F: { Q v = q(rt); for (auto& x : v.sw) x >>= sa; wq(rd, v); break; }
                case 0x08: case 0x09: case 0x28: case 0x29:
                    if (fn == 0x29 && sa == 8) { const Q v = q(rs); std::memcpy(r + HI, &v, 16); }
                    else if (fn == 0x29 && sa == 9) { const Q v = q(rs); std::memcpy(r + LO, &v, 16); }
                    else if (mmi_muldiv(fn, sa)) c.ajudas[AjMulDiv](&c, i, 0);
                    else if (mmi_por_ajuda(fn, sa)) c.ajudas[AjMmi](&c, i, 0);
                    else { Q d{}; if (mmi(fn, sa, q(rs), q(rt), c, d)) wq(rd, d); else parar(); }
                    break;
                default: parar();
            }
            break;
        case 0x1E: { Q v; for (uint32_t k = 0; k < 4; k++) v.w[k] = bus.ler((ea & ~15u) + 4 * k, 32); wq(rt, v); break; }
        case 0x1F: { const Q v = q(rt); for (uint32_t k = 0; k < 4; k++) bus.esc((ea & ~15u) + 4 * k, v.w[k], 32); break; }
        case 0x20: w(rt, (uint64_t)(int64_t)(int8_t)bus.ler(ea, 8)); break;
        case 0x21: w(rt, (uint64_t)(int64_t)(int16_t)bus.ler(ea, 16)); break;
        case 0x22: { const uint32_t n = 24 - 8 * (ea & 3), v = bus.ler(ea & ~3u, 32); w32(rt, v << n | (t32 & ((1u << n) - 1))); break; }
        case 0x23: w32(rt, bus.ler(ea, 32)); break;
        case 0x24: w(rt, bus.ler(ea, 8) & 255); break;
        case 0x25: w(rt, bus.ler(ea, 16) & 0xFFFF); break;
        case 0x26: {  // LWR: só estende o sinal quando a palavra inteira é carregada
            const uint32_t n = 8 * (ea & 3), v = bus.ler(ea & ~3u, 32);
            if (!n) w32(rt, v);
            else if (rt) r[4 * rt] = v >> n | (t32 & ~(~0u >> n));
            break;
        }
        case 0x27: w(rt, bus.ler(ea, 32)); break;
        case 0x28: bus.esc(ea, t32 & 255, 8); break;
        case 0x29: bus.esc(ea, t32 & 0xFFFF, 16); break;
        case 0x2A: { const uint32_t n = 24 - 8 * (ea & 3), v = bus.ler(ea & ~3u, 32); bus.esc(ea & ~3u, t32 >> n | (n ? v & (~0u << (32 - n)) : 0), 32); break; }
        case 0x2B: bus.esc(ea, t32, 32); break;
        case 0x2C: case 0x2D: por(TMP, ler64(ea & ~7u)), c.ajudas[AjDesal](&c, i, ea), esc64(ea & ~7u, par(TMP)); break;
        case 0x2E: { const uint32_t n = 8 * (ea & 3), v = bus.ler(ea & ~3u, 32); bus.esc(ea & ~3u, t32 << n | (v & ((1u << n) - 1)), 32); break; }
        case 0x2F: case 0x33: break;  // CACHE, PREF
        case 0x31: r[FPR + rt] = bus.ler(ea, 32); break;
        case 0x37: w(rt, ler64(ea & ~7u)); break;
        case 0x39: bus.esc(ea, r[FPR + rt], 32); break;
        case 0x3F: esc64(ea & ~7u, t); break;
        default: parar();
    }
    c.pc = prox & ~3u;
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    for (int k = 0; k < kRegsUsados; k++)
        if (a.regs[k] != b.regs[k]) return false;
    return !std::memcmp(a.regs + 256, b.regs + 256, 4 * (jit::kRegCodigoEscrito - 256));
}
std::string Interpretador::registradores(const Contexto& c) const {
    char t[80];
    std::snprintf(t, sizeof t, "PC=%08X", (unsigned)c.pc);
    std::string s = t;
    const auto quatro = [&](const char* n, int k, const uint32_t* v) {
        if (!(v[0] | v[1] | v[2] | v[3])) return;
        std::snprintf(t, sizeof t, " %s%d=%08X_%08X_%08X_%08X", n, k, (unsigned)v[3], (unsigned)v[2], (unsigned)v[1], (unsigned)v[0]);
        s += t;
    };
    for (int k = 1; k < 32; k++) quatro("r", k, c.regs + 4 * k);
    quatro("hi", 0, c.regs + HI), quatro("lo", 0, c.regs + LO);
    for (int k = 0; k < 8; k++) quatro("f", 4 * k, c.regs + FPR + 4 * k);
    for (int k = 0; k < 8; k++) quatro("c0_", 4 * k, c.regs + C0 + 4 * k);
    quatro("acc_fcr_sa_atraso", 0, c.regs + ACC);
    for (int k = 0; k < 63; k++) quatro("vu", 4 * k, c.regs + 256 + 4 * k);
    return s;
}
std::string Interpretador::desmontar(uint32_t pc, jit::Barramento& b) const {
    char t[32];
    pc &= ~3u;
    std::snprintf(t, sizeof t, ".word %02X%02X%02X%02X", (unsigned)b.espiar(pc + 3) & 255, (unsigned)b.espiar(pc + 2) & 255, (unsigned)b.espiar(pc + 1) & 255, (unsigned)b.espiar(pc) & 255);
    return t;
}
}  // namespace rhemu::ee
