#include "vr4300.hpp"

#include <cmath>
#include <cstring>

#include "../jit/fp_host.hpp"

namespace rhemu::vr4300 {
using jit::Contexto;
using jit::Op;

namespace {
uint64_t g(const uint32_t* r, uint32_t k) { return k ? (uint64_t)r[k + ALTO] << 32 | r[k] : 0; }
void pg(uint32_t* r, uint32_t k, uint64_t v) { if (k) r[k] = (uint32_t)v, r[k + ALTO] = (uint32_t)(v >> 32); }
void par(uint32_t* r, uint32_t k, uint64_t v) { r[k] = (uint32_t)v, r[k + 1] = (uint32_t)(v >> 32); }
uint64_t sx(uint32_t v) { return (uint64_t)(int64_t)(int32_t)v; }

uint32_t aj_excecao(Contexto* c, uint32_t a, uint32_t pc) { return entrar_excecao(*c, a & 0xFF, pc, a >> 8 & 1, a >> 9); }
uint32_t aj_se(Contexto* c, uint32_t cond, uint32_t p) { return cond ? entrar_excecao(*c, p & 2 ? ExcTr : ExcOv, p & ~3u, p & 1) : 0; }
uint32_t aj_mfc0(Contexto* c, uint32_t k, uint32_t) {
    if (k == C0Count) return contador(*c);
    if (k == C0Random) {  // anda sozinho entre Wired e 31
        const uint32_t w = c->regs[C0 + 6] & 31;
        return 31 - c->ciclos % (32 - w);
    }
    return c->regs[C0 + k];
}
uint32_t aj_mtc0(Contexto* c, uint32_t k, uint32_t v) {
    uint32_t* z = c->regs + C0;
    switch (k) {
        case C0Random: case C0BadVAddr: case C0PRId: return 0;
        case C0Count: z[k] = v, c->regs[CONTA_BASE] = c->ciclos; break;
        case C0Compare: z[k] = v, z[C0Cause] &= ~0x8000u; break;
        case C0Cause: z[k] = (z[k] & ~0x300u) | (v & 0x300); break;
        case C0Status: z[k] = v & 0xFFF7FFFF; break;
        case C0Config: z[k] = (z[k] & ~0x0F00800Fu) | (v & 0x0F00800F); break;
        default: z[k] = v;
    }
    if (const Ganchos* h = static_cast<const Ganchos*>(c->usuario); h && h->mudou) h->mudou(h->dono, k);
    return 0;
}
uint32_t aj_eret(Contexto* c, uint32_t, uint32_t) {
    uint32_t* z = c->regs + C0;
    uint32_t alvo;
    if (z[C0Status] & kStERL) alvo = z[C0ErrorEPC], z[C0Status] &= ~kStERL;
    else alvo = z[C0EPC], z[C0Status] &= ~kStEXL;
    c->regs[LL] = 0;
    if (const Ganchos* h = static_cast<const Ganchos*>(c->usuario); h && h->mudou) h->mudou(h->dono, C0Status);
    return (alvo & ~3u) | modo_pc(z[C0Status]);
}
uint32_t aj_tlb(Contexto* c, uint32_t f, uint32_t) {
    if (const Ganchos* h = static_cast<const Ganchos*>(c->usuario); h && h->tlb) h->tlb(h->dono, *c, f);
    return 0;
}
uint32_t aj_longo(Contexto* c, uint32_t i, uint32_t) {
    uint32_t* r = c->regs;
    const uint64_t s = g(r, rs_de(i)), t = g(r, rt_de(i));
    const uint32_t n = (uint32_t)s & 63, rd = rd_de(i);
    switch (fn_de(i)) {
        case 0x14: pg(r, rd, t << n); break;
        case 0x16: pg(r, rd, t >> n); break;
        case 0x17: pg(r, rd, (uint64_t)((int64_t)t >> n)); break;
        case 0x1A: {
            const int32_t a = (int32_t)s, b = (int32_t)t;
            if (!b) par(r, LO, a < 0 ? 1 : ~0ull), par(r, HI, sx((uint32_t)a));
            else if (a == INT32_MIN && b == -1) par(r, LO, sx(0x80000000u)), par(r, HI, 0);
            else par(r, LO, sx((uint32_t)(a / b))), par(r, HI, sx((uint32_t)(a % b)));
            break;
        }
        case 0x1B: {
            const uint32_t a = (uint32_t)s, b = (uint32_t)t;
            par(r, LO, b ? sx(a / b) : ~0ull), par(r, HI, sx(b ? a % b : a));
            break;
        }
        case 0x1C: {
            const __int128 p = (__int128)(int64_t)s * (int64_t)t;
            par(r, LO, (uint64_t)p), par(r, HI, (uint64_t)(p >> 64));
            break;
        }
        case 0x1D: {
            const unsigned __int128 p = (unsigned __int128)s * t;
            par(r, LO, (uint64_t)p), par(r, HI, (uint64_t)(p >> 64));
            break;
        }
        case 0x1E: {
            const int64_t a = (int64_t)s, b = (int64_t)t;
            if (!b) par(r, LO, a < 0 ? 1 : ~0ull), par(r, HI, s);
            else if (a == INT64_MIN && b == -1) par(r, LO, s), par(r, HI, 0);
            else par(r, LO, (uint64_t)(a / b)), par(r, HI, (uint64_t)(a % b));
            break;
        }
        default: par(r, LO, t ? s / t : ~0ull), par(r, HI, t ? s % t : s);
    }
    return 0;
}
uint32_t aj_fp(Contexto* c, uint32_t i, uint32_t) { return conta_fp(*c, i), 0; }
uint32_t aj_ctc1(Contexto* c, uint32_t v, uint32_t) {
    c->regs[FCR31] = v & 0x0183FFFF;
    c->fp_modo = modo_fp(v);
    return 0;
}

double d_de(uint64_t v) { double d; std::memcpy(&d, &v, 8); return d; }
uint64_t de_d(double d) {
    if (std::isnan(d)) return 0x7FF8000000000000ull;
    uint64_t v;
    std::memcpy(&v, &d, 8);
    return v;
}
float s_de(uint32_t v) { float f; std::memcpy(&f, &v, 4); return f; }
uint32_t de_s(float f) {
    if (std::isnan(f)) return jit::kNanPadrao;
    uint32_t v;
    std::memcpy(&v, &f, 4);
    return v;
}
double arredondar(double x, uint32_t modo) {
    switch (modo) {
        case 1: return std::trunc(x);
        case 2: return std::ceil(x);
        case 3: return std::floor(x);
        default: {
            const double f = std::floor(x), d = x - f;
            return d > 0.5 || (d == 0.5 && std::fmod(f, 2) != 0) ? f + 1 : f;
        }
    }
}
}  // namespace

void conta_fp(Contexto& c, uint32_t i) {
    uint32_t* r = c.regs;
    const bool fr = r[C0 + C0Status] & kStFR;
    const uint32_t fmt = rs_de(i), fn = fn_de(i), ft = rt_de(i), fs = rd_de(i), fd = sa_de(i);
    const auto dl = [&](uint32_t k) { const uint32_t z = f64(k, fr); return (uint64_t)r[z + 1] << 32 | r[z]; };
    const auto por_d = [&](uint64_t v) { const uint32_t z = f64(fd, fr); r[z] = (uint32_t)v, r[z + 1] = (uint32_t)(v >> 32); };
    const auto por_s = [&](uint32_t v) { r[f32(fd, fr)] = v; };
    const auto comparar = [&](bool menor, bool igual, bool nan) {
        const bool v = (fn & 4 && menor) || (fn & 2 && igual) || (fn & 1 && nan);
        r[FCR31] = (r[FCR31] & ~(1u << 23)) | (uint32_t)v << 23;
    };
    if (fmt == 16 || fmt == 17) {
        const bool d = fmt == 17;
        volatile double x = d ? d_de(dl(fs)) : s_de(r[f32(fs, fr)]);
        const double y = d ? d_de(dl(ft)) : s_de(r[f32(ft, fr)]);
        volatile float xf = d ? 0 : s_de(r[f32(fs, fr)]);
        const float yf = d ? 0 : s_de(r[f32(ft, fr)]);
        if (fn >= 48) return comparar(x < y, x == y, x != x || y != y);
        switch (fn) {
            case 0: if (d) x = x + y, por_d(de_d(x)); else xf = xf + yf, por_s(de_s(xf)); return;
            case 1: if (d) x = x - y, por_d(de_d(x)); else xf = xf - yf, por_s(de_s(xf)); return;
            case 2: if (d) x = x * y, por_d(de_d(x)); else xf = xf * yf, por_s(de_s(xf)); return;
            case 3: if (d) x = x / y, por_d(de_d(x)); else xf = xf / yf, por_s(de_s(xf)); return;
            case 4: if (d) x = std::sqrt((double)x), por_d(de_d(x)); else xf = std::sqrt((float)xf), por_s(de_s(xf)); return;
            case 5: if (d) por_d(dl(fs) & ~(1ull << 63)); else por_s(r[f32(fs, fr)] & 0x7FFFFFFF); return;
            case 6: if (d || fr) por_d(dl(fs)); else por_s(r[f32(fs, fr)]); return;
            case 7: if (d) por_d(dl(fs) ^ 1ull << 63); else por_s(r[f32(fs, fr)] ^ 0x80000000u); return;
            case 32: if (d) xf = (float)x, por_s(de_s(xf)); return;
            case 33: if (!d) por_d(de_d(x)); return;
            default: break;
        }
        const bool l = fn == 37 || (fn >= 8 && fn < 12);
        if (!l && fn != 36 && !(fn >= 12 && fn < 16)) return;
        const double v = arredondar(x, fn >= 32 ? r[FCR31] & 3 : fn & 3);
        if (l) por_d(v >= -9223372036854775808.0 && v < 9223372036854775808.0 ? (uint64_t)(int64_t)v : 0x7FFFFFFFFFFFFFFFull);
        else por_s(v >= -2147483648.0 && v <= 2147483647.0 ? (uint32_t)(int32_t)v : 0x7FFFFFFFu);
    } else if (fmt == 20 || fmt == 21) {  // W e L
        const int64_t v = fmt == 20 ? (int64_t)(int32_t)r[f32(fs, fr)] : (int64_t)dl(fs);
        if (fn == 32) { volatile float f = (float)v; por_s(de_s(f)); }
        else if (fn == 33) { volatile double f = (double)v; por_d(de_d(f)); }
    }
}

uint32_t falta_contar(const Contexto& c, uint32_t& ciclos) {
    const Ganchos* h = static_cast<const Ganchos*>(c.usuario);
    const uint32_t q = c.ciclos - c.regs[CONTA_BASE];
    if (h && h->conta_meios) {
        ciclos = h->conta_meios & 1 ? q & ~1u : q;
        return (uint32_t)((uint64_t)ciclos * h->conta_meios / 2);
    }
    const uint32_t k = h ? h->desl_conta : 1, d = q >> k;
    ciclos = d << k;
    return d;
}
uint32_t contador(Contexto& c) {
    uint32_t n, d = falta_contar(c, n);
    c.regs[CONTA_BASE] += n;
    return c.regs[C0 + C0Count] += d;
}
uint32_t entrar_excecao(Contexto& c, uint32_t codigo, uint32_t pc, bool bd, uint32_t cop) {
    uint32_t* z = c.regs + C0;
    if (!(z[C0Status] & kStEXL)) {
        z[C0EPC] = (pc & ~3u) - (bd ? 4 : 0);
        z[C0Cause] = (z[C0Cause] & 0x7FFFFFFFu) | (uint32_t)bd << 31;
    }
    z[C0Cause] = (z[C0Cause] & ~0x3000007Cu) | codigo << 2 | cop << 28;
    z[C0Status] |= kStEXL;
    return (z[C0Status] & kStBEV ? 0xBFC00380u : 0x80000180u) | modo_pc(z[C0Status]);
}
uint32_t endereco_errado(Contexto& c, uint32_t end, uint32_t pc, bool escreve, bool no_slot) {
    uint32_t* z = c.regs + C0;
    z[C0BadVAddr] = end, z[4] = (z[4] & 0xFF800000) | (end >> 13 << 4), z[C0EntryHi] = (end & ~0x1FFFu) | (z[C0EntryHi] & 255);
    return entrar_excecao(c, escreve ? ExcAdES : ExcAdEL, pc, no_slot);
}
bool interromper_se_preciso(Contexto& c) {
    const uint32_t s = c.regs[C0 + C0Status];
    if ((s & 7) != 1 || !(s & c.regs[C0 + C0Cause] & 0xFF00) || c.regs[ATRASO]) return false;
    c.pc = entrar_excecao(c, ExcInt, c.pc, false);
    return true;
}
void reiniciar(Contexto& c, uint32_t pc) {
    std::memset(c.regs, 0, sizeof c.regs);
    uint32_t* z = c.regs + C0;
    z[C0Status] = 0x34000000, z[C0PRId] = 0x0B22, z[C0Config] = 0x7006E463, z[C0Random] = 31;
    c.regs[CONTA_BASE] = c.ciclos;
    c.fp_modo = 0;
    c.pc = (pc & ~3u) | modo_pc(z[C0Status]);
}
void instalar_ajudas(Contexto& c) {
    c.ajudas[AjExcecao] = aj_excecao, c.ajudas[AjSeExcecao] = aj_se, c.ajudas[AjMfc0] = aj_mfc0, c.ajudas[AjMtc0] = aj_mtc0;
    c.ajudas[AjEret] = aj_eret, c.ajudas[AjTlb] = aj_tlb, c.ajudas[AjLongo] = aj_longo, c.ajudas[AjFp] = aj_fp, c.ajudas[AjCtc1] = aj_ctc1;
}

}  // namespace rhemu::vr4300
