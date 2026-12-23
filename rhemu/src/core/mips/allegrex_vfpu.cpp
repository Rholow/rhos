// RH-Emu — contas da VFPU do Allegrex (S5): usadas pela referência e, pelas instruções raras, pelo tradutor.
#include <cmath>
#include <cstring>

#include "../jit/fp_host.hpp"
#include "allegrex.hpp"

namespace rhemu::allegrex {
using jit::Contexto;
using jit::fp_conta;
using jit::Op;

namespace {
uint32_t U(float f) { uint32_t v; std::memcpy(&v, &f, 4); return (v & 0x7FFFFFFF) > 0x7F800000 ? jit::kNanPadrao : v; }
float F(uint32_t v) { float f; std::memcpy(&f, &v, 4); return f; }
uint32_t soma(uint32_t a, uint32_t b) { return fp_conta(Op::FSoma, a, b); }
uint32_t sub(uint32_t a, uint32_t b) { return fp_conta(Op::FSub, a, b); }
uint32_t mul(uint32_t a, uint32_t b) { return fp_conta(Op::FMul, a, b); }
uint32_t divi(uint32_t a, uint32_t b) { return fp_conta(Op::FDiv, a, b); }
bool nan_(uint32_t v) { return (v & 0x7FFFFFFF) > 0x7F800000; }
constexpr uint32_t kUm = 0x3F800000u;

void prefixo_st(uint32_t* v, uint32_t p, uint32_t n) {
    if (p == kPfxPadrao) return;
    uint32_t o[4] = {0, 0, 0, 0};
    for (uint32_t k = 0; k < n; k++) o[k] = v[k];
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t s = p >> (2 * k) & 3, ab = p >> (8 + k) & 1, cte = p >> (12 + k) & 1, neg = p >> (16 + k) & 1;
        uint32_t x = cte ? kConstPrefixo[s + 4 * ab] : ab ? o[s] & 0x7FFFFFFF : o[s];
        v[k] = neg ? x ^ 0x80000000u : x;
    }
}
uint32_t satura(uint32_t v, uint32_t modo) {
    if (modo != 1 && modo != 3) return v;
    const float mi = modo == 1 ? 0.0f : -1.0f, x = F(v);
    if (nan_(v)) return v;
    return x <= mi ? U(mi) : x > 1.0f ? kUm : v;  // -0 no modo 0:1 vira +0
}

struct Vet {
    Contexto& c;
    uint32_t i, n;
    uint32_t* v;  // banco da VFPU
    explicit Vet(Contexto& cc, uint32_t ins) : c(cc), i(ins), n(tam_vetor(ins)), v(cc.regs + V0) {}
    void ler(uint32_t* d, uint32_t reg, uint32_t nn) const {
        uint8_t r[4];
        regs_vetor(r, nn, reg);
        for (uint32_t k = 0; k < nn; k++) d[k] = v[r[k]];
    }
    void S(uint32_t* d, uint32_t nn) const { ler(d, i >> 8 & 127, nn); prefixo_st(d, c.regs[PFXS], nn); }
    void T(uint32_t* d, uint32_t nn) const { ler(d, i >> 16 & 127, nn); prefixo_st(d, c.regs[PFXT], nn); }
    void D(const uint32_t* s, uint32_t nn, bool sat = true) const {
        uint8_t r[4];
        regs_vetor(r, nn, i & 127);
        const uint32_t p = c.regs[PFXD];
        for (uint32_t k = 0; k < nn; k++)
            if (!(p >> (8 + k) & 1)) v[r[k]] = sat ? satura(s[k], p >> (2 * k) & 3) : s[k];
    }
};

uint32_t vmin_(uint32_t a, uint32_t b) {
    // A VFPU ordena também NaN e infinito, pelos bits.
    const uint32_t ea = a & 0x7F800000, eb = b & 0x7F800000;
    if (ea == 0x7F800000 || eb == 0x7F800000) {
        const int32_t x = (int32_t)a, y = (int32_t)b;
        return x < 0 && y < 0 ? (x > y ? a : b) : (x < y ? a : b);
    }
    return F(b) < F(a) ? b : a;
}
uint32_t vmax_(uint32_t a, uint32_t b) {
    const uint32_t ea = a & 0x7F800000, eb = b & 0x7F800000;
    if (ea == 0x7F800000 || eb == 0x7F800000) {
        const int32_t x = (int32_t)a, y = (int32_t)b;
        return x < 0 && y < 0 ? (x < y ? a : b) : (x > y ? a : b);
    }
    return F(b) >= F(a) ? b : a;
}
// Seno e cosseno em quadrantes (1 = 90 graus), exatos nos múltiplos de 1.
void sencos(uint32_t a, uint32_t& s, uint32_t& c) {
    double x = F(a);
    if (!std::isfinite(x)) { s = c = jit::kNanPadrao; return; }
    x = std::fmod(x, 4.0);
    if (x < 0) x += 4.0;
    const int q = (int)x;
    const double r = (x - q) * 1.57079632679489661923;
    const double sr = std::sin(r), cr = std::cos(r);
    const double ss[4] = {sr, cr, -sr, -cr}, cc[4] = {cr, -sr, -cr, sr};
    s = U((float)ss[q & 3]);
    c = U((float)cc[q & 3]);
}
uint32_t unaria(uint32_t fn, uint32_t a, uint32_t k, uint32_t reg_d) {
    uint32_t s, c;
    switch (fn) {
        case 0: return a;
        case 1: return a & 0x7FFFFFFF;
        case 2: return a ^ 0x80000000u;
        case 3: return (reg_d & 3) == k ? kUm : 0;
        case 4: return satura(a, 1);
        case 5: return satura(a, 3);
        case 6: return 0;
        case 7: return kUm;
        case 16: return divi(kUm, a);
        case 17: return divi(kUm, fp_conta(Op::FRaiz, a));
        case 18: sencos(a, s, c); return s;
        case 19: sencos(a, s, c); return c;
        case 20: return U((float)std::exp2((double)F(a)));
        case 21: return U((float)std::log2((double)F(a)));
        case 22: return fp_conta(Op::FRaiz, a & 0x7FFFFFFF);
        case 23: return U((float)(std::asin((double)F(a)) / 1.57079632679489661923));
        case 24: return divi(kUm, a) ^ 0x80000000u;
        case 26: sencos(a, s, c); return s ^ 0x80000000u;
        case 28: return U((float)std::exp2(-(double)F(a)));
        default: return 0;
    }
}
uint32_t f2i(uint32_t a, uint32_t esc, uint16_t modo) {
    if (nan_(a)) return 0x7FFFFFFF;
    const double x = (double)F(a) * (double)(1u << esc);
    double r;
    switch (modo) {
        case 1: r = std::trunc(x); break;
        case 2: r = std::ceil(x); break;
        case 3: r = std::floor(x); break;
        default: {
            r = std::floor(x);
            const double d = x - r;
            if (d > 0.5 || (d == 0.5 && std::fmod(r, 2.0) != 0)) r += 1;
        }
    }
    if (r >= 2147483647.0) return 0x7FFFFFFF;
    if (r <= -2147483648.0) return 0x80000000u;
    return (uint32_t)(int32_t)r;
}
bool compara(uint32_t cond, uint32_t s, uint32_t t) {
    switch (cond) {
        case 0: return false;
        case 1: return F(s) == F(t);
        case 2: return F(s) < F(t);
        case 3: return F(s) <= F(t);
        case 4: return true;
        case 5: return F(s) != F(t);
        case 6: return F(s) >= F(t);
        case 7: return F(s) > F(t);
        case 8: return (s & 0x7FFFFFFF) == 0;
        case 9: return nan_(s);
        case 10: return (s & 0x7FFFFFFF) == 0x7F800000;
        case 11: return (s & 0x7F800000) == 0x7F800000;
        case 12: return (s & 0x7FFFFFFF) != 0;
        case 13: return !nan_(s);
        case 14: return (s & 0x7FFFFFFF) != 0x7F800000;
        default: return (s & 0x7F800000) != 0x7F800000;
    }
}
uint32_t aleatorio(Contexto& c) {  // vrndi: gerador simples guardado em RCX (o do PSP não é público)
    uint32_t& x = c.regs[VCTRL + 8];
    x = x * 1664525u + 1013904223u;
    return x ^ x >> 15;
}
}  // namespace

