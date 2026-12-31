#include "rsp_tradutor.hpp"

#include <unordered_map>

#include "rsp_conta.hpp"

namespace rhemu::n64::rsp_jit {
using namespace jit;
using namespace rsp_conta;
using jit::Op;
typedef Rsp::Op Dec;

namespace {
enum Ajudas : uint16_t {
    AjInverso = 0,  // (entrada, raiz) -> resultado de 32 bits
    AjConta,        // (instrução): conta vetorial rara
    AjCarrega, AjGuarda,   // (instrução, base)
    AjFlags,        // (valor, qual): CTC2
};
void mascara(uint32_t* r, uint32_t bits) {
    for (uint32_t k = 0; k < 4; k++) r[k] = (bits >> (2 * k) & 1 ? 0xFFFFu : 0) | (bits >> (2 * k + 1) & 1 ? 0xFFFF0000u : 0);
}
uint8_t bits(const uint32_t* r) {
    uint32_t v = 0;
    for (uint32_t k = 0; k < 4; k++) v |= (r[k] & 1) << (2 * k) | (r[k] >> 31) << (2 * k + 1);
    return (uint8_t)v;
}
R8* vets(Contexto& c) { return reinterpret_cast<R8*>(c.regs + VET); }
// A DMEM vista por uma ajuda: direto, ou anotada no modo de comparação.
struct MemAjuda {
    Contexto* c;
    uint32_t ler(uint32_t a) { return c->ram[a & 0xFFF]; }
    void esc(uint32_t a, uint32_t v) {
        if (c->local_livre) c->ram[a & 0xFFF] = (uint8_t)v;
        else c->esc_lento(c, a & 0xFFF, v & 255, 8);
    }
};
struct MemBus {
    Barramento& b;
    uint32_t ler(uint32_t a) { return b.ler(a & 0xFFF, 8); }
    void esc(uint32_t a, uint32_t v) { b.esc(a & 0xFFF, v & 255, 8); }
};
}  // namespace

void de_estado(Contexto& c, const Rsp::Estado& e) {
    uint32_t* r = c.regs;
    std::memcpy(r, e.r, sizeof e.r);
    std::memcpy(r + VET, e.v, sizeof e.v);
    std::memcpy(r + ALTO, &e.acc_alto, 32);
    const R8 baixo = estreitar(e.acc_baixo);
    std::memcpy(r + BAIXO, &baixo, 16);
    mascara(r + VCOL, e.vcol), mascara(r + VCOH, e.vcoh), mascara(r + VCCL, e.vccl), mascara(r + VCCH, e.vcch), mascara(r + VCE, e.vce);
    r[DIVDP] = e.divdp, r[DIVIN] = (uint16_t)e.divin, r[DIVOUT] = (uint16_t)e.divout;
    c.pc = kCodigo | (e.pc & 0xFFC);
    r[ATRASO] = e.npc == ((e.pc + 4) & 0xFFC) ? 0 : kCodigo | e.npc;
}
void para_estado(const Contexto& c, Rsp::Estado& e) {
    const uint32_t* r = c.regs;
    std::memcpy(e.r, r, sizeof e.r);
    std::memcpy(e.v, r + VET, sizeof e.v);
    std::memcpy(&e.acc_alto, r + ALTO, 32);
    R8 baixo;
    std::memcpy(&baixo, r + BAIXO, 16);
    e.acc_baixo = sem_sinal(baixo);
    e.vcol = bits(r + VCOL), e.vcoh = bits(r + VCOH), e.vccl = bits(r + VCCL), e.vcch = bits(r + VCCH), e.vce = bits(r + VCE);
    e.divdp = (uint8_t)r[DIVDP], e.divin = (int16_t)r[DIVIN], e.divout = (int16_t)r[DIVOUT];
    e.pc = c.pc & 0xFFC;
    e.npc = r[ATRASO] ? r[ATRASO] & 0xFFC : (e.pc + 4) & 0xFFC;
}

void Tradutor::instalar_ajudas(Contexto& c) {
    c.ajudas[AjInverso] = [](Contexto*, uint32_t x, uint32_t raiz) -> uint32_t { return (uint32_t)inverso((int32_t)x, raiz); };
    c.ajudas[AjConta] = [](Contexto* c, uint32_t i, uint32_t) -> uint32_t {
        Rsp::Estado e;
        para_estado(*c, e);
        const uint32_t pc = c->pc, atraso = c->regs[ATRASO];
        vetorial(e, decodificar_op(i));
        de_estado(*c, e);
        c->pc = pc, c->regs[ATRASO] = atraso;
        return 0;
    };
    c.ajudas[AjCarrega] = [](Contexto* c, uint32_t i, uint32_t b) -> uint32_t { MemAjuda m{c}; carregar(vets(*c), b, decodificar_op(i), m); return 0; };
    c.ajudas[AjGuarda] = [](Contexto* c, uint32_t i, uint32_t b) -> uint32_t { MemAjuda m{c}; guardar(vets(*c), b, decodificar_op(i), m); return 0; };
    c.ajudas[AjFlags] = [](Contexto* c, uint32_t v, uint32_t qual) -> uint32_t {
        if (qual == 0) mascara(c->regs + VCOL, v), mascara(c->regs + VCOH, v >> 8);
        else if (qual == 1) mascara(c->regs + VCCL, v), mascara(c->regs + VCCH, v >> 8);
        else mascara(c->regs + VCE, v);
        return 0;
    };
}

// ======================================================================= tradutor
namespace {
bool desvia(uint8_t f) { return f == FJr || f == FJalr || (f >= FBltz && f <= FBgtz); }

// Um bloco em construção. As contas de vetor iguais viram uma só (as mesmas entradas se repetem muito: v[k] e o elemento
// espalhado entram em várias contas seguidas), e cada registrador vetorial lembra o valor que tem agora.
struct Vetorial {
    Montador& m;
    uint32_t agora[(DIVDP - VET) / 4 + 1];   // valor atual, ou kNada
    std::unordered_map<uint64_t, uint32_t> feitas;
    static constexpr uint32_t kNada = UINT32_MAX;
    explicit Vetorial(Montador& mm) : m(mm) { esquecer(); }
    void esquecer() { std::fill(std::begin(agora), std::end(agora), kNada); }

