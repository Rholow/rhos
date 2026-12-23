#include "../ps2/vu.hpp"
#include "ee.hpp"

namespace rhemu::ee {
using namespace rhemu::jit;

namespace {
struct Par { uint32_t b, a; };  // palavras de baixo e de cima

// Só o interpretador: traps (que ninguém usa) e desvios do COP0.
bool rara(uint32_t i) {
    const uint32_t op = op_de(i), fn = fn_de(i), rt = rt_de(i);
    return (op == 0 && fn >= 0x30 && fn < 0x37) || (op == 1 && rt >= 8 && rt < 16) || (op == 0x10 && rs_de(i) == 8);
}
// Termina o bloco (SYSCALL, COP0, instrução que não existe): não pode ir no delay slot de um desvio traduzido.
bool fecha(uint32_t i) {
    const uint32_t op = op_de(i), fn = fn_de(i);
    return (op == 0 && (fn == 0x0C || fn == 0x0D)) || op == 0x10 || (op == 0x12 && vu::macro_fecha(i));
}
}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& bl) {
    bl = Bloco{};
    bl.pc = pc0;
    const uint32_t bits = mapa.bits_pagina, mask_pag = (1u << bits) - 1, mask_end = mapa.mascara_end();
    Montador m(bl);
    auto buscar = [&](uint32_t pc, uint32_t& inst, bool anotar) -> bool {
        const uint32_t fis = pc & mask_end, pg = fis >> bits, off = fis & mask_pag;
        const uint8_t* p = mapa.de_codigo()[pg];
        if (!p) return false;
        inst = ler_direto(p + off, 4, false);
        if (!anotar) return true;
        for (auto& t : bl.trechos)
            if (t.pagina == pg) {
                if (off < t.ini) t.ini = off;
                if (off + 4 > t.fim) t.fim = off + 4;
                return true;
            }
        bl.trechos.push_back(Trecho{pg, p, off, off + 4});
        return true;
    };
    // Registradores escritos em palavras neste bloco: um LQ/SQ/SD deles monta o vetor em vez de ler de volta.
    uint32_t em_palavras = 0;
    const auto L = [&](uint32_t r) { return m.ler((uint16_t)r); };
    const auto E = [&](uint32_t r, uint32_t v) { m.esc((uint16_t)r, v); };
    const auto B = [&](uint32_t k) { return k ? L(4 * k) : m.k(0); };
    const auto A = [&](uint32_t k) { return k ? L(4 * k + 1) : m.k(0); };
    const auto G = [&](uint32_t k) { return Par{B(k), A(k)}; };
    const auto EP = [&](uint32_t r, Par v) { E(r, v.b), E(r + 1, v.a); };
    const auto W = [&](uint32_t k, Par v) { if (k) EP(4 * k, v), em_palavras |= 1u << k; };
    const auto W32 = [&](uint32_t k, uint32_t v) { if (k) W(k, Par{v, m.sark(v, 31)}); };
    const auto W0 = [&](uint32_t k, uint32_t v) { W(k, Par{v, m.k(0)}); };
    const auto V = [&](uint32_t k) { return k ? m.vler((uint16_t)(4 * k)) : m.splat(m.k(0)); };
    const auto WV = [&](uint32_t k, uint32_t v) { if (k) m.vesc((uint16_t)(4 * k), v), em_palavras &= ~(1u << k); };
    const auto soma64 = [&](Par x, Par y) { const uint32_t l = m.soma(x.b, y.b); return Par{l, m.soma(m.soma(x.a, y.a), m.menor_u(l, x.b))}; };
    const auto sub64 = [&](Par x, Par y) { const uint32_t v = m.menor_u(x.b, y.b); return Par{m.sub(x.b, y.b), m.sub(m.sub(x.a, y.a), v)}; };
    const auto menor64 = [&](Par x, Par y, bool sinal) { return m.sel(m.igual(x.a, y.a), m.menor_u(x.b, y.b), sinal ? m.menor_s(x.a, y.a) : m.menor_u(x.a, y.a)); };
    const auto igual64 = [&](Par x, Par y) { return m.igualk(m.ou(m.xou(x.b, y.b), m.xou(x.a, y.a)), 0); };
    const auto nao = [&](uint32_t c) { return m.xouk(c, 1); };
    const auto F = [&](uint32_t k) { return m.fprende(L(FPR + k)); };
    const auto zero_f = [&](uint32_t v) { return m.igualk(m.ek(v, 0x7F800000u), 0); };

    enum { SemDesvio, Fixo, Cond, Calc } desvio = SemDesvio;
    uint32_t alvo_k = 0, cond_v = 0, alvo_v = 0, pc_desvio = 0;
    bool provavel = false;
    uint32_t pc = pc0 & ~3u;
    while (true) {
        uint32_t i = 0;
        const bool no_slot = desvio != SemDesvio;
        if (!buscar(pc, i, false)) break;
        if (!no_slot) {
            if (bl.instrucoes >= max_instrucoes || bl.insts.size() > 1800) break;
            uint32_t prox = 0;
            bool so_interp = rara(i);
            if (eh_desvio(i) && (!buscar(pc + 4, prox, false) || eh_desvio(prox) || rara(prox) || fecha(prox))) so_interp = true;
            if (so_interp) {
                if (bl.instrucoes == 0) return false;
                break;
            }
        }
        buscar(pc, i, true);
        bl.instrucoes++;
        bl.bytes += 4;
        m.ciclos(ciclos_de(i));
        const uint32_t rs = rs_de(i), rt = rt_de(i), rd = rd_de(i), sa = sa_de(i), fn = fn_de(i), op = op_de(i);
        const uint32_t imm = imm_s(i), rel = pc + 4 + (imm << 2);
        const auto IMM = [&] { return Par{m.k(imm), m.k((uint32_t)((int32_t)imm >> 31))}; };
        const auto ea = [&] { return m.somak(B(rs), imm); };
        bool fim = false;
        uint32_t vetor = 0;  // ERET
        const auto saltar = [&](uint32_t alvo) { desvio = Fixo, alvo_k = alvo, pc_desvio = pc, provavel = false; };
        const auto calcular = [&](uint32_t v) { desvio = Calc, alvo_v = v, pc_desvio = pc, provavel = false; };
        const auto condicional = [&](uint32_t c, bool likely) { desvio = Cond, cond_v = c, alvo_k = rel, pc_desvio = pc, provavel = likely; };
        const auto logico = [&](Op o, uint32_t d, Par x, Par y) { W(d, Par{m.emitir(o, x.b, y.b), m.emitir(o, x.a, y.a)}); };
        const auto parar = [&] { m.ajuda(AjParada, m.k(i), m.k(pc)), fim = true; };
        const auto ajuda_d = [&](uint16_t aj) { m.ajuda(aj, m.k(i), m.k(0)); if (rd) em_palavras |= 1u << rd; };
        // Deslocamento de 64 bits por um valor: o de n >= 32 e o de n < 32, e escolhe.
        const auto shl64 = [&](Par t, uint32_t n) {
            const uint32_t q = m.ek(n, 31), g = m.ek(m.shrk(n, 5), 1), b = m.shl(t.b, q);
            const uint32_t a = m.ou(m.shl(t.a, q), m.shr(m.shrk(t.b, 1), m.xouk(q, 31)));
            return Par{m.sel(g, m.k(0), b), m.sel(g, b, a)};
        };
        const auto shr64 = [&](Par t, uint32_t n, bool ar) {
            const uint32_t q = m.ek(n, 31), g = m.ek(m.shrk(n, 5), 1), a = ar ? m.sar(t.a, q) : m.shr(t.a, q);
            const uint32_t b = m.ou(m.shr(t.b, q), m.shl(m.shlk(t.a, 1), m.xouk(q, 31)));
            return Par{m.sel(g, a, b), m.sel(g, ar ? m.sark(t.a, 31) : m.k(0), a)};
        };

        switch (op) {
            case 0x00:
                switch (fn) {
                    case 0x00: if (i) W32(rd, m.shlk(B(rt), sa)); break;
                    case 0x02: W32(rd, m.shrk(B(rt), sa)); break;
                    case 0x03: W32(rd, m.sark(B(rt), sa)); break;
                    case 0x04: W32(rd, m.shl(B(rt), m.ek(B(rs), 31))); break;
                    case 0x06: W32(rd, m.shr(B(rt), m.ek(B(rs), 31))); break;
                    case 0x07: W32(rd, m.sar(B(rt), m.ek(B(rs), 31))); break;
                    case 0x08: calcular(B(rs)); break;
                    case 0x09: calcular(B(rs)), W32(rd, m.k(pc + 8)); if (rd == 31) bl.retorno = pc + 8; break;
                    case 0x0A: case 0x0B: {
                        const Par t = G(rt), s = G(rs), d = G(rd);
                        const uint32_t z = m.igualk(m.ou(t.b, t.a), 0), c = fn == 0x0A ? z : nao(z);
                        W(rd, Par{m.sel(c, s.b, d.b), m.sel(c, s.a, d.a)});
                        break;
                    }
                    case 0x0C: m.ajuda(AjSyscall, m.k(i >> 6 & 0xFFFFF), m.k(0)), fim = true; break;
                    case 0x0F: break;
                    case 0x10: W(rd, Par{L(HI), L(HI + 1)}); break;
                    case 0x11: EP(HI, G(rs)); break;
                    case 0x12: W(rd, Par{L(LO), L(LO + 1)}); break;
                    case 0x13: EP(LO, G(rs)); break;
                    case 0x14: W(rd, shl64(G(rt), B(rs))); break;
                    case 0x16: case 0x17: W(rd, shr64(G(rt), B(rs), fn == 0x17)); break;
                    case 0x18: case 0x19: {
                        const uint32_t x = B(rs), y = B(rt), l = m.mul(x, y), h = m.emitir(fn == 0x18 ? Op::MulAltoS : Op::MulAltoU, x, y);
                        EP(LO, Par{l, m.sark(l, 31)}), EP(HI, Par{h, m.sark(h, 31)}), W32(rd, l);
                        break;
                    }
                    case 0x1A: case 0x1B: m.ajuda(AjMulDiv, m.k(i), m.k(0)); break;
                    case 0x20: case 0x21: W32(rd, m.soma(B(rs), B(rt))); break;
                    case 0x22: case 0x23: W32(rd, m.sub(B(rs), B(rt))); break;
                    case 0x24: logico(Op::E, rd, G(rs), G(rt)); break;
                    case 0x25: if (!rt) W(rd, G(rs)); else if (!rs) W(rd, G(rt)); else logico(Op::Ou, rd, G(rs), G(rt)); break;
                    case 0x26: logico(Op::Xou, rd, G(rs), G(rt)); break;
                    case 0x27: { const Par x = G(rs), y = G(rt); W(rd, Par{m.nao(m.ou(x.b, y.b)), m.nao(m.ou(x.a, y.a))}); break; }
                    case 0x28: W0(rd, L(SA)); break;
                    case 0x29: E(SA, m.ek(B(rs), 15)); break;
                    case 0x2A: W0(rd, menor64(G(rs), G(rt), true)); break;
                    case 0x2B: W0(rd, menor64(G(rs), G(rt), false)); break;
                    case 0x2C: case 0x2D: if (!rt) W(rd, G(rs)); else if (!rs) W(rd, G(rt)); else W(rd, soma64(G(rs), G(rt))); break;
                    case 0x2E: case 0x2F: W(rd, sub64(G(rs), G(rt))); break;
                    case 0x38: { const Par t = G(rt); W(rd, sa ? Par{m.shlk(t.b, sa), m.ou(m.shlk(t.a, sa), m.shrk(t.b, 32 - sa))} : t); break; }
                    case 0x3A: { const Par t = G(rt); W(rd, sa ? Par{m.ou(m.shrk(t.b, sa), m.shlk(t.a, 32 - sa)), m.shrk(t.a, sa)} : t); break; }
                    case 0x3B: { const Par t = G(rt); W(rd, sa ? Par{m.ou(m.shrk(t.b, sa), m.shlk(t.a, 32 - sa)), m.sark(t.a, sa)} : t); break; }
                    case 0x3C: W(rd, Par{m.k(0), m.shlk(B(rt), sa)}); break;
                    case 0x3E: W0(rd, m.shrk(A(rt), sa)); break;
                    case 0x3F: W32(rd, m.sark(A(rt), sa)); break;
                    default: parar();
                }
                break;
            case 0x01:
                if ((rt & 0x0C) == 0) {
                    const uint32_t neg = m.shrk(A(rs), 31);
                    condicional(rt & 1 ? nao(neg) : neg, rt & 2);
                    if (rt & 16) W32(31, m.k(pc + 8)), bl.retorno = pc + 8;
                } else if (rt == 0x18) E(SA, m.ek(m.xouk(B(rs), imm), 15));
                else if (rt == 0x19) E(SA, m.shlk(m.ek(m.xouk(B(rs), imm), 7), 1));
                else parar();
                break;
            case 0x02: saltar(((pc + 4) & 0xF0000000u) | (i & 0x3FFFFFF) << 2); break;
            case 0x03: saltar(((pc + 4) & 0xF0000000u) | (i & 0x3FFFFFF) << 2), W32(31, m.k(pc + 8)), bl.retorno = pc + 8; break;
            case 0x04: case 0x14: if (rs == rt) saltar(rel); else condicional(igual64(G(rs), G(rt)), op & 16); break;
            case 0x05: case 0x15: condicional(nao(igual64(G(rs), G(rt))), op & 16); break;
            case 0x06: case 0x16: case 0x07: case 0x17: {
                const Par s = G(rs);
                const uint32_t le = m.ou(m.shrk(s.a, 31), m.igualk(m.ou(s.a, s.b), 0));
                condicional(op & 1 ? nao(le) : le, op & 16);
                break;
            }
            case 0x08: case 0x09: W32(rt, rs ? m.somak(B(rs), imm) : m.k(imm)); break;
            case 0x0A: W0(rt, menor64(G(rs), IMM(), true)); break;
            case 0x0B: W0(rt, menor64(G(rs), IMM(), false)); break;
            case 0x0C: W0(rt, m.ek(B(rs), i & 0xFFFF)); break;
            case 0x0D: W(rt, Par{m.ouk(B(rs), i & 0xFFFF), A(rs)}); break;
            case 0x0E: W(rt, Par{m.xouk(B(rs), i & 0xFFFF), A(rs)}); break;
            case 0x0F: W32(rt, m.k(i << 16)); break;
            case 0x10:
                if (rs == 0) W32(rt, m.ajuda(AjMfc0, m.k(rd | (i & 0x3F) << 8), m.k(0)));
                else if (rs == 4) m.ajuda(AjMtc0, m.k(rd | (i & 0x3F) << 8), B(rt)), fim = true;
                else if (rs == 16 && fn == 0x18) vetor = m.ajuda(AjEret, m.k(0), m.k(0)), fim = true;
                else if (rs == 16 && fn == 0x38) m.ajuda(AjMtc0, m.k(C0Status), m.ouk(L(C0 + C0Status), kStEIE)), fim = true;
                else if (rs == 16 && fn == 0x39) m.ajuda(AjMtc0, m.k(C0Status), m.ek(L(C0 + C0Status), ~kStEIE)), fim = true;
                else if (rs != 16) parar();
                break;
            case 0x11:
                switch (rs) {
                    case 0: W32(rt, L(FPR + rd)); break;
                    case 2: W32(rt, rd < 16 ? m.k(0x2E30) : L(FCR31)); break;
                    case 4: E(FPR + rd, B(rt)); break;
                    case 6: if (rd == 31) E(FCR31, m.ouk(m.ek(B(rt), 0x0083C078), 0x01000001)); break;
                    case 8: { const uint32_t c = m.ek(m.shrk(L(FCR31), 23), 1); condicional(rt & 1 ? c : nao(c), rt & 2); break; }
                    case 20: E(FPR + sa, m.fdeint(L(FPR + rd))); break;
                    case 16: {
                        const uint32_t FD = FPR + sa;
                        const auto x = [&] { return F(rd); };
                        const auto y = [&] { return F(rt); };
                        const auto comp = [&](uint32_t c) { E(FCR31, m.ou(m.ek(L(FCR31), ~kFcrC), m.shlk(c, 23))); };
                        const auto acc = [&] { return L(ACC); };
                        const auto prod = [&] { return m.fmul(x(), y()); };
                        const auto perto = [&](auto g) { m.fmodo(m.k(kModoFpPerto)); const uint32_t v = m.fprende(g()); m.fmodo(m.k(kModoFp)); return v; };
                        switch (fn) {
                            case 0x00: E(FD, m.fsoma(x(), y())); break;
                            case 0x01: E(FD, m.fsub(x(), y())); break;
                            case 0x02: E(FD, prod()); break;
                            case 0x03: {
                                const uint32_t a = L(FPR + rd), b = L(FPR + rt), zb = zero_f(b), pa = x(), pb = y();
                                const uint32_t v = perto([&] { return m.fdiv(pa, pb); });
                                const uint32_t marca = m.sel(zero_f(a), m.k(kFcrI | kFcrSI), m.k(kFcrD | kFcrSD));
                                E(FCR31, m.ou(m.ek(L(FCR31), ~(kFcrI | kFcrD)), m.sel(zb, marca, m.k(0))));
                                E(FD, m.sel(zb, m.ouk(m.ek(m.xou(a, b), kSinal), kFMax), v));
                                break;
                            }
                            case 0x04: {
                                const uint32_t b = L(FPR + rt), zb = zero_f(b), pb = m.fprende(m.fabs(b));
                                const uint32_t v = perto([&] { return m.fraiz(pb); }), neg = m.sel(zb, m.k(0), m.shrk(b, 31));
                                E(FCR31, m.ou(m.ek(L(FCR31), ~(kFcrI | kFcrD)), m.sel(neg, m.k(kFcrI | kFcrSI), m.k(0))));
                                E(FD, m.sel(zb, m.ek(b, kSinal), v));
                                break;
                            }
                            case 0x05: E(FD, m.fabs(L(FPR + rd))); break;
                            case 0x06: E(FD, L(FPR + rd)); break;
                            case 0x07: E(FD, m.fneg(L(FPR + rd))); break;
                            case 0x16: {
                                const uint32_t a = L(FPR + rd), b = L(FPR + rt), zb = zero_f(b), pa = x(), pb = m.fprende(m.fabs(b));
                                const uint32_t v = perto([&] { return m.fdiv(pa, m.fprende(m.fraiz(pb))); });
                                const uint32_t marca = m.sel(m.shrk(b, 31), m.k(kFcrI | kFcrSI), m.k(0));
                                E(FCR31, m.ou(m.ek(L(FCR31), ~(kFcrI | kFcrD)), m.sel(zb, m.k(kFcrD | kFcrSD), marca)));
                                E(FD, m.sel(zb, m.ouk(m.ek(a, kSinal), kFMax), v));
                                break;
                            }
                            case 0x18: E(ACC, m.fsoma(x(), y())); break;
                            case 0x19: E(ACC, m.fsub(x(), y())); break;
                            case 0x1A: E(ACC, prod()); break;
                            case 0x1C: E(FD, m.fsoma(acc(), prod())); break;
                            case 0x1D: E(FD, m.fsub(acc(), prod())); break;
                            case 0x1E: E(ACC, m.fsoma(acc(), prod())); break;
                            case 0x1F: E(ACC, m.fsub(acc(), prod())); break;
                            case 0x24: E(FD, m.fparaint(x(), 1)); break;
                            case 0x28: case 0x29: {  // pela ordem dos bits; os dois negativos, ao contrário
                                const uint32_t a = L(FPR + rd), b = L(FPR + rt), c = m.xou(m.menor_s(a, b), m.shrk(m.e(a, b), 31));
                                E(FD, fn == 0x28 ? m.sel(c, b, a) : m.sel(c, a, b));
                                break;
                            }
                            case 0x30: E(FCR31, m.ek(L(FCR31), ~kFcrC)); break;
                            case 0x32: comp(m.figual(x(), y())); break;
                            case 0x34: comp(m.fmenor(x(), y())); break;
                            case 0x36: comp(m.fmenorig(x(), y())); break;
                            default: break;
                        }
                        break;
                    }
                    default: parar();
                }
                break;
            case 0x12:
                if (rs == 8) condicional(rt & 1 ? m.k(0) : m.k(1), rt & 2);  // BC2: a VU1 nunca está ocupada para o EE
                else vu::macro_traduzir(m, i), fim = vu::macro_fecha(i);
                if (rs == 1) em_palavras &= ~(1u << rt);
                else if (rs == 2 && rt) em_palavras |= 1u << rt;
                break;
            case 0x18: case 0x19: W(rt, rs ? soma64(G(rs), IMM()) : IMM()); break;
            case 0x1A: case 0x1B: case 0x2C: case 0x2D: {
                const uint32_t e = ea();
                m.vesc(TMP, m.vmem(e, 64), 64);
                m.ajuda(AjDesal, m.k(i), e);
                if (op >= 0x2C) m.vmem_esc(e, m.vler(TMP), 64);
                break;
            }
            case 0x1C: {
                const auto bin = [&](Op o, uint8_t l) { WV(rd, m.v2(o, l, V(rs), V(rt))); };
                const auto nib = [&](Op o, uint8_t l) { WV(rd, m.v2(o, l, V(rt), V(rs))); };
                const auto uni = [&](Op o, uint8_t l, uint32_t aux = 0) { WV(rd, m.v1(o, l, V(rt), (uint16_t)aux)); };
                switch (fn) {
                    case 0x10: W(rd, Par{L(HI + 2), L(HI + 3)}); break;
                    case 0x11: EP(HI + 2, G(rs)); break;
                    case 0x12: W(rd, Par{L(LO + 2), L(LO + 3)}); break;
                    case 0x13: EP(LO + 2, G(rs)); break;
                    case 0x00: case 0x01: case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x20: case 0x21: ajuda_d(AjMulDiv); break;
                    case 0x04: case 0x30: case 0x31: ajuda_d(AjMmi); break;
                    case 0x34: uni(Op::VShl, 16, sa & 15); break;
                    case 0x36: uni(Op::VShr, 16, sa & 15); break;
                    case 0x37: uni(Op::VSar, 16, sa & 15); break;
                    case 0x3C: uni(Op::VShl, 32, sa); break;
                    case 0x3E: uni(Op::VShr, 32, sa); break;
                    case 0x3F: uni(Op::VSar, 32, sa); break;
                    case 0x08: case 0x28: case 0x09: case 0x29:
                        switch (fn << 8 | sa) {
                            case 0x0800: bin(Op::VSoma, 32); break;
                            case 0x0801: bin(Op::VSub, 32); break;
                            case 0x0802: bin(Op::VMaiorS, 32); break;
                            case 0x0803: bin(Op::VMaxS, 32); break;
                            case 0x0804: bin(Op::VSoma, 16); break;
                            case 0x0805: bin(Op::VSub, 16); break;
                            case 0x0806: bin(Op::VMaiorS, 16); break;
                            case 0x0807: bin(Op::VMaxS, 16); break;
                            case 0x0808: bin(Op::VSoma, 8); break;
                            case 0x0809: bin(Op::VSub, 8); break;
                            case 0x080A: bin(Op::VMaiorS, 8); break;
                            case 0x0810: bin(Op::VSomaSS, 32); break;
                            case 0x0811: bin(Op::VSubSS, 32); break;
                            case 0x0814: bin(Op::VSomaSS, 16); break;
                            case 0x0815: bin(Op::VSubSS, 16); break;
                            case 0x0818: bin(Op::VSomaSS, 8); break;
                            case 0x0819: bin(Op::VSubSS, 8); break;
                            case 0x0812: nib(Op::VZip1, 32); break;
                            case 0x0816: nib(Op::VZip1, 16); break;
                            case 0x081A: nib(Op::VZip1, 8); break;
                            case 0x0813: nib(Op::VUzp1, 32); break;
                            case 0x0817: nib(Op::VUzp1, 16); break;
                            case 0x081B: nib(Op::VUzp1, 8); break;
                            case 0x081E: case 0x081F: {
                                const uint32_t t = V(rt);
                                const bool ext = sa == 0x1E;
                                const uint32_t mk[4] = {31, 0x3E0, 0x7C00, 0x8000}, n[4] = {3, 6, 9, 16};
                                uint32_t v = 0;
                                for (int k = 0; k < 4; k++) {
                                    const uint32_t c = m.splat(m.k(mk[k]));
                                    const uint32_t p = ext ? m.v1(Op::VShl, 32, m.v2(Op::VE, 32, t, c), (uint16_t)n[k]) : m.v2(Op::VE, 32, m.v1(Op::VShr, 32, t, (uint16_t)n[k]), c);
                                    v = k ? m.v2(Op::VOu, 32, v, p) : p;
                                }
                                WV(rd, v);
                                break;
                            }
                            case 0x2801: uni(Op::VAbsSS, 32); break;
                            case 0x2802: bin(Op::VIgual, 32); break;
                            case 0x2803: bin(Op::VMinS, 32); break;
                            case 0x2804: { const uint32_t s = V(rs), t = V(rt); WV(rd, m.mescla(m.v2(Op::VSub, 16, s, t), m.v2(Op::VSoma, 16, s, t), 12)); break; }
                            case 0x2805: uni(Op::VAbsSS, 16); break;
                            case 0x2806: bin(Op::VIgual, 16); break;
                            case 0x2807: bin(Op::VMinS, 16); break;
                            case 0x280A: bin(Op::VIgual, 8); break;
                            case 0x2810: bin(Op::VSomaSU, 32); break;
                            case 0x2811: bin(Op::VSubSU, 32); break;
                            case 0x2814: bin(Op::VSomaSU, 16); break;
                            case 0x2815: bin(Op::VSubSU, 16); break;
                            case 0x2818: bin(Op::VSomaSU, 8); break;
                            case 0x2819: bin(Op::VSubSU, 8); break;
                            case 0x2812: nib(Op::VZip2, 32); break;
                            case 0x2816: nib(Op::VZip2, 16); break;
                            case 0x281A: nib(Op::VZip2, 8); break;
                            case 0x0908: WV(rd, m.vler(HI)); break;
                            case 0x0909: WV(rd, m.vler(LO)); break;
                            case 0x090A: WV(rd, m.v2(Op::VZip1, 16, V(rt), m.v1(Op::VPerm, 32, V(rs), 0x4E))); break;
                            case 0x090E: nib(Op::VZip1, 64); break;
                            case 0x0912: bin(Op::VE, 32); break;
                            case 0x0913: bin(Op::VXou, 32); break;
                            case 0x091A: uni(Op::VPermH, 32, 0xC6); break;
                            case 0x091B: uni(Op::VPermH, 32, 0x1B); break;
                            case 0x091E: uni(Op::VPerm, 32, 0xC6); break;
                            case 0x091F: uni(Op::VPerm, 32, 0xC9); break;
                            case 0x2908: m.vesc(HI, V(rs)); break;
                            case 0x2909: m.vesc(LO, V(rs)); break;
                            case 0x290A: WV(rd, m.v2(Op::VOu, 32, m.v2(Op::VE, 32, V(rt), m.splat(m.k(0xFFFF))), m.v1(Op::VShl, 32, V(rs), 16))); break;
                            case 0x290E: bin(Op::VZip2, 64); break;
                            case 0x2912: if (!rs) WV(rd, V(rt)); else if (!rt) WV(rd, V(rs)); else bin(Op::VOu, 32); break;
                            case 0x2913: WV(rd, m.v1(Op::VNao, 32, m.v2(Op::VOu, 32, V(rs), V(rt)))); break;
                            case 0x291A: uni(Op::VPermH, 32, 0xD8); break;
                            case 0x291B: uni(Op::VPermH, 32, 0x00); break;
                            case 0x291E: uni(Op::VPerm, 32, 0xD8); break;
                            case 0x281B: case 0x0902: case 0x0903: case 0x2903: ajuda_d(AjMmi); break;
                            case 0x0900: case 0x0904: case 0x090C: case 0x090D: case 0x0910: case 0x0911: case 0x0914: case 0x0915:
                            case 0x091C: case 0x091D: case 0x2900: case 0x290C: case 0x290D: ajuda_d(AjMulDiv); break;
                            default: parar();
                        }
                        break;
                    default: parar();
                }
                break;
            }
            case 0x1E: { const uint32_t v = m.vmem(ea()); WV(rt, v); break; }
            case 0x1F: m.vmem_esc(ea(), V(rt)); break;
            case 0x20: W32(rt, m.ext8(m.ler8(ea()))); break;
            case 0x21: W32(rt, m.ext16(m.ler16(ea()))); break;
            case 0x23: W32(rt, m.ler32(ea())); break;
            case 0x24: W0(rt, m.ler8(ea())); break;
            case 0x25: W0(rt, m.ler16(ea())); break;
            case 0x27: W0(rt, m.ler32(ea())); break;
            case 0x22: {
                const uint32_t e = ea(), n = m.xouk(m.shlk(m.ek(e, 3), 3), 24), v = m.ler32(m.ek(e, ~3u));
                W32(rt, m.ou(m.shl(v, n), m.e(B(rt), m.nao(m.shl(m.k(~0u), n)))));
                break;
            }
            case 0x26: {
                const uint32_t e = ea(), n = m.shlk(m.ek(e, 3), 3), v = m.ler32(m.ek(e, ~3u));
                W(rt, Par{m.ou(m.shr(v, n), m.e(B(rt), m.nao(m.shr(m.k(~0u), n)))), m.sel(n, A(rt), m.sark(v, 31))});
                break;
            }
            case 0x28: m.esc8(ea(), B(rt)); break;
            case 0x29: m.esc16(ea(), B(rt)); break;
            case 0x2B: m.esc32(ea(), B(rt)); break;
            case 0x2A: {
                const uint32_t e = ea(), n = m.xouk(m.shlk(m.ek(e, 3), 3), 24), a = m.ek(e, ~3u), v = m.ler32(a);
                m.esc32(a, m.ou(m.shr(B(rt), n), m.e(v, m.nao(m.shr(m.k(~0u), n)))));
                break;
            }
            case 0x2E: {
                const uint32_t e = ea(), n = m.shlk(m.ek(e, 3), 3), a = m.ek(e, ~3u), v = m.ler32(a);
                m.esc32(a, m.ou(m.shl(B(rt), n), m.e(v, m.nao(m.shl(m.k(~0u), n)))));
                break;
            }
            case 0x2F: case 0x33: break;
            case 0x31: E(FPR + rt, m.ler32(ea())); break;
            case 0x36: if (rt) m.vesc((uint16_t)(vu::VF + 4 * rt), m.vmem(ea())); else m.vmem(ea()); break;
            case 0x3E: m.vmem_esc(ea(), m.vler((uint16_t)(vu::VF + 4 * rt))); break;
            case 0x37: { const uint32_t v = m.vmem(ea(), 64); if (rt) m.vesc((uint16_t)(4 * rt), v, 64), em_palavras &= ~(1u << rt); break; }
            case 0x39: m.esc32(ea(), L(FPR + rt)); break;
            case 0x3F: {
                const uint32_t v = rt && (em_palavras >> rt & 1) ? m.poe(m.splat(B(rt)), 1, A(rt)) : V(rt);
                m.vmem_esc(ea(), v, 64);
                break;
            }
            default: parar();
        }
        pc += 4;
        if (!no_slot && desvio == Cond && provavel) {
            // "Likely" não tomado pula o delay slot.
            m.sai_se(nao(cond_v), pc_desvio + 8);
            desvio = Fixo;
        }
        if (!no_slot && desvio == SemDesvio && !fim) m.fim_instrucao(pc);
        if (no_slot || fim) {
            if (vetor) m.sai(vetor);
            else if (!no_slot) m.sai_k(pc);
            else if (desvio == Fixo) m.sai_k(alvo_k);
            else if (desvio == Cond) m.sai_se(cond_v, alvo_k), m.sai_k(pc_desvio + 8);
            else m.sai(m.ek(alvo_v, ~3u));
            return true;
        }
    }
    if (bl.instrucoes == 0) return false;
    m.sai_k(pc);
    return true;
}
}  // namespace rhemu::ee