const uint32_t kConstPrefixo[8] = {0, 0x3F800000, 0x40000000, 0x3F000000, 0x40400000, 0x3EAAAAAB, 0x3E800000, 0x3E2AAAAB};
const uint32_t kConstVcst[32] = {
    0x00000000, 0x7F7FFFFF, 0x3FB504F3, 0x3F3504F3, 0x3F906EBB, 0x3F22F983, 0x3EA2F983, 0x3F490FDB, 0x3FC90FDB, 0x40490FDB,
    0x402DF854, 0x3FB8AA3B, 0x3EDE5BD9, 0x3F317218, 0x40135D8E, 0x40C90FDB, 0x3F060A92, 0x3E9A209B, 0x40549A78, 0x3F5DB3D7,
};

void regs_vetor(uint8_t* r, uint32_t n, uint32_t v) {
    const uint32_t m = (v >> 2 & 7) * 4, col = v & 3;
    uint32_t t = v >> 5 & 1, lin = 0;
    if (n == 1) t = 0, lin = v >> 5 & 3;
    else if (n == 3) lin = v >> 6 & 1;
    else lin = v >> 5 & 2;
    for (uint32_t k = 0; k < n; k++) {
        const uint32_t l = (lin + k) & 3;
        r[k] = (uint8_t)(t ? m + l + col * 32 : m + col + l * 32);
    }
}
void regs_matriz(uint8_t* r, uint32_t n, uint32_t v) {
    const uint32_t m = (v >> 2 & 7) * 4, col = v & 3, t = v >> 5 & 1;
    const uint32_t lin = n == 3 ? v >> 6 & 1 : v >> 5 & 2;
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t j = 0; j < n; j++) {
            const uint32_t a = (lin + i) & 3, b = (col + j) & 3;
            r[j * 4 + i] = (uint8_t)(t ? m + a + b * 32 : m + b + a * 32);
        }
}

