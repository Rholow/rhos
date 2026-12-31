#include "vu.hpp"

#include <bit>

#include "conta_ps2.hpp"

#include <algorithm>
#include <cstring>

#include "../jit/fp_host.hpp"
#include "../jit/vetor.hpp"
#include "../mips/ee.hpp"

namespace rhemu::vu {
using jit::Contexto;
using jit::Op;

namespace {
constexpr uint8_t kXyz = 14;
// Índice "SPECIAL2" (bits 6-10 e 0-1), comum ao microcódigo e ao COP2.
Sup especial_sup(uint32_t n, Sup s) {
    s.fd = 0;
    const auto acc = [&](S op, uint8_t origem, uint8_t k = 0) { s.op = op, s.origem = origem, s.k = k, s.acc = true; };
    const uint8_t bc = n & 3;
    if (n < 0x10) { static const S o[4] = {S::Soma, S::Sub, S::Madd, S::Msub}; acc(o[n >> 2], 1, bc); return s; }
    static const uint8_t frac[4] = {0, 4, 12, 15};
    switch (n) {
        case 0x10: case 0x11: case 0x12: case 0x13: s.op = S::Itof, s.k = frac[bc], s.fd = s.ft; break;
        case 0x14: case 0x15: case 0x16: case 0x17: s.op = S::Ftoi, s.k = frac[bc], s.fd = s.ft; break;
        case 0x18: case 0x19: case 0x1A: case 0x1B: acc(S::Mul, 1, bc); break;
        case 0x1C: acc(S::Mul, 2); break;
        case 0x1D: s.op = S::Abs, s.fd = s.ft; break;
        case 0x1E: acc(S::Mul, 3); break;
        case 0x1F: s.op = S::Clip; break;
        case 0x20: acc(S::Soma, 2); break;
        case 0x21: acc(S::Madd, 2); break;
        case 0x22: acc(S::Soma, 3); break;
        case 0x23: acc(S::Madd, 3); break;
        case 0x24: acc(S::Sub, 2); break;
        case 0x25: acc(S::Msub, 2); break;
        case 0x26: acc(S::Sub, 3); break;
        case 0x27: acc(S::Msub, 3); break;
        case 0x28: acc(S::Soma, 0); break;
        case 0x29: acc(S::Madd, 0); break;
        case 0x2A: acc(S::Mul, 0); break;
        case 0x2C: acc(S::Sub, 0); break;
        case 0x2D: acc(S::Msub, 0); break;
        case 0x2E: acc(S::OpMula, 0), s.dest = kXyz; break;
        case 0x2F: case 0x30: s.op = S::Nop; break;
        default: s.op = S::Ruim;
    }
    return s;
}
Inf especial_inf(uint32_t n, Inf f) {
    switch (n) {
        case 0x30: f.op = L::Move; break;
        case 0x31: f.op = L::Mr32; break;
        case 0x34: f.op = L::Lqi; break;
        case 0x35: f.op = L::Sqi; break;
        case 0x36: f.op = L::Lqd; break;
        case 0x37: f.op = L::Sqd; break;
        case 0x38: f.op = L::Div; break;
        case 0x39: f.op = L::Sqrt; break;
        case 0x3A: f.op = L::Rsqrt; break;
        case 0x3B: f.op = L::Waitq; break;
        case 0x3C: f.op = L::Mtir; break;
        case 0x3D: f.op = L::Mfir; break;
        case 0x3E: f.op = L::Ilwr; break;
        case 0x3F: f.op = L::Iswr; break;
        case 0x40: f.op = L::Rnext; break;
        case 0x41: f.op = L::Rget; break;
        case 0x42: f.op = L::Rinit; break;
        case 0x43: f.op = L::Rxor; break;
        case 0x64: f.op = L::Mfp; break;
        case 0x68: f.op = L::Xtop; break;
        case 0x69: f.op = L::Xitop; break;
        case 0x6C: f.op = L::Xgkick; break;
        case 0x70: f.op = L::Esadd; break;
        case 0x71: f.op = L::Ersadd; break;
        case 0x72: f.op = L::Eleng; break;
        case 0x73: f.op = L::Erleng; break;
        case 0x74: f.op = L::Eatanxy; break;
        case 0x75: f.op = L::Eatanxz; break;
        case 0x76: f.op = L::Esum; break;
        case 0x78: f.op = L::Esqrt; break;
        case 0x79: f.op = L::Ersqrt; break;
        case 0x7A: f.op = L::Ercpr; break;
        case 0x7B: f.op = L::Waitp; break;
        case 0x7C: f.op = L::Esin; break;
        case 0x7D: f.op = L::Eatan; break;
        case 0x7E: f.op = L::Eexp; break;
        default: f.op = L::Ruim;
    }
    return f;
}
Inf inteiros(uint32_t i, Inf f) {
    switch (i & 63) {
        case 0x30: f.op = L::Iadd; break;
        case 0x31: f.op = L::Isub; break;
        case 0x32: f.op = L::Iaddiu, f.imm = (int32_t)(f.id << 27) >> 27; break;
        case 0x34: f.op = L::Iand; break;
        case 0x35: f.op = L::Ior; break;
        default: f.op = L::Ruim;
    }
    return f;
}
Inf campos(uint32_t i) {
    Inf f;
    f.dest = i >> 21 & 15, f.it = i >> 16 & 31, f.is = i >> 11 & 31, f.id = i >> 6 & 31;
    f.fsf = i >> 21 & 3, f.ftf = i >> 23 & 3;
    return f;
}
uint32_t indice2(uint32_t i) { return (i >> 4 & 0x7C) | (i & 3); }
}  // namespace

Sup decod_sup(uint32_t i) {
    Sup s;
    s.dest = i >> 21 & 15, s.ft = i >> 16 & 31, s.fs = i >> 11 & 31, s.fd = i >> 6 & 31;
    const uint32_t f = i & 63;
    if (f >= 0x3C) return especial_sup(indice2(i), s);
    static const S bc[7] = {S::Soma, S::Sub, S::Madd, S::Msub, S::Max, S::Mini, S::Mul};
    if (f < 0x1C) { s.op = bc[f >> 2], s.origem = 1, s.k = f & 3; return s; }
    static const struct { S op; uint8_t origem; } resto[20] = {
        {S::Mul, 2}, {S::Max, 3}, {S::Mul, 3}, {S::Mini, 3}, {S::Soma, 2}, {S::Madd, 2}, {S::Soma, 3}, {S::Madd, 3},
        {S::Sub, 2}, {S::Msub, 2}, {S::Sub, 3}, {S::Msub, 3}, {S::Soma, 0}, {S::Madd, 0}, {S::Mul, 0}, {S::Max, 0},
        {S::Sub, 0}, {S::Msub, 0}, {S::OpMsub, 0}, {S::Mini, 0}};
    if (f < 0x30) {
        s.op = resto[f - 0x1C].op, s.origem = resto[f - 0x1C].origem;
        if (s.op == S::OpMsub) s.dest = kXyz;
        return s;
    }
    s.op = S::Ruim;
    return s;
}
Inf decod_inf(uint32_t i) {
    Inf f = campos(i);
    const int32_t imm11 = (int32_t)(i << 21) >> 21;
    const uint32_t imm15 = (i >> 10 & 0x7800) | (i & 0x7FF), imm12 = (i >> 10 & 0x800) | (i & 0x7FF);
    const auto por = [&](L op, int32_t v) { f.op = op, f.imm = v; };
    switch (i >> 25) {
        case 0x00: por(L::Lq, imm11); break;
        case 0x01: por(L::Sq, imm11); break;
        case 0x04: por(L::Ilw, imm11); break;
        case 0x05: por(L::Isw, imm11); break;
        case 0x08: por(L::Iaddiu, (int32_t)imm15); break;
        case 0x09: por(L::Iaddiu, -(int32_t)imm15); break;
        case 0x10: por(L::Fceq, i & 0xFFFFFF); break;
        case 0x11: por(L::Fcset, i & 0xFFFFFF); break;
        case 0x12: por(L::Fcand, i & 0xFFFFFF); break;
        case 0x13: por(L::Fcor, i & 0xFFFFFF); break;
        case 0x14: por(L::Fseq, (int32_t)imm12); break;
        case 0x15: por(L::Fsset, (int32_t)imm12); break;
        case 0x16: por(L::Fsand, (int32_t)imm12); break;
        case 0x17: por(L::Fsor, (int32_t)imm12); break;
        case 0x18: f.op = L::Fmeq; break;
        case 0x1A: f.op = L::Fmand; break;
        case 0x1B: f.op = L::Fmor; break;
        case 0x1C: f.op = L::Fcget; break;
        case 0x20: por(L::B, imm11); break;
        case 0x21: por(L::Bal, imm11); break;
        case 0x24: f.op = L::Jr; break;
        case 0x25: f.op = L::Jalr; break;
        case 0x28: por(L::Ibeq, imm11); break;
        case 0x29: por(L::Ibne, imm11); break;
        case 0x2C: por(L::Ibltz, imm11); break;
        case 0x2D: por(L::Ibgtz, imm11); break;
        case 0x2E: por(L::Iblez, imm11); break;
        case 0x2F: por(L::Ibgez, imm11); break;
        case 0x40: return (i & 63) >= 0x3C ? especial_inf(indice2(i), f) : inteiros(i, f);
        default: f.op = L::Ruim;
    }
    return f;
}
Inf decod_macro_inf(uint32_t i) {
    const Inf f = campos(i);
    if ((i & 63) >= 0x3C) return indice2(i) >= 0x31 || indice2(i) == 0x30 ? especial_inf(indice2(i), f) : Inf{L::Ruim};
    return inteiros(i, f);
}
int latencia_efu(L o) {
    switch (o) {
        case L::Esadd: return 11;
        case L::Ersadd: case L::Eleng: case L::Ersqrt: return 18;
        case L::Erleng: return 24;
        case L::Eatanxy: case L::Eatanxz: case L::Eatan: return 54;
        case L::Esum: case L::Ercpr: case L::Esqrt: return 12;
        case L::Esin: return 29;
        case L::Eexp: return 44;
        default: return 0;
    }
}
Uso uso_do_par(const Sup& s, const Inf& f) {
    Uso u;
    if (s.op == S::OpMula || s.op == S::OpMsub) u.vf(s.fs, kXyz), u.vf(s.ft, kXyz);
    else if (s.op == S::Clip) u.vf(s.fs, kXyz), u.vf(s.ft, 1);
    else if (s.op == S::Itof || s.op == S::Ftoi || s.op == S::Abs) u.vf(s.fs, s.dest);
    else if (s.op != S::Nop && s.op != S::Ruim) {
        u.vf(s.fs, s.dest);
        if (s.origem == 0) u.vf(s.ft, s.dest);
        else if (s.origem == 1) u.vf(s.ft, (uint8_t)(8 >> s.k));
    }
    const auto le = [&](uint32_t r) { u.le_vi |= (uint16_t)(1u << (r & 15)); };
    const auto esc = [&](uint32_t r) { u.esc_vi |= (uint16_t)(1u << (r & 15)); };
    const uint8_t sf = (uint8_t)(8 >> f.fsf), tf = (uint8_t)(8 >> f.ftf);
    switch (f.op) {
        case L::Lq: case L::Ilw: case L::Ilwr: le(f.is); if (f.op != L::Lq) esc(f.it); break;
        case L::Lqi: case L::Lqd: le(f.is), esc(f.is); break;
        case L::Sq: u.vf(f.is, f.dest), le(f.it); break;
        case L::Sqi: case L::Sqd: u.vf(f.is, f.dest), le(f.it), esc(f.it); break;
        case L::Isw: case L::Iswr: le(f.is), le(f.it); break;
        case L::Iaddiu: le(f.is), esc(f.it); break;
        case L::Iadd: case L::Isub: case L::Iand: case L::Ior: le(f.is), le(f.it), esc(f.id); break;
        case L::Fceq: case L::Fcand: case L::Fcor: esc(1); break;
        case L::Fseq: case L::Fsand: case L::Fsor: case L::Fcget: esc(f.it); break;
        case L::Fmeq: case L::Fmand: case L::Fmor: le(f.is), esc(f.it); break;
        case L::Bal: esc(f.it); break;
        case L::Jr: le(f.is); break;
        case L::Jalr: le(f.is), esc(f.it); break;
        case L::Ibeq: case L::Ibne: le(f.is), le(f.it); break;
        case L::Ibltz: case L::Ibgtz: case L::Iblez: case L::Ibgez: le(f.is); break;
        case L::Move: u.vf(f.is, f.dest); break;
        case L::Mr32: u.vf(f.is, (uint8_t)((f.dest >> 1 | f.dest << 3) & 15)); break;
        case L::Div: case L::Rsqrt: u.vf(f.is, sf), u.vf(f.it, tf); break;
        case L::Sqrt: u.vf(f.it, tf); break;
        case L::Mtir: u.vf(f.is, sf), esc(f.it); break;
        case L::Mfir: case L::Xgkick: le(f.is); break;
        case L::Rinit: case L::Rxor: u.vf(f.is, sf); break;
        case L::Xtop: case L::Xitop: esc(f.it); break;
        case L::Esadd: case L::Ersadd: case L::Eleng: case L::Erleng: u.vf(f.is, kXyz); break;
        case L::Eatanxy: u.vf(f.is, 12); break;
        case L::Eatanxz: u.vf(f.is, 10); break;
        case L::Esum: u.vf(f.is, 15); break;
        case L::Esqrt: case L::Ersqrt: case L::Ercpr: case L::Esin: case L::Eatan: case L::Eexp: u.vf(f.is, sf); break;
        default: break;
    }
    u.le_vi &= 0xFFFE, u.esc_vi &= 0xFFFE;
    return u;
}
uint32_t leitores(const uint8_t* micro, uint32_t tamanho) {
    uint32_t r = 0;
    for (uint32_t e = 0; e + 8 <= tamanho; e += 8) {
        uint32_t w[2];
        std::memcpy(w, micro + e, 8);
        if (w[1] >> 31) continue;  // bit I: a de baixo é um número
        const uint32_t o = w[0] >> 25;
        if (o >= 0x18 && o <= 0x1B) r |= kPcMac;
        else if (o >= 0x14 && o <= 0x17) r |= kPcStatus;
        else if ((o >= 0x10 && o <= 0x13) || o == 0x1C) r |= kPcClip;
    }
    return r;
}

// ---------------------------------------------------------------- EFU (manual da VU, capítulo da EFU)
namespace {
// D-447: com as contas do console, bit a bit. A ordem das somas e dos fatores é a que dá os 176 resultados de vu/lower/efu; nas séries,
// o manual só diz quais são os termos.
struct F { uint32_t v; };
constexpr F de(float x) { return F{std::bit_cast<uint32_t>(x)}; }
F operator+(F a, F b) { return F{ps2::conta::soma(a.v, b.v)}; }
F operator-(F a, F b) { return F{ps2::conta::menos(a.v, b.v)}; }
F operator*(F a, F b) { return F{ps2::conta::vezes(a.v, b.v)}; }   // a * b e b * a podem diferir no último bit
F operator/(F a, F b) { return F{ps2::conta::dividir(a.v, b.v)}; }
F raiz(F a) { return F{ps2::conta::raiz(a.v)}; }
F atan_de(F num, F den) {
    static constexpr float c[8] = {0.999999344348907f, -0.333298563957214f, 0.199465364217758f, -0.139085337519646f, 0.096420042216778f, -0.055909886956215f, 0.021861229091883f, -0.004054057877511f};
    const F t = num / den, t2 = t * t;
    F p = t, q[8];
    for (int k = 0; k < 8; k++) q[k] = p * de(c[k]), p = p * t2;
    return q[1] + q[3] + q[5] + q[0] + q[2] + q[4] + q[6] + F{0x3F490FDAu} + q[7];
}
}  // namespace
uint32_t efu(L op, const uint32_t* fs, uint32_t fsf) {
    const F x{fs[0]}, y{fs[1]}, z{fs[2]}, w{fs[3]}, s{fs[fsf]}, um{ps2::conta::kUm};
    const auto soma2 = [&] { return x * x + y * y + z * z; };
    switch (op) {
        case L::Esadd: return soma2().v;
        case L::Ersadd: return (um / soma2()).v;
        case L::Eleng: return raiz(soma2()).v;
        case L::Erleng: return (um / raiz(soma2())).v;
        case L::Eatanxy: return atan_de(y - x, y + x).v;
        case L::Eatanxz: return atan_de(z - x, z + x).v;
        case L::Eatan: return atan_de(s - um, s + um).v;
        case L::Esum: return (x + y + z + w).v;
        case L::Ercpr: return (um / s).v;
        case L::Esqrt: return raiz(s).v;
        case L::Ersqrt: return (um / raiz(s)).v;
        case L::Esin: {
            static constexpr float c[4] = {-0.166666567325592f, 0.008333025500178f, -0.000198074136279f, 0.000002601886990f};
            const F s2 = s * s;
            F p = s, r = s;
            for (float k : c) p = p * s2, r = r + p * de(k);
            return r.v;
        }
        case L::Eexp: {
            static constexpr float c[6] = {0.249998688697815f, 0.031257584691048f, 0.002591371303424f, 0.000171562001924f, 0.000005430199963f, 0.000000690600018f};
            F p = s, r = p * de(c[0]), ultimo{};
            for (int k = 1; k < 6; k++) p = p * s, ultimo = p * de(c[k]), r = k < 5 ? r + ultimo : r + um + ultimo;
            r = r * r;
            return (um / (r * r)).v;
        }
        default: return 0;
    }
}

namespace {
uint32_t aj_efu(Contexto* c, uint32_t a, uint32_t) { return efu((L)(a & 255), c->regs + VF + 4 * (a >> 8 & 31), a >> 16); }
uint32_t aj_fim(Contexto* c, uint32_t, uint32_t) {
    if (auto* g = static_cast<GanchosVu*>(c->usuario); g && g->fim) g->fim(g->dono);
    return 0;
}
uint32_t aj_gancho(Contexto* c, uint32_t i, uint32_t v) {
    if (auto* g = static_cast<ee::Ganchos*>(c->usuario); g && g->vu0) g->vu0(g->dono, i, v);
    return 0;
}
}  // namespace
void instalar_ajudas(Contexto& c, uint32_t base) {
    c.ajudas[base + AjEfu] = aj_efu;
    if (base) c.ajudas[base + AjGancho] = aj_gancho;
    else c.ajudas[AjFim] = aj_fim;
}
void reiniciar(Contexto& c) {
    std::memset(c.regs + VF, 0, 4 * (kFim - VF));
    c.regs[VF + 3] = kUm;
    c.regs[R] = kUm;
    c.fp_modo = ee::kModoFp;
}
void preparar_mapa(jit::Mapa& m, uint8_t* micro, uint8_t* dados, uint32_t tamanho, void* dono, void (*chip_esc)(void*, uint32_t, uint32_t, uint32_t)) {
    m.preparar(16, 12);
    m.bits_pc = 31;   // até o fim de kPcVf
    for (uint32_t e = 0; e < 0x4000; e += tamanho) m.ligar(e, tamanho, micro, true, true), m.ligar(kDados + e, tamanho, dados, true, true);
    m.chip = dono;
    m.chip_ler = [](void*, uint32_t) -> uint32_t { return 0; };
    m.chip_esc = [](void*, uint32_t, uint32_t) {};
    m.chip_ler_larg = [](void*, uint32_t, uint32_t) -> uint32_t { return 0; };
    m.chip_esc_larg = chip_esc;
}
}  // namespace rhemu::vu