    uint32_t conta(Op op, uint8_t larg, uint32_t a, uint32_t b = 0, uint16_t aux = 0) {
        const uint64_t ch = (uint64_t)op << 56 | (uint64_t)(larg / 8 & 31) << 51 | (uint64_t)(aux & 0x1FF) << 42 | (uint64_t)(a & 0x1FFFFF) << 21 | (b & 0x1FFFFF);
        if (auto it = feitas.find(ch); it != feitas.end()) return it->second;
        return feitas[ch] = m.emitir(op, a, b, 0, aux, larg);
    }
    uint32_t ler(uint32_t r) {
        uint32_t& a = agora[(r - VET) / 4];
        return a != kNada ? a : a = m.vler((uint16_t)r);
    }
    void esc(uint32_t r, uint32_t v) {
        m.vesc((uint16_t)r, v);
        agora[(r - VET) / 4] = v;
    }
    std::unordered_map<uint32_t, uint32_t> fixos;
    uint32_t fixo16(uint32_t k) { auto it = fixos.find(k); return it != fixos.end() ? it->second : fixos[k] = m.splat(m.k(k), 16); }
    uint32_t zero_ = kNada;
    uint32_t zero() { return zero_ != kNada ? zero_ : zero_ = m.splat(m.k(0)); }
    bool eh_zero(uint32_t r) const { return zero_ != kNada && agora[(r - VET) / 4] == zero_; }

    uint32_t soma(uint32_t a, uint32_t b) { return conta(Op::VSoma, 16, a, b); }
    uint32_t sub(uint32_t a, uint32_t b) { return conta(Op::VSub, 16, a, b); }
    uint32_t e(uint32_t a, uint32_t b) { return conta(Op::VE, 32, a, b); }
    uint32_t ou(uint32_t a, uint32_t b) { return conta(Op::VOu, 32, a, b); }
    uint32_t xou(uint32_t a, uint32_t b) { return conta(Op::VXou, 32, a, b); }
    uint32_t nao(uint32_t a) { return conta(Op::VNao, 32, a); }
    uint32_t sel(uint32_t c, uint32_t a, uint32_t b) { return m.vsel(c, a, b); }
    uint32_t sinal(uint32_t a) { return conta(Op::VSar, 16, a, 0, 15); }
    uint32_t igual(uint32_t a, uint32_t b) { return conta(Op::VIgual, 16, a, b); }
    uint32_t maior(uint32_t a, uint32_t b) { return conta(Op::VMaiorS, 16, a, b); }
    uint32_t maior_u(uint32_t a, uint32_t b) { return conta(Op::VMaiorU, 16, a, b); }

    uint32_t elemento(uint32_t t, uint32_t el) {
        const uint32_t a = ler(VET + 4 * t);
        if (el >= 8) return conta(Op::VDup, 16, a, 0, (uint16_t)(el - 8));
        if (el < 2) return a;
        const uint32_t p = conta(el & 1 ? Op::VTrn2 : Op::VTrn1, 16, a, a);
        return el < 4 ? p : conta(el < 6 ? Op::VTrn1 : Op::VTrn2, 32, p, p);
    }
    struct Par { uint32_t p[2]; };
    Par vezes(uint32_t s, bool su, uint32_t t, bool tu) {   // 8 produtos de 32 bits
        Par r;
        for (uint16_t h = 0; h < 2; h++) {
            if (su == tu) r.p[h] = conta(su ? Op::VMulLU : Op::VMulLS, 16, s, t, h);
            else r.p[h] = m.v2(Op::VMul, 32, conta(su ? Op::VAlargU : Op::VAlargS, 16, s, 0, h), conta(tu ? Op::VAlargU : Op::VAlargS, 16, t, 0, h));
        }
        return r;
    }
    Par alto() { return {{ler(ALTO), ler(ALTO + 4)}}; }
    void alto(Par v) { esc(ALTO, v.p[0]), esc(ALTO + 4, v.p[1]); }
    uint32_t preso(Par a) { return m.v2(Op::VEstreitaSS, 16, a.p[0], a.p[1]); }
    // Resultado com o valor de 48 bits preso: `baixo` se cabe em 16 bits, senão 0 ou FFFF; sem `baixo`, preso de 0 a FFFF.
    uint32_t preso_sem_sinal(Par a, uint32_t baixo, bool usa_baixo) {
        // Cabe se a metade de cima é só o sinal da de baixo. (Comparar com o valor preso erra quando os 16 bits coincidem.)
        const uint32_t cima = conta(Op::VUzp2, 16, a.p[0], a.p[1]), x = conta(Op::VUzp1, 16, a.p[0], a.p[1]), cabe = igual(cima, sinal(x)), s = sinal(cima);
        return usa_baixo ? sel(cabe, baixo, nao(s)) : e(ou(x, nao(cabe)), nao(s));
    }
    // acumulador += p, com os 16 bits de baixo do acumulador no lugar
    Par acumular(Par p) {
        const uint32_t b = ler(BAIXO);
        Par a = alto(), q;
        for (uint16_t h = 0; h < 2; h++) q.p[h] = m.v2(Op::VSomaLU, 16, p.p[h], b, h), a.p[h] = m.v2(Op::VSomaSar, 32, a.p[h], q.p[h], 16);
        alto(a), esc(BAIXO, m.v2(Op::VUzp1, 16, q.p[0], q.p[1]));
        return a;
    }
    void sem_vco() { esc(VCOL, zero()), esc(VCOH, zero()); }