uint32_t meio_para_float(uint32_t h) {
    const uint32_t s = (h & 0x8000) << 16, e = h >> 10 & 31, m = h & 0x3FF;
    if (e == 31) return s | 0x7F800000 | m;
    if (e) return s | (e + 112) << 23 | m << 13;
    if (!m) return s;
    int k = 0;
    uint32_t x = m;
    while (!(x & 0x400)) x <<= 1, k++;
    return s | (uint32_t)(113 - k) << 23 | (x & 0x3FF) << 13;
}
uint32_t float_para_meio(uint32_t f) {
    const uint32_t s = f >> 16 & 0x8000;
    const int32_t e = (int32_t)(f >> 23 & 255) - 112;
    const uint32_t m = f & 0x7FFFFF;
    if ((f >> 23 & 255) == 255) return s | 0x7C00 | (m & 0x3FF);
    if (e >= 31) return s | 0x7C00;
    if (e > 0) return s | (uint32_t)e << 10 | m >> 13;
    if (e < -10) return s;
    return s | (m | 0x800000) >> (14 - e);
}

bool vfpu_come_prefixo(uint32_t i) {
    const uint32_t op = op_de(i);
    if (op == 0x37) return (i >> 24 & 3) == 3;  // viim/vfim usam o D; vpfx* não
    if (op == 0x18 || op == 0x19 || op == 0x1B || op == 0x34 || op == 0x3C) return true;
    return false;
}