    // Verdadeiro = saiu na IR.
    bool fazer(const Dec& o) {
        const uint32_t f = (uint32_t)o.f - FVet;
        const auto S = [&] { return ler(VET + 4 * o.d); };
        const auto T = [&] { return elemento(o.t, o.s); };
        const auto R = [&](uint32_t v) { esc(VET + 4 * (uint32_t)o.imm, v); };
        const auto baixo = [&](uint32_t v) { esc(BAIXO, v); };
        const auto comparou = [&](uint32_t c) { const uint32_t v = sel(c, S(), T()); esc(VCCL, c), esc(VCCH, zero()), sem_vco(), baixo(v), R(v); };
        switch (f) {
            case 0x00: case 0x01: {   // VMULF, VMULU
                const uint32_t s = S(), t = T();
                const Par p = vezes(s, false, t, false);
                const Par a{{m.v1(Op::VSarArr, 32, p.p[0], 15), m.v1(Op::VSarArr, 32, p.p[1], 15)}};
                const uint32_t meio = fixo16(0x8000);
                alto(a), baixo(xou(m.v1(Op::VShl, 16, conta(Op::VUzp1, 16, p.p[0], p.p[1]), 1), meio));
                R(f ? preso_sem_sinal(a, 0, false) : preso(a));
                return true;
            }
            case 0x08: case 0x09: {   // VMACF, VMACU
                const uint32_t s = S(), t = T(), b = ler(BAIXO), b2 = m.v1(Op::VShr, 16, b, 1);
                const Par p = vezes(s, false, t, false);
                Par a = alto();
                for (uint16_t h = 0; h < 2; h++) a.p[h] = m.v2(Op::VSomaSar, 32, a.p[h], m.v2(Op::VSomaLU, 16, p.p[h], b2, h), 15);
                alto(a), baixo(soma(b, m.v1(Op::VShl, 16, conta(Op::VUzp1, 16, p.p[0], p.p[1]), 1)));
                R(f & 1 ? preso_sem_sinal(a, 0, false) : preso(a));
                return true;
            }
            case 0x04: {   // VMUDL
                const Par p = vezes(S(), true, T(), true);
                const uint32_t v = m.v2(Op::VUzp2, 16, p.p[0], p.p[1]);
                alto({{zero(), zero()}}), baixo(v), R(v);
                return true;
            }
            case 0x05: case 0x06: {   // VMUDM, VMUDN
                const Par p = vezes(S(), f == 6, T(), f == 5);
                const uint32_t b = m.v2(Op::VUzp1, 16, p.p[0], p.p[1]);
                alto({{m.v1(Op::VSar, 32, p.p[0], 16), m.v1(Op::VSar, 32, p.p[1], 16)}});
                baixo(b), R(f == 6 ? b : m.v2(Op::VUzp2, 16, p.p[0], p.p[1]));
                return true;
            }
            case 0x07: {   // VMUDH
                const Par p = vezes(S(), false, T(), false);
                alto(p), baixo(zero()), R(preso(p));
                return true;
            }
            case 0x0C: {   // VMADL
                const Par p = vezes(S(), true, T(), true);
                const uint32_t x = m.v2(Op::VUzp2, 16, p.p[0], p.p[1]), b = soma(ler(BAIXO), x), vai = maior_u(x, b);
                Par a = alto();
                for (uint16_t h = 0; h < 2; h++) a.p[h] = m.v2(Op::VSubLS, 16, a.p[h], vai, h);
                alto(a), baixo(b), R(preso_sem_sinal(a, b, true));
                return true;
            }
            case 0x0D: { const Par a = acumular(vezes(S(), false, T(), true)); R(preso(a)); return true; }                       // VMADM
            case 0x0E: { const Par a = acumular(vezes(S(), true, T(), false)); R(preso_sem_sinal(a, ler(BAIXO), true)); return true; }   // VMADN
            case 0x0F: {   // VMADH
                const uint32_t s = S(), t = T();
                Par a = alto();
                for (uint16_t h = 0; h < 2; h++) a.p[h] = m.v3(Op::VMacLS, 16, s, t, a.p[h], h);
                alto(a), R(preso(a));
                return true;
            }
            case 0x10: {   // VADD
                const uint32_t s = S(), t = T();
                uint32_t b = soma(s, t), r;
                if (eh_zero(VCOL)) r = conta(Op::VSomaSS, 16, s, t);
                else {
                    const uint32_t c = ler(VCOL);
                    b = sub(b, c);
                    r = m.v2(Op::VSomaSS, 16, m.v2(Op::VSubSS, 16, conta(Op::VMinS, 16, s, t), c), conta(Op::VMaxS, 16, s, t));
                }
                baixo(b), sem_vco(), R(r);
                return true;
            }
            case 0x11: {   // VSUB
                const uint32_t s = S(), t = T();
                uint32_t b = sub(s, t), r;
                if (eh_zero(VCOL)) r = conta(Op::VSubSS, 16, s, t);
                else {
                    const uint32_t c = ler(VCOL), preso_t = m.v2(Op::VSubSS, 16, t, c);
                    b = soma(b, c);
                    r = m.v2(Op::VSomaSS, 16, m.v2(Op::VSubSS, 16, s, preso_t), maior(preso_t, sub(t, c)));
                }
                baixo(b), sem_vco(), R(r);
                return true;
            }
            case 0x13: {   // VABS
                const uint32_t s = S(), t = T(), g = sinal(s), x = xou(t, g), z = igual(s, zero());
                const uint32_t b = sel(z, zero(), sub(x, g)), r = sel(z, zero(), m.v2(Op::VSubSS, 16, x, g));
                baixo(b), R(r);
                return true;
            }
            case 0x14: {   // VADDC
                const uint32_t s = S(), v = soma(s, T());
                esc(VCOL, maior_u(s, v)), esc(VCOH, zero()), baixo(v), R(v);
                return true;
            }
            case 0x15: {   // VSUBC
                const uint32_t s = S(), t = T(), v = sub(s, t);
                esc(VCOL, maior_u(t, s)), esc(VCOH, nao(igual(s, t))), baixo(v), R(v);
                return true;
            }
            case 0x1D: {   // VSAR
                const Par a = alto();
                R(o.s == 8 ? conta(Op::VUzp2, 16, a.p[0], a.p[1]) : o.s == 9 ? conta(Op::VUzp1, 16, a.p[0], a.p[1]) : o.s == 10 ? ler(BAIXO) : zero());
                return true;
            }
            case 0x20: {   // VLT
                const uint32_t s = S(), t = T(), c = maior(t, s);
                comparou(eh_zero(VCOL) || eh_zero(VCOH) ? c : ou(c, e(igual(s, t), e(ler(VCOL), ler(VCOH)))));
                return true;
            }
            case 0x21: { const uint32_t c = igual(S(), T()); comparou(eh_zero(VCOH) ? c : e(c, nao(ler(VCOH)))); return true; }    // VEQ
            case 0x22: { const uint32_t c = nao(igual(S(), T())); comparou(eh_zero(VCOH) ? c : ou(c, ler(VCOH))); return true; }   // VNE
            case 0x23: {   // VGE
                const uint32_t s = S(), t = T();
                if (eh_zero(VCOL) || eh_zero(VCOH)) comparou(nao(maior(t, s)));
                else comparou(ou(maior(s, t), e(igual(s, t), nao(e(ler(VCOL), ler(VCOH))))));
                return true;
            }
            case 0x24: {   // VCL
                const uint32_t a = S(), b = T(), co = ler(VCOL), ne = ler(VCOH), ce = ler(VCE);
                const uint32_t s = soma(a, b), z = igual(s, zero()), sem_vai = nao(maior_u(a, s));
                const uint32_t le = sel(ce, ou(z, sem_vai), e(z, sem_vai)), ge = nao(maior_u(b, a));
                const uint32_t l = sel(e(co, nao(ne)), le, ler(VCCL)), g = sel(ou(co, ne), ler(VCCH), ge);
                const uint32_t v = sel(co, sel(l, sub(zero(), b), a), sel(g, b, a));
                esc(VCCL, l), esc(VCCH, g), sem_vco(), esc(VCE, zero()), baixo(v), R(v);
                return true;
            }
            case 0x25: {   // VCH
                const uint32_t a = S(), b = T(), tr = sinal(xou(a, b)), neg = sinal(b), s = soma(a, b), d = sub(a, b);
                const uint32_t l = sel(tr, nao(maior(s, zero())), neg), g = sel(tr, neg, nao(sinal(d)));
                const uint32_t r = sel(tr, s, d), v = sel(tr, sel(l, sub(zero(), b), a), sel(g, b, a));
                esc(VCCL, l), esc(VCCH, g), esc(VCOL, tr);
                esc(VCOH, nao(ou(igual(r, zero()), igual(a, nao(b)))));
                esc(VCE, e(tr, igual(s, fixo16(0xFFFF))));
                baixo(v), R(v);
                return true;
            }
            case 0x26: {   // VCR
                const uint32_t a = S(), b = T(), tr = sinal(xou(a, b)), neg = sinal(b);
                const uint32_t l = sel(tr, maior(zero(), soma(a, b)), neg), g = sel(tr, neg, nao(sinal(sub(a, b))));   // a + b + 1 <= 0
                const uint32_t v = sel(tr, sel(l, nao(b), a), sel(g, b, a));
                esc(VCCL, l), esc(VCCH, g), sem_vco(), esc(VCE, zero()), baixo(v), R(v);
                return true;
            }
            case 0x27: { const uint32_t v = sel(ler(VCCL), S(), T()); sem_vco(), baixo(v), R(v); return true; }   // VMRG
            case 0x28: { const uint32_t v = e(S(), T()); baixo(v), R(v); return true; }
            case 0x29: { const uint32_t v = nao(e(S(), T())); baixo(v), R(v); return true; }
            case 0x2A: { const uint32_t v = ou(S(), T()); baixo(v), R(v); return true; }
            case 0x2B: { const uint32_t v = nao(ou(S(), T())); baixo(v), R(v); return true; }
            case 0x2C: { const uint32_t v = o.d == o.t && o.s < 2 ? zero() : xou(S(), T()); baixo(v), R(v); return true; }
            case 0x2D: { const uint32_t v = nao(xou(S(), T())); baixo(v), R(v); return true; }
            case 0x30: case 0x31: case 0x34: case 0x35: {   // VRCP, VRCPL, VRSQ, VRSQL
                const uint32_t t = T(), x = m.tira(ler(VET + 4 * o.t), o.s & 7, 16);
                uint32_t ent = m.ext16(x);
                if (f & 1) ent = m.sel(m.ler(DIVDP), m.ou(m.shlk(m.ler(DIVIN), 16), x), ent);
                const uint32_t r = m.ajuda(AjInverso, ent, m.k(f >> 2 & 1));
                baixo(t);
                m.esc(DIVDP, m.k(0)), m.esc(DIVOUT, m.shrk(r, 16));
                R(m.poe(ler(VET + 4 * (uint32_t)o.imm), o.d & 7, r, 16));
                return true;
            }
            case 0x32: case 0x36: {   // VRCPH, VRSQH
                const uint32_t t = T(), x = m.tira(ler(VET + 4 * o.t), o.s & 7, 16), v = m.ler(DIVOUT);
                baixo(t);
                m.esc(DIVDP, m.k(1)), m.esc(DIVIN, x);
                R(m.poe(ler(VET + 4 * (uint32_t)o.imm), o.d & 7, v, 16));
                return true;
            }
            case 0x33: {   // VMOV
                const uint32_t t = T();
                baixo(t), R(m.poe(ler(VET + 4 * (uint32_t)o.imm), o.d & 7, m.tira(t, o.d & 7, 16), 16));
                return true;
            }
            case 0x37: case 0x3F: return true;
            default: return false;
        }
    }

    // Memória ↔ vetores. `fixo` = o endereço é conhecido (base $0).
    bool carrega(const Dec& o, uint32_t base, bool fixo) {
        const uint32_t el = (uint32_t)o.imm >> 16, imm = (uint32_t)(int32_t)(int16_t)o.imm, r = VET + 4 * o.t;
        const auto fim = [&](uint32_t v) { esc(r, v); return true; };
        const auto troca = [&](uint32_t v) { return m.v1(Op::VTrocaB, 16, v); };
        const auto gira = [&](uint32_t v) { return m.ror(v, m.k(16)); };
        switch (o.d) {
            case 0: {
                const uint32_t x = m.ler_local(m.somak(base, imm), 8), t = m.tira(ler(r), (uint16_t)(el / 2), 16);
                return fim(m.poe(ler(r), (uint16_t)(el / 2), el & 1 ? m.ou(m.ek(t, 0xFF00), x) : m.ou(m.ek(t, 0xFF), m.shlk(x, 8)), 16));
            }
            case 1:
                if (el & 1) return false;
                return fim(m.poe(ler(r), (uint16_t)(el / 2), m.ler_local(m.somak(base, imm * 2), 16), 16));
            case 2:
                if (el & 3) return false;
                return fim(m.poe(ler(r), (uint16_t)(el / 4), gira(m.ler_local(m.somak(base, imm * 4), 32))));
            case 3: {
                if (el & 7) return false;
                const uint32_t v = troca(m.vler_local(m.somak(base, imm * 8), 64));
                return fim(el ? m.v2(Op::VZip1, 64, ler(r), v) : m.mescla(v, ler(r), 12));
            }
            case 4: case 5: {
                const uint32_t a = m.somak(base, imm * 16);
                if (o.d == 4 && el) return false;
                if (o.d == 4 && fixo && !(imm * 16 & 15)) return fim(troca(m.vler_local(a, 128)));
                const uint32_t linha = m.vler_local(m.ek(a, 0xFF0), 128), d = m.ek(a, 15);
                return fim(troca(m.v3(Op::VJunta, 8, troca(ler(r)), linha, o.d == 4 ? d : m.subk(d, 16 + el))));
            }
            case 6: case 7: {
                if (el) return false;
                const uint32_t v = m.v2(Op::VZip1, 8, zero(), m.vler_local(m.somak(base, imm * 8), 64));
                return fim(o.d == 6 ? v : m.v1(Op::VShr, 16, v, 1));
            }
            default: return false;
        }
    }
    bool guarda(const Dec& o, uint32_t base, bool fixo) {
        const uint32_t el = (uint32_t)o.imm >> 16, imm = (uint32_t)(int32_t)(int16_t)o.imm, r = VET + 4 * o.t;
        const auto troca = [&](uint32_t v) { return m.v1(Op::VTrocaB, 16, v); };
        switch (o.d) {
            case 0: {
                const uint32_t x = m.tira(ler(r), (uint16_t)(el / 2), 16);
                m.esc_local(m.somak(base, imm), el & 1 ? x : m.shrk(x, 8), 8);
                return true;
            }
            case 1:
                if (el & 1) return false;
                m.esc_local(m.somak(base, imm * 2), m.tira(ler(r), (uint16_t)(el / 2), 16), 16);
                return true;
            case 2:
                if (el & 3) return false;
                m.esc_local(m.somak(base, imm * 4), m.ror(m.tira(ler(r), (uint16_t)(el / 4)), m.k(16)), 32);
                return true;
            case 3: {
                if (el & 7) return false;
                const uint32_t v = ler(r);
                m.vesc_local(m.somak(base, imm * 8), troca(el ? m.v2(Op::VZip2, 64, v, v) : v), 64);
                return true;
            }
            case 4: case 5: {
                if (el) return false;
                const uint32_t a = m.somak(base, imm * 16), v = troca(ler(r));
                if (o.d == 4 && fixo) { m.vesc_local(a, v, 128); return true; }
                const uint32_t la = m.ek(a, 0xFF0), d = m.ek(a, 15);
                m.vesc_local(la, m.v3(Op::VJunta, 8, m.vler_local(la, 128), v, o.d == 4 ? m.sub(m.k(0), d) : m.sub(m.k(16), d)), 128);
                return true;
            }
            case 6: case 7: {
                if (el) return false;
                const uint32_t v = o.d == 6 ? ler(r) : m.v1(Op::VShl, 16, ler(r), 1);
                m.vesc_local(m.somak(base, imm * 8), m.v2(Op::VUzp2, 8, v, v), 64);
                return true;
            }
            default: return false;
        }
    }
};
}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& bl) {
    bl = Bloco{};
    bl.pc = pc0;
    if ((pc0 & ~0xFFCu) != kCodigo) return false;
    Montador m(bl);
    Vetorial v(m);
    const auto buscar = [&](uint32_t pc, uint32_t& inst, bool anotar) {
        const uint32_t pg = pc >> mapa.bits_pagina, off = pc & (mapa.tamanho_pagina() - 1);
        const uint8_t* p = mapa.ler[pg];
        if (!p) return false;
        inst = ler_direto(p + off, 4, 1);
        if (!anotar) return true;
        for (auto& t : bl.trechos)
            if (t.pagina == pg) {
                t.ini = std::min(t.ini, off), t.fim = std::max(t.fim, off + 4);
                return true;
            }
        bl.trechos.push_back(Trecho{pg, p, off, off + 4});
        return true;
    };
    const auto G = [&](uint32_t k) { return k ? m.ler((uint16_t)k) : m.k(0); };
    const auto W = [&](uint32_t k, uint32_t x) { if (k) m.esc((uint16_t)k, x); };
    const auto seg = [](uint32_t pc, uint32_t n) { return kCodigo | ((pc + n) & 0xFFC); };
    enum { Nenhum, Fixo, Cond, Calc } desvio = Nenhum;
    uint32_t alvo = 0, cond = 0, pc = pc0, pend = 0;   // pend: ciclos ainda não somados
    const auto acertar = [&] { m.ciclos(pend), pend = 0; };
    const auto sair = [&](uint32_t para) { acertar(), m.sai_k(para); };
    while (true) {
        uint32_t i = 0;
        const bool slot = desvio != Nenhum;
        if (!buscar(pc, i, false)) return bl.instrucoes ? (sair(pc), true) : false;
        const Dec o = decodificar_op(i);
        if (!slot) {
            if (bl.instrucoes >= 64 || bl.insts.size() > 850) { sair(pc); return true; }
            uint32_t prox = 0;
            if (desvia(o.f) && (!buscar(seg(pc, 4), prox, false) || desvia(decodificar_op(prox).f))) {
                if (!bl.instrucoes) return false;   // desvio no delay slot de outro: é do interpretador
                sair(pc);
                return true;
            }
        }
        buscar(pc, i, true);
        bl.instrucoes++, bl.bytes += 4;
        bool fecha = false;
        const uint32_t imm = (uint32_t)o.imm;
        const auto end = [&] { return m.somak(G(o.s), imm); };
        const auto se = [&](uint32_t c) { cond = c, alvo = seg(pc, 4 + (imm << 2)), desvio = Cond; };
        const auto liga = [&](uint32_t k) { W(k, m.k((pc + 8) & 0xFFC)); };
        switch (o.f) {
            case FNada: break;
            case FSll: W(o.d, m.shlk(G(o.t), imm)); break;
            case FSrl: W(o.d, m.shrk(G(o.t), imm)); break;
            case FSra: W(o.d, m.sark(G(o.t), imm)); break;
            case FSllv: W(o.d, m.shl(G(o.t), G(o.s))); break;
            case FSrlv: W(o.d, m.shr(G(o.t), G(o.s))); break;
            case FSrav: W(o.d, m.sar(G(o.t), G(o.s))); break;
            case FJr: case FJalr:
                cond = m.ouk(m.ek(G(o.s), 0xFFC), kCodigo), desvio = Calc;
                if (o.f == FJalr) liga(o.d);
                break;
            case FBreak: acertar(), m.esc32(m.k(kParar), m.k(0)), fecha = true; break;
            case FAdd: W(o.d, m.soma(G(o.s), G(o.t))); break;
            case FSub: W(o.d, m.sub(G(o.s), G(o.t))); break;
            case FAnd: W(o.d, m.e(G(o.s), G(o.t))); break;
            case FOr: W(o.d, m.ou(G(o.s), G(o.t))); break;
            case FXor: W(o.d, m.xou(G(o.s), G(o.t))); break;
            case FNor: W(o.d, m.nao(m.ou(G(o.s), G(o.t)))); break;
            case FSlt: W(o.d, m.menor_s(G(o.s), G(o.t))); break;
            case FSltu: W(o.d, m.menor_u(G(o.s), G(o.t))); break;
            case FBltz: case FBltzal: se(m.menor_s(G(o.s), m.k(0))); if (o.f == FBltzal) liga(31); break;
            case FBgez: case FBgezal: se(m.xouk(m.menor_s(G(o.s), m.k(0)), 1)); if (o.f == FBgezal) liga(31); break;
            case FJal: liga(31); [[fallthrough]];
            case FJ: alvo = kCodigo | (imm & 0xFFC), desvio = Fixo; break;
            case FBeq:
                if (o.s == o.t) alvo = seg(pc, 4 + (imm << 2)), desvio = Fixo;
                else se(m.igual(G(o.s), G(o.t)));
                break;
            case FBne: se(m.dif(G(o.s), G(o.t))); break;
            case FBlez: se(m.xouk(m.menor_s(m.k(0), G(o.s)), 1)); break;
            case FBgtz: se(m.menor_s(m.k(0), G(o.s))); break;
            case FAddi: W(o.t, end()); break;
            case FSlti: W(o.t, m.menor_s(G(o.s), m.k(imm))); break;
            case FSltiu: W(o.t, m.menor_u(G(o.s), m.k(imm))); break;
            case FAndi: W(o.t, m.ek(G(o.s), imm)); break;
            case FOri: W(o.t, m.ouk(G(o.s), imm)); break;
            case FXori: W(o.t, m.xouk(G(o.s), imm)); break;
            case FLui: W(o.t, m.k(imm)); break;
            case FLb: W(o.t, m.ext8(m.ler_local(end(), 8))); break;
            case FLbu: W(o.t, m.ler_local(end(), 8)); break;
            case FLh: W(o.t, m.ext16(m.ler_local(end(), 16))); break;
            case FLhu: W(o.t, m.ler_local(end(), 16)); break;
            case FLw: W(o.t, m.ler_local(end(), 32)); break;
            case FSb: m.esc_local(end(), G(o.t), 8); break;
            case FSh: m.esc_local(end(), G(o.t), 16); break;
            case FSw: m.esc_local(end(), G(o.t), 32); break;
            case FMfc0: acertar(), W(o.t, m.ler32(m.k(kRegs + 4 * (o.d & 15u)))); break;
            case FMtc0:   // SP_RD_LEN troca o microcódigo e SP_STATUS para o RSP: o bloco acaba
                acertar(), m.esc32(m.k(kRegs + 4 * (o.d & 15u)), G(o.t));
                fecha = (o.d & 15) >= 2 && (o.d & 15) <= 4;
                break;
            case FMfc2: {
                const uint32_t r = v.ler(VET + 4 * o.d);
                uint32_t x = m.tira(r, (uint16_t)(imm / 2), 16);
                if (imm & 1) x = m.ou(m.shlk(x, 8), m.shrk(m.tira(r, (uint16_t)((imm / 2 + 1) & 7), 16), 8));
                W(o.t, m.ext16(x));
                break;
            }
            case FMtc2: {
                const uint32_t r = VET + 4 * o.d, x = G(o.t);
                if (!(imm & 1)) v.esc(r, m.poe(v.ler(r), (uint16_t)(imm / 2), x, 16));
                else {
                    uint32_t n = m.poe(v.ler(r), (uint16_t)(imm / 2), m.ou(m.ek(m.tira(v.ler(r), (uint16_t)(imm / 2), 16), 0xFF00), m.ek(m.shrk(x, 8), 255)), 16);
                    if (imm != 15) n = m.poe(n, (uint16_t)(imm / 2 + 1), m.ou(m.ek(m.tira(n, (uint16_t)(imm / 2 + 1), 16), 0xFF), m.shlk(m.ek(x, 255), 8)), 16);
                    v.esc(r, n);
                }
                break;
            }
            case FCfc2: {
                const uint32_t q = o.d & 3;
                const auto b = [&](uint32_t r) { return m.emitir(Op::VMasc16, v.ler(r)); };
                W(o.t, q >= 2 ? b(VCE) : m.ext16(m.ou(m.shlk(b(q ? VCCH : VCOH), 8), b(q ? VCCL : VCOL))));
                break;
            }
            case FCtc2: m.ajuda(AjFlags, G(o.t), m.k(std::min(o.d & 3, 2))), v.esquecer(); break;
            case FLwc2: if (!v.carrega(o, G(o.s), !o.s)) m.ajuda(AjCarrega, m.k(i), G(o.s)), v.esquecer(); break;
            case FSwc2: if (!v.guarda(o, G(o.s), !o.s)) m.ajuda(AjGuarda, m.k(i), G(o.s)); break;
            default: if (!v.fazer(o)) m.ajuda(AjConta, m.k(i), m.k(0)), v.esquecer(); break;
        }
        m.esquecer_escrita();
        pend++;
        if (slot) {
            acertar();
            if (desvio == Fixo) m.sai_k(alvo);
            else if (desvio == Calc) m.sai(cond);
            else m.sai_se(cond, alvo), m.sai_k(seg(pc, 4));
            return true;
        }
        pc = seg(pc, 4);
        if (fecha) { sair(pc); return true; }
    }
}