bool vfpu(Contexto& c, uint32_t i) {
    const uint32_t op = op_de(i);
    Vet x(c, i);
    const uint32_t n = x.n;
    uint32_t* v = x.v;
    uint32_t s[4] = {}, t[4] = {}, d[4] = {};
    bool ok = true;
    if (op == 0x37) {
        const uint32_t q = i >> 24 & 3;
        if (q < 3) {
            c.regs[PFXS + q] = i & 0xFFFFF;
            c.regs[PFX_SUJO] = c.regs[PFXS] != kPfxPadrao || c.regs[PFXT] != kPfxPadrao || c.regs[PFXD] != 0;
            return true;
        }
        d[0] = i >> 23 & 1 ? meio_para_float(i & 0xFFFF) : fp_conta(Op::FDeInt, imm_s(i));
        const uint32_t alvo = i >> 16 & 127;
        if (!(c.regs[PFXD] >> 8 & 1)) v[alvo] = satura(d[0], c.regs[PFXD] & 3);
    } else if (op == 0x18 || op == 0x19 || op == 0x1B) {
        const uint32_t fn = i >> 23 & 7;
        x.S(s, n);
        if (op == 0x19 && fn == 2) {  // vscl: T é um elemento só
            uint32_t pt = c.regs[PFXT];
            uint32_t e[4] = {v[i >> 16 & 127], 0, 0, 0};
            const uint32_t sel = pt & 3;
            uint32_t z = pt >> 12 & 1 ? kConstPrefixo[sel + 4 * (pt >> 8 & 1)] : e[sel];
            if (!(pt >> 12 & 1) && (pt >> 8 & 1)) z &= 0x7FFFFFFF;
            if (pt >> 16 & 1) z ^= 0x80000000u;
            for (uint32_t k = 0; k < n; k++) d[k] = mul(s[k], z);
            x.D(d, n);
        } else {
            x.T(t, n);
            uint32_t nd = n;
            if (op == 0x18) {
                for (uint32_t k = 0; k < n; k++) switch (fn) {
                    case 0: d[k] = soma(s[k], t[k]); break;
                    case 1: d[k] = sub(s[k], t[k]); break;
                    case 2: {  // vsbn: troca o expoente pelo inteiro de T
                        const uint32_t e = s[k] >> 23 & 255;
                        d[k] = e == 0 || e == 255 ? s[k] : (s[k] & 0x807FFFFF) | ((t[k] + 127) & 255) << 23;
                        break;
                    }
                    case 7: d[k] = divi(s[k], t[k]); break;
                    default: ok = false;
                }
            } else if (op == 0x19) {
                switch (fn) {
                    case 0: for (uint32_t k = 0; k < n; k++) d[k] = mul(s[k], t[k]); break;
                    case 1:
                        d[0] = mul(s[0], t[0]);
                        for (uint32_t k = 1; k < n; k++) d[0] = soma(d[0], mul(s[k], t[k]));
                        nd = 1;
                        break;
                    case 4:  // vhdp: o último de S vale 1
                        d[0] = n == 1 ? t[0] : mul(s[0], t[0]);
                        for (uint32_t k = 1; k < n; k++) d[0] = soma(d[0], k == n - 1 ? t[k] : mul(s[k], t[k]));
                        nd = 1;
                        break;
                    case 5:  // vcrs.t: metade do produto vetorial
                        d[0] = mul(s[1], t[2]), d[1] = mul(s[2], t[0]), d[2] = mul(s[0], t[1]);
                        break;
                    case 6: d[0] = sub(mul(s[0], t[1]), mul(s[1], t[0])); nd = 1; break;
                    default: ok = false;
                }
            } else {
                switch (fn) {
                    case 0: {
                        uint32_t cc = c.regs[VCC] & 0x3F, algum = 0, todos = 1;
                        for (uint32_t k = 0; k < n; k++) {
                            const uint32_t r = compara(i & 15, s[k], t[k]);
                            cc = (cc & ~(1u << k)) | r << k;
                            algum |= r, todos &= r;
                        }
                        c.regs[VCC] = (cc & 0xF) | algum << 4 | todos << 5;
                        nd = 0;
                        break;
                    }
                    case 2: for (uint32_t k = 0; k < n; k++) d[k] = vmin_(s[k], t[k]); break;
                    case 3: for (uint32_t k = 0; k < n; k++) d[k] = vmax_(s[k], t[k]); break;
                    case 5:
                        for (uint32_t k = 0; k < n; k++) {
                            const float a = F(s[k]), b = F(t[k]);
                            d[k] = a > b ? kUm : a < b ? 0xBF800000u : 0;
                        }
                        break;
                    case 6: for (uint32_t k = 0; k < n; k++) d[k] = F(s[k]) >= F(t[k]) ? kUm : 0; break;
                    case 7: for (uint32_t k = 0; k < n; k++) d[k] = F(s[k]) < F(t[k]) ? kUm : 0; break;
                    default: ok = false;
                }
            }
            if (nd && ok) x.D(d, nd);
        }
    } else if (op == 0x34) {
        const uint32_t g = i >> 21 & 31, fn = i >> 16 & 31;
        if (g == 0) {
            const bool sem_s = fn == 3 || fn == 6 || fn == 7;
            if (!sem_s) x.S(s, n);
            uint8_t rd[4];
            regs_vetor(rd, n, i & 127);
            if (fn == 25 || fn == 27 || (fn >= 8 && fn < 16) || fn > 28) ok = false;
            for (uint32_t k = 0; k < n && ok; k++) d[k] = unaria(fn, s[k], k, i);
            if (ok) x.D(d, n);
        } else if (g == 1) {
            uint32_t nd = n;
            x.S(s, n);
            switch (fn) {
                case 0: c.regs[VCTRL + 8] = s[0]; nd = 0; break;
                case 1: for (uint32_t k = 0; k < n; k++) d[k] = aleatorio(c); break;
                case 2: for (uint32_t k = 0; k < n; k++) d[k] = kUm | aleatorio(c) >> 9; break;
                case 3: for (uint32_t k = 0; k < n; k++) d[k] = 0x40000000u | aleatorio(c) >> 9; break;
                case 18:  // vf2h
                    for (uint32_t k = 0; k < (n + 1) / 2; k++) d[k] = float_para_meio(s[2 * k]) | float_para_meio(s[2 * k + 1]) << 16;
                    nd = (n + 1) / 2;
                    break;
                case 19: {  // vh2f
                    const uint32_t o[2] = {s[0], s[1]};
                    for (uint32_t k = 0; k < (n == 1 ? 1u : 2u); k++) d[2 * k] = meio_para_float(o[k] & 0xFFFF), d[2 * k + 1] = meio_para_float(o[k] >> 16);
                    nd = n == 1 ? 2 : 4;
                    break;
                }
                case 22:  // vsbz
                    for (uint32_t k = 0; k < n; k++) d[k] = (s[k] & 0x7F800000) && (s[k] & 0x7F800000) != 0x7F800000 ? (s[k] & 0x807FFFFF) | kUm : s[k];
                    break;
                case 23:  // vlgb
                    for (uint32_t k = 0; k < n; k++) {
                        const int32_t e = (int32_t)(s[k] >> 23 & 255);
                        d[k] = e == 255 ? s[k] : e == 0 ? 0xFF800000u : fp_conta(Op::FDeInt, (uint32_t)(e - 127));
                    }
                    break;
                case 24: for (uint32_t k = 0; k < 4; k++) d[k] = (s[0] >> (8 * k) & 255) * 0x01010101u >> 1; nd = 4; break;
                case 25: for (uint32_t k = 0; k < 4; k++) d[k] = (s[0] >> (8 * k) & 255) << 24; nd = 4; break;
                case 26: case 27: {
                    const uint32_t o[2] = {s[0], s[1]}, sh = fn == 26 ? 1 : 0;
                    for (uint32_t k = 0; k < (n == 1 ? 1u : 2u); k++) d[2 * k] = (o[k] << 16) >> sh, d[2 * k + 1] = (o[k] & 0xFFFF0000u) >> sh;
                    nd = n == 1 ? 2 : 4;
                    break;
                }
                case 28: {
                    uint32_t r = 0;
                    for (uint32_t k = 0; k < 4; k++) r |= ((int32_t)s[k] < 0 ? 0 : s[k] >> 23) << (8 * k);
                    d[0] = r, nd = 1;
                    break;
                }
                case 29: {
                    uint32_t r = 0;
                    for (uint32_t k = 0; k < 4; k++) r |= s[k] >> 24 << (8 * k);
                    d[0] = r, nd = 1;
                    break;
                }
                case 30:
                    for (uint32_t k = 0; k < (n + 1) / 2; k++) {
                        const uint32_t a = (int32_t)s[2 * k] < 0 ? 0 : s[2 * k] >> 15, b = (int32_t)s[2 * k + 1] < 0 ? 0 : s[2 * k + 1] >> 15;
                        d[k] = a | b << 16;
                    }
                    nd = (n + 1) / 2;
                    break;
                case 31:
                    for (uint32_t k = 0; k < (n + 1) / 2; k++) d[k] = s[2 * k] >> 16 | (s[2 * k + 1] & 0xFFFF0000u);
                    nd = (n + 1) / 2;
                    break;
                default: ok = false;
            }
            if (nd && ok) x.D(d, nd, fn == 18 || fn == 19 || fn == 22 || fn == 23 || (fn >= 1 && fn <= 3));
        } else if (g == 2) {
            uint32_t nd = n;
            if (fn == 16) {  // vmfvc
                v[i & 127] = (i >> 8 & 127) < 16 ? c.regs[VCTRL + (i >> 8 & 15)] : 0;
                nd = 0;
            } else if (fn == 17) {  // vmtvc
                if ((i & 127) < 16) c.regs[VCTRL + (i & 15)] = v[i >> 8 & 127];
                nd = 0;
                c.regs[PFXS] = c.regs[PFXT] = kPfxPadrao, c.regs[PFXD] = 0, c.regs[PFX_SUJO] = 0;
                return true;
            } else {
                x.S(s, n);
                switch (fn) {
                    case 0: d[0] = vmin_(s[0], s[1]), d[1] = vmax_(s[0], s[1]), d[2] = vmin_(s[2], s[3]), d[3] = vmax_(s[2], s[3]); break;
                    case 1: d[0] = vmin_(s[0], s[3]), d[1] = vmin_(s[1], s[2]), d[2] = vmax_(s[1], s[2]), d[3] = vmax_(s[0], s[3]); break;
                    case 2:
                        d[0] = soma(s[0], s[1]), d[1] = sub(s[0], s[1]);
                        if (n == 4) d[2] = soma(s[2], s[3]), d[3] = sub(s[2], s[3]);
                        break;
                    case 3: d[0] = soma(s[0], s[2]), d[1] = soma(s[1], s[3]), d[2] = sub(s[0], s[2]), d[3] = sub(s[1], s[3]); break;
                    case 4: for (uint32_t k = 0; k < n; k++) d[k] = sub(kUm, s[k]); break;
                    case 5:
                        for (uint32_t k = 0; k < (n == 1 ? 1u : 2u); k++) d[2 * k] = satura(sub(kUm, s[k]), 1), d[2 * k + 1] = satura(s[k], 1);
                        nd = n == 1 ? 2 : 4;
                        break;
                    case 6: case 7:
                        d[0] = s[0];
                        for (uint32_t k = 1; k < n; k++) d[0] = soma(d[0], s[k]);
                        if (fn == 7) d[0] = divi(d[0], fp_conta(Op::FDeInt, n));
                        nd = 1;
                        break;
                    case 8: d[0] = vmax_(s[0], s[1]), d[1] = vmin_(s[0], s[1]), d[2] = vmax_(s[2], s[3]), d[3] = vmin_(s[2], s[3]); break;
                    case 9: d[0] = vmax_(s[0], s[3]), d[1] = vmax_(s[1], s[2]), d[2] = vmin_(s[1], s[2]), d[3] = vmin_(s[0], s[3]); break;
                    case 10:
                        for (uint32_t k = 0; k < n; k++) d[k] = (s[k] & 0x7FFFFFFF) == 0 ? 0 : (s[k] & 0x80000000u) | kUm;
                        break;
                    case 25: case 26: case 27: {
                        auto cor = [&](uint32_t a) -> uint32_t {
                            const uint32_t r = a & 255, gg = a >> 8 & 255, b = a >> 16 & 255, al = a >> 24;
                            if (fn == 25) return (al >> 4) << 12 | (b >> 4) << 8 | (gg >> 4) << 4 | r >> 4;
                            if (fn == 26) return (al >> 7) << 15 | (b >> 3) << 10 | (gg >> 3) << 5 | r >> 3;
                            return (b >> 3) << 11 | (gg >> 2) << 5 | r >> 3;
                        };
                        d[0] = cor(s[0]) | cor(s[1]) << 16, d[1] = cor(s[2]) | cor(s[3]) << 16;
                        nd = 2;
                        break;
                    }
                    default: ok = false;
                }
                if (nd && ok) x.D(d, nd, fn < 25);
            }
        } else if (g == 3) {
            for (uint32_t k = 0; k < n; k++) d[k] = kConstVcst[fn];
            x.D(d, n);
        } else if (g >= 16 && g < 20) {
            static constexpr uint16_t modo[4] = {0, 1, 2, 3};
            x.S(s, n);
            for (uint32_t k = 0; k < n; k++) d[k] = f2i(s[k], fn, modo[g - 16]);
            x.D(d, n, false);
        } else if (g == 20) {
            x.S(s, n);
            for (uint32_t k = 0; k < n; k++) d[k] = mul(fp_conta(Op::FDeInt, s[k]), (127 - fn) << 23);
            x.D(d, n);
        } else if (g == 21) {
            const uint32_t tf = i >> 19 & 3, cc = c.regs[VCC], b = fn & 7;
            x.S(s, n);
            x.ler(d, i & 127, n);
            for (uint32_t k = 0; k < n; k++) {
                const uint32_t bit = b < 6 ? cc >> b & 1 : b == 6 ? cc >> k & 1 : 0;
                if (b < 7 && bit == (tf ^ 1)) d[k] = s[k];
            }
            x.D(d, n);
        } else if (g >= 24) {  // vwbn: resto da divisão pelo período 2^k
            const int32_t e = (int32_t)(i >> 16 & 255);
            x.S(s, n);
            for (uint32_t k = 0; k < n; k++) {
                const int32_t es = (int32_t)(s[k] >> 23 & 255);
                uint64_t m = (s[k] & 0x7FFFFF) | 0x800000;
                if (es == 255 || es == 0) { d[k] = s[k]; continue; }
                const int32_t dif = es - e;
                if (dif > 0) m = dif > 31 ? 0 : (m << dif) & 0xFFFFFF;
                else m = -dif > 31 ? 0 : m >> -dif;
                d[k] = (s[k] & 0x80000000u) | (uint32_t)e << 23 | (uint32_t)(m & 0x7FFFFF);
            }
            x.D(d, n);
        } else ok = false;
    } else if (op == 0x3C) {
        const uint32_t g = i >> 21 & 31, vd = i & 127, vs = i >> 8 & 127, vt = i >> 16 & 127;
        uint8_t rs[16], rt[16], rd[16];
        if (g < 4 && n > 1) {  // vmmul: o S vem transposto
            regs_matriz(rs, n, vs), regs_matriz(rt, n, vt), regs_matriz(rd, n, vd);
            uint32_t r[16];
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) {
                    uint32_t z = mul(v[rs[b * 4]], v[rt[a * 4]]);
                    for (uint32_t k = 1; k < n; k++) z = soma(z, mul(v[rs[b * 4 + k]], v[rt[a * 4 + k]]));
                    r[a * 4 + b] = z;
                }
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) v[rd[a * 4 + b]] = r[a * 4 + b];
        } else if (g >= 4 && g < 16) {  // vtfm/vhtfm: o lado vem do grupo; o tamanho diz se é homogênea
            const uint32_t lado = g / 4 + 1, nt = n;
            uint32_t w[4] = {0, 0, 0, 0};
            regs_matriz(rs, lado, vs);
            x.ler(w, vt, nt < lado ? nt : lado);
            if (nt < lado) for (uint32_t k = nt; k < lado; k++) w[k] = kUm;
            const bool hom = nt < lado;
            for (uint32_t a = 0; a < lado; a++) {
                uint32_t z = mul(v[rs[a * 4]], w[0]);
                for (uint32_t k = 1; k < lado; k++) z = soma(z, hom && k == lado - 1 ? v[rs[a * 4 + k]] : mul(v[rs[a * 4 + k]], w[k]));
                d[a] = z;
            }
            uint8_t r[4];
            regs_vetor(r, lado, vd);
            for (uint32_t k = 0; k < lado; k++) v[r[k]] = d[k];
        } else if (g >= 16 && g < 20 && n > 1) {
            regs_matriz(rs, n, vs), regs_matriz(rd, n, vd);
            const uint32_t e = v[vt];
            uint32_t r[16];
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) r[a * 4 + b] = mul(v[rs[a * 4 + b]], e);
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) v[rd[a * 4 + b]] = r[a * 4 + b];
        } else if (g >= 20 && g < 24 && n == 3) {
            x.ler(s, vs, 3), x.ler(t, vt, 3);
            d[0] = sub(mul(s[1], t[2]), mul(s[2], t[1]));
            d[1] = sub(mul(s[2], t[0]), mul(s[0], t[2]));
            d[2] = sub(mul(s[0], t[1]), mul(s[1], t[0]));
            uint8_t r[4];
            regs_vetor(r, 3, vd);
            for (uint32_t k = 0; k < 3; k++) v[r[k]] = d[k];
        } else if (g >= 20 && g < 24 && n == 4) {
            x.ler(s, vs, 4), x.ler(t, vt, 4);
            d[0] = soma(sub(soma(mul(s[0], t[3]), mul(s[1], t[2])), mul(s[2], t[1])), mul(s[3], t[0]));
            d[1] = soma(soma(sub(mul(s[1], t[3]), mul(s[0], t[2])), mul(s[2], t[0])), mul(s[3], t[1]));
            d[2] = soma(soma(sub(mul(s[0], t[1]), mul(s[1], t[0])), mul(s[2], t[3])), mul(s[3], t[2]));
            d[3] = sub(sub(sub(mul(s[3], t[3]), mul(s[0], t[0])), mul(s[1], t[1])), mul(s[2], t[2]));
            uint8_t r[4];
            regs_vetor(r, 4, vd);
            for (uint32_t k = 0; k < 4; k++) v[r[k]] = d[k];
        } else if (g == 28 && n > 1) {
            const uint32_t fn = i >> 16 & 31;
            regs_matriz(rd, n, vd);
            if (fn == 0) regs_matriz(rs, n, vs);
            else if (fn != 3 && fn != 6 && fn != 7) ok = false;
            uint32_t r[16];
            for (uint32_t a = 0; a < n; a++)
                for (uint32_t b = 0; b < n; b++) r[a * 4 + b] = fn == 0 ? v[rs[a * 4 + b]] : fn == 3 ? (a == b ? kUm : 0) : fn == 6 ? 0 : kUm;
            for (uint32_t a = 0; a < n && ok; a++)
                for (uint32_t b = 0; b < n; b++) v[rd[a * 4 + b]] = r[a * 4 + b];
        } else if (g == 29) {  // vrot
            uint32_t sen, cs;
            const uint32_t im = i >> 16 & 31, ps = im >> 2 & 3, pc = im & 3;
            sencos(v[vs], sen, cs);
            if (im & 16) sen ^= 0x80000000u;
            for (uint32_t k = 0; k < n; k++) d[k] = ps == pc ? sen : 0;
            d[ps] = sen;
            d[pc] = cs;
            uint8_t r[4];
            regs_vetor(r, n, vd);
            for (uint32_t k = 0; k < n; k++) v[r[k]] = d[k];
        } else ok = false;
    } else return false;
    c.regs[PFXS] = c.regs[PFXT] = kPfxPadrao;
    c.regs[PFXD] = 0;
    c.regs[PFX_SUJO] = 0;
    return ok;
}

}  // namespace rhemu::allegrex