// ======================================================================= referência
void Interpretador::passo(Contexto& c, Barramento& b) {
    uint32_t* r = c.regs;
    const uint32_t pc = c.pc & 0xFFC, i = b.ler(kCodigo | pc, 32);
    const Dec o = decodificar_op(i);
    const uint32_t imm = (uint32_t)o.imm, atraso = r[ATRASO];
    uint32_t desvio = 0;   // 0x2000 | destino
    r[0] = 0;
    const auto desviar = [&](bool q) { if (q) desvio = kCodigo | ((pc + 4 + (imm << 2)) & 0xFFC); };
    const auto end = [&] { return (r[o.s] + imm) & 0xFFF; };
    const auto le = [&](uint32_t n) { uint32_t v = 0; for (uint32_t k = 0, a = end(); k < n; k++) v = v << 8 | b.ler((a + k) & 0xFFF, 8); return v; };
    const auto es = [&](uint32_t n) { for (uint32_t k = 0, a = end(); k < n; k++) b.esc((a + k) & 0xFFF, r[o.t] >> (8 * (n - 1 - k)) & 255, 8); };
    switch (o.f) {
        case FNada: break;
        case FSll: r[o.d] = r[o.t] << imm; break;
        case FSrl: r[o.d] = r[o.t] >> imm; break;
        case FSra: r[o.d] = (uint32_t)((int32_t)r[o.t] >> imm); break;
        case FSllv: r[o.d] = r[o.t] << (r[o.s] & 31); break;
        case FSrlv: r[o.d] = r[o.t] >> (r[o.s] & 31); break;
        case FSrav: r[o.d] = (uint32_t)((int32_t)r[o.t] >> (r[o.s] & 31)); break;
        case FJr: desvio = kCodigo | (r[o.s] & 0xFFC); break;
        case FJalr: desvio = kCodigo | (r[o.s] & 0xFFC); if (o.d) r[o.d] = (pc + 8) & 0xFFC; break;
        case FBreak: b.esc(kParar, 0, 32); break;
        case FAdd: r[o.d] = r[o.s] + r[o.t]; break;
        case FSub: r[o.d] = r[o.s] - r[o.t]; break;
        case FAnd: r[o.d] = r[o.s] & r[o.t]; break;
        case FOr: r[o.d] = r[o.s] | r[o.t]; break;
        case FXor: r[o.d] = r[o.s] ^ r[o.t]; break;
        case FNor: r[o.d] = ~(r[o.s] | r[o.t]); break;
        case FSlt: r[o.d] = (int32_t)r[o.s] < (int32_t)r[o.t]; break;
        case FSltu: r[o.d] = r[o.s] < r[o.t]; break;
        case FBltz: case FBltzal: desviar((int32_t)r[o.s] < 0); if (o.f == FBltzal) r[31] = (pc + 8) & 0xFFC; break;
        case FBgez: case FBgezal: desviar((int32_t)r[o.s] >= 0); if (o.f == FBgezal) r[31] = (pc + 8) & 0xFFC; break;
        case FJal: r[31] = (pc + 8) & 0xFFC; [[fallthrough]];
        case FJ: desvio = kCodigo | (imm & 0xFFC); break;
        case FBeq: desviar(r[o.s] == r[o.t]); break;
        case FBne: desviar(r[o.s] != r[o.t]); break;
        case FBlez: desviar((int32_t)r[o.s] <= 0); break;
        case FBgtz: desviar((int32_t)r[o.s] > 0); break;
        case FAddi: r[o.t] = r[o.s] + imm; break;
        case FSlti: r[o.t] = (int32_t)r[o.s] < o.imm; break;
        case FSltiu: r[o.t] = r[o.s] < imm; break;
        case FAndi: r[o.t] = r[o.s] & imm; break;
        case FOri: r[o.t] = r[o.s] | imm; break;
        case FXori: r[o.t] = r[o.s] ^ imm; break;
        case FLui: r[o.t] = imm; break;
        case FLb: r[o.t] = (uint32_t)(int32_t)(int8_t)le(1); break;
        case FLbu: r[o.t] = le(1); break;
        case FLh: r[o.t] = (uint32_t)(int32_t)(int16_t)le(2); break;
        case FLhu: r[o.t] = le(2); break;
        case FLw: r[o.t] = le(4); break;
        case FSb: es(1); break;
        case FSh: es(2); break;
        case FSw: es(4); break;
        case FMfc0: { const uint32_t v = b.ler(kRegs + 4 * (o.d & 15u), 32); if (o.t) r[o.t] = v; break; }
        case FMtc0: b.esc(kRegs + 4 * (o.d & 15u), r[o.t], 32); break;
        case FMfc2: r[o.t] = (uint32_t)(int32_t)(int16_t)(byte_de(vets(c)[o.d], imm) << 8 | byte_de(vets(c)[o.d], imm + 1)); break;
        case FMtc2:
            por_byte(vets(c)[o.d], imm, (uint8_t)(r[o.t] >> 8));
            if (imm != 15) por_byte(vets(c)[o.d], imm + 1, (uint8_t)r[o.t]);
            break;
        case FCfc2: {
            const uint32_t q = o.d & 3, v = q == 0 ? bits(r + VCOH) << 8 | bits(r + VCOL) : q == 1 ? bits(r + VCCH) << 8 | bits(r + VCCL) : bits(r + VCE);
            r[o.t] = (uint32_t)(int32_t)(int16_t)v;
            break;
        }
        case FCtc2: c.ajudas[AjFlags](&c, r[o.t], std::min(o.d & 3, 2)); break;
        case FLwc2: { MemBus m{b}; carregar(vets(c), r[o.s], o, m); break; }
        case FSwc2: {
            MemBus m{b};
            const uint32_t a = r[o.s] + (uint32_t)(int32_t)(int16_t)o.imm * 16;
            if ((o.d == 4 || o.d == 5) && !((uint32_t)o.imm >> 16) && !(o.d == 4 && !o.s)) {   // o tradutor grava a linha de 16 bytes inteira
                uint8_t linha[16];
                for (uint32_t k = 0; k < 16; k++) linha[k] = (uint8_t)m.ler((a & ~15u) + k);
                struct Linha { uint8_t* p; void esc(uint32_t x, uint32_t v) { p[x & 15] = (uint8_t)v; } } l{linha};
                guardar(vets(c), r[o.s], o, l);
                for (uint32_t k = 0; k < 16; k++) m.esc((a & ~15u) + k, linha[k]);
            } else guardar(vets(c), r[o.s], o, m);
            break;
        }
        default: {
            para_estado(c, t_);
            vetorial(t_, o);
            const uint32_t p = c.pc;
            de_estado(c, t_);
            c.pc = p;
            break;
        }
    }
    r[0] = 0;
    c.ciclos++;
    c.pc = atraso ? atraso : kCodigo | ((pc + 4) & 0xFFC);
    r[ATRASO] = desvio;
    // Desvio no delay slot de outro: a instrução do primeiro destino é o slot do segundo, e a seguinte já é a do segundo.
    if (r[ATRASO] == (kCodigo | ((c.pc + 4) & 0xFFC))) r[ATRASO] = 0;
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    return a.pc == b.pc && a.ciclos == b.ciclos && !std::memcmp(a.regs, b.regs, 32 * 4) && !std::memcmp(a.regs + VET, b.regs + VET, (DIVOUT + 1 - VET) * 4);
}
std::string Interpretador::registradores(const Contexto& c) const {
    std::string s;
    char t[96];
    std::snprintf(t, sizeof t, "pc=%03X atraso=%X ciclos=%u", c.pc & 0xFFF, c.regs[ATRASO], c.ciclos), s += t;
    for (int k = 0; k < 32; k++) std::snprintf(t, sizeof t, "%sr%d=%X", k & 7 ? " " : "\n", k, c.regs[k]), s += t;
    const auto vet = [&](const char* n, uint32_t r) {
        const uint32_t* p = c.regs + r;
        std::snprintf(t, sizeof t, "\n%s=%04X %04X %04X %04X %04X %04X %04X %04X", n, p[0] & 0xFFFF, p[0] >> 16, p[1] & 0xFFFF, p[1] >> 16, p[2] & 0xFFFF, p[2] >> 16, p[3] & 0xFFFF, p[3] >> 16);
        s += t;
    };
    for (uint32_t k = 0; k < 32; k++) vet(("v" + std::to_string(k)).c_str(), VET + 4 * k);
    vet("alto0", ALTO), vet("alto1", ALTO + 4), vet("baixo", BAIXO), vet("vcol", VCOL), vet("vcoh", VCOH), vet("vccl", VCCL), vet("vcch", VCCH), vet("vce", VCE);
    std::snprintf(t, sizeof t, "\ndivdp=%u divin=%X divout=%X", c.regs[DIVDP], c.regs[DIVIN], c.regs[DIVOUT]);
    return s + t;
}
std::string Interpretador::desmontar(uint32_t pc, Barramento& b) const {
    uint32_t i = 0;
    for (uint32_t k = 0; k < 4; k++) i = i << 8 | b.espiar(kCodigo | ((pc + k) & 0xFFF));
    const Dec o = decodificar_op(i);
    char t[96];
    std::snprintf(t, sizeof t, "%03X: %08X  f=%d(%d) s=%d t=%d d=%d imm=%X", pc & 0xFFF, i, o.f, o.f - FVet, o.s, o.t, o.d, (uint32_t)o.imm);
    return t;
}

}  // namespace rhemu::n64::rsp_jit
