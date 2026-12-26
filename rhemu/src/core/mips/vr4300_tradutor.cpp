#include "vr4300_cpu.hpp"

namespace rhemu::vr4300 {
using namespace rhemu::jit;

namespace {
struct Par { uint32_t b, a; };  // palavras de baixo e de cima

// Só o interpretador: conta rara que mexe na memória de um jeito especial.
bool rara(uint32_t i) {
    const uint32_t op = op_de(i);
    return op == 0x1A || op == 0x1B || op == 0x2C || op == 0x2D || op == 0x34 || op == 0x38 || op == 0x3C;
}
}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& bl) {
    bl = Bloco{};
    bl.pc = pc0;
    const uint32_t bits = mapa.bits_pagina, mask_pag = (1u << bits) - 1, mask_end = mapa.mascara_end();
    const uint32_t modo = pc0 & kPcFR;
    const bool fr = modo != 0;
    Montador m(bl);
    auto buscar = [&](uint32_t pc, uint32_t& inst, bool anotar) -> bool {
        const uint32_t fis = pc & mask_end, pg = fis >> bits, off = fis & mask_pag;
        const uint8_t* p = mapa.de_codigo()[pg];
        if (!p) return false;
        inst = ler_direto(p + off, 4, mapa.grande_endian);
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
    const auto B = [&](uint32_t k) { return k ? m.ler((uint16_t)k) : m.k(0); };
    const auto A = [&](uint32_t k) { return k ? m.ler((uint16_t)(k + ALTO)) : m.k(0); };
    const auto G = [&](uint32_t k) { return Par{B(k), A(k)}; };
    uint32_t vistos = 0;   // registradores de base já conferidos como KSEG0/KSEG1 neste bloco
    uint8_t sabe[32] = {}, resto[32] = {};   // e os bits de baixo que já se sabe de cada um: quais e quanto valem
    const auto esquecer = [&](uint32_t k) { vistos &= ~(1u << k), sabe[k] = 0; };
    const auto W = [&](uint32_t k, Par v) { if (k) esquecer(k), m.esc((uint16_t)k, v.b), m.esc((uint16_t)(k + ALTO), v.a); };
    const auto W32 = [&](uint32_t k, uint32_t v) { if (k) esquecer(k), m.esc((uint16_t)k, v), m.esc((uint16_t)(k + ALTO), m.sark(v, 31)); };
    const auto W0 = [&](uint32_t k, uint32_t v) { W(k, Par{v, m.k(0)}); };
    const auto L = [&](uint32_t r) { return m.ler((uint16_t)r); };
    const auto E = [&](uint32_t r, uint32_t v) { m.esc((uint16_t)r, v); };
    const auto EP = [&](uint32_t r, Par v) { E(r, v.b), E(r + 1, v.a); };
    const auto soma64 = [&](Par x, Par y) { const uint32_t l = m.soma(x.b, y.b); return Par{l, m.soma(m.soma(x.a, y.a), m.menor_u(l, x.b))}; };
    const auto sub64 = [&](Par x, Par y) { const uint32_t v = m.menor_u(x.b, y.b); return Par{m.sub(x.b, y.b), m.sub(m.sub(x.a, y.a), v)}; };
    const auto menor64 = [&](Par x, Par y, bool sinal) { return m.sel(m.igual(x.a, y.a), m.menor_u(x.b, y.b), sinal ? m.menor_s(x.a, y.a) : m.menor_u(x.a, y.a)); };
    const auto igual64 = [&](Par x, Par y) { return m.igualk(m.ou(m.xou(x.b, y.b), m.xou(x.a, y.a)), 0); };
    const auto nao = [&](uint32_t c) { return m.xouk(c, 1); };

    enum { SemDesvio, Fixo, Cond, Calc } desvio = SemDesvio;
    uint32_t alvo_k = 0, cond_v = 0, alvo_v = 0, pc_desvio = 0;
    bool provavel = false, fpu_vista = false;
    uint32_t pc = pc0 & ~3u;
    while (true) {
        uint32_t i = 0;
        const bool no_slot = desvio != SemDesvio;
        if (!buscar(pc, i, false)) break;
        if (!no_slot) {
            if (bl.instrucoes >= max_instrucoes || bl.insts.size() > 2400) break;
            uint32_t prox = 0;
            bool fpu = usa_cop1(i), so_interp = rara(i);
            if (eh_desvio(i)) {
                if (!buscar(pc + 4, prox, false) || eh_desvio(prox) || rara(prox) || (op_de(prox) == 0x10 && prox >> 21 != 0x200)) so_interp = true;
                fpu |= usa_cop1(prox);
            }
            if (so_interp) {
                if (bl.instrucoes == 0) return false;
                break;
            }
            if (fpu && !fpu_vista) {
                m.sai_se(m.igualk(m.ek(L(C0 + C0Status), kStCU1), 0), pc | modo | kPcInterp);
                fpu_vista = true;
            }
            // Fora de KSEG0/KSEG1 o acesso pode faltar na TLB: quem faz é o interpretador (o desvio vai junto com o dele).
            const uint32_t mem = eh_desvio(i) ? prox : i, base = rs_de(mem);
            if (eh_memoria(mem) && !(vistos >> base & 1)) {
                m.sai_se(m.xouk(m.igualk(m.shrk(B(base), 30), 2), 1), pc | modo | kPcInterp);
                vistos |= 1u << base;
            }
            // Endereço desalinhado: também é do interpretador, que entra na exceção. Só confere o que ainda não sabe da base.
            if (const uint32_t al = alinhamento(mem)) {
                const uint32_t quer = (0u - imm_s(mem)) & al;
                if ((sabe[base] & al) != al) {
                    m.sai_se(m.xouk(m.igualk(m.ek(m.somak(B(base), imm_s(mem)), al), 0), 1), pc | modo | kPcInterp);
                    sabe[base] = (uint8_t)al, resto[base] = (uint8_t)quer;
                } else if ((resto[base] & al) != quer) so_interp = true;
            }
            if (op_de(i) == 0 && (fn_de(i) & 0x3E) == 8) m.sai_se(m.xouk(m.igualk(m.ek(B(rs_de(i)), 3), 0), 1), pc | modo | kPcInterp);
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
        uint32_t vetor = 0, cond_exc = 0;
        enum { Segue, Fecha, Sempre, Talvez } fim = Segue;  // Sempre: sai para `vetor`; Talvez: só se vetor != 0
        const auto excecao = [&](uint32_t cod, uint32_t cop = 0) { vetor = m.ajuda(AjExcecao, m.k(cod | (no_slot ? 0x100u : 0) | cop << 9), m.k(pc)), fim = Sempre; };
        const auto se_excecao = [&](uint32_t cond, bool trap) { cond_exc = cond, vetor = m.ajuda(AjSeExcecao, cond, m.k(pc | (no_slot ? 1u : 0) | (trap ? 2u : 0))), fim = Talvez; };
        const auto saltar = [&](uint32_t alvo) { desvio = Fixo, alvo_k = alvo, pc_desvio = pc, provavel = false; };
        const auto calcular = [&](uint32_t v) { desvio = Calc, alvo_v = v, pc_desvio = pc, provavel = false; };
        const auto condicional = [&](uint32_t c, bool likely) { desvio = Cond, cond_v = c, alvo_k = rel, pc_desvio = pc, provavel = likely; };
        const auto estouro = [&](uint32_t d, uint32_t x, uint32_t y, bool sub) {
            const uint32_t v = sub ? m.sub(x, y) : m.soma(x, y);
            const uint32_t ov = m.shrk(sub ? m.e(m.xou(x, y), m.xou(x, v)) : m.e(m.xou(x, v), m.xou(y, v)), 31);
            const Par antigo = G(d);
            se_excecao(ov, false);
            if (d) W(d, Par{m.sel(ov, antigo.b, v), m.sel(ov, antigo.a, m.sark(v, 31))});
        };
        const auto estouro64 = [&](uint32_t d, Par x, Par y, bool sub) {
            const Par v = sub ? sub64(x, y) : soma64(x, y), antigo = G(d);
            const uint32_t ov = m.shrk(sub ? m.e(m.xou(x.a, y.a), m.xou(x.a, v.a)) : m.e(m.xou(x.a, v.a), m.xou(y.a, v.a)), 31);
            se_excecao(ov, false);
            if (d) W(d, Par{m.sel(ov, antigo.b, v.b), m.sel(ov, antigo.a, v.a)});
        };
        const auto ler64 = [&](uint32_t e) { const uint32_t a = m.ler32(e); return Par{m.ler32(m.somak(e, 4)), a}; };
        const auto esc64 = [&](uint32_t e, Par v) { m.esc32(e, v.a), m.esc32(m.somak(e, 4), v.b); };
        const auto logico = [&](Op o, uint32_t d, Par x, Par y) { W(d, Par{m.emitir(o, x.b, y.b), m.emitir(o, x.a, y.a)}); };

        switch (op) {
            case 0x00:
                switch (fn) {
                    case 0x00: if (i) W32(rd, m.shlk(B(rt), sa)); break;
                    case 0x02: W32(rd, m.shrk(B(rt), sa)); break;
                    case 0x03: W32(rd, sa ? m.ou(m.shrk(B(rt), sa), m.shlk(A(rt), 32 - sa)) : B(rt)); break;
                    case 0x04: W32(rd, m.shl(B(rt), m.ek(B(rs), 31))); break;
                    case 0x06: W32(rd, m.shr(B(rt), m.ek(B(rs), 31))); break;
                    case 0x07: { const uint32_t n = m.ek(B(rs), 31); W32(rd, m.ou(m.shr(B(rt), n), m.shl(m.shlk(A(rt), 1), m.xouk(n, 31)))); break; }
                    case 0x08: calcular(B(rs)); break;
                    case 0x09: calcular(B(rs)), W32(rd, m.k(pc + 8)); if (rd == 31) bl.retorno = (pc + 8) | modo; break;
                    case 0x0C: excecao(ExcSys); break;
                    case 0x0D: excecao(ExcBp); break;
                    case 0x0F: break;
                    case 0x10: W(rd, Par{L(HI), L(HI + 1)}); break;
                    case 0x11: EP(HI, G(rs)); break;
                    case 0x12: W(rd, Par{L(LO), L(LO + 1)}); break;
                    case 0x13: EP(LO, G(rs)); break;
                    case 0x14: case 0x16: case 0x17: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: m.ajuda(AjLongo, m.k(i), m.k(0)); break;
                    case 0x18: case 0x19: {
                        const uint32_t x = B(rs), y = B(rt), l = m.mul(x, y), h = m.emitir(fn == 0x18 ? Op::MulAltoS : Op::MulAltoU, x, y);
                        EP(LO, Par{l, m.sark(l, 31)}), EP(HI, Par{h, m.sark(h, 31)});
                        break;
                    }
                    case 0x20: estouro(rd, B(rs), B(rt), false); break;
                    case 0x21: W32(rd, m.soma(B(rs), B(rt))); break;
                    case 0x22: estouro(rd, B(rs), B(rt), true); break;
                    case 0x23: W32(rd, m.sub(B(rs), B(rt))); break;
                    case 0x24: logico(Op::E, rd, G(rs), G(rt)); break;
                    case 0x25: if (!rt) W(rd, G(rs)); else if (!rs) W(rd, G(rt)); else logico(Op::Ou, rd, G(rs), G(rt)); break;
                    case 0x26: logico(Op::Xou, rd, G(rs), G(rt)); break;
                    case 0x27: { const Par x = G(rs), y = G(rt); W(rd, Par{m.nao(m.ou(x.b, y.b)), m.nao(m.ou(x.a, y.a))}); break; }
                    case 0x2A: W0(rd, menor64(G(rs), G(rt), true)); break;
                    case 0x2B: W0(rd, menor64(G(rs), G(rt), false)); break;
                    case 0x2C: estouro64(rd, G(rs), G(rt), false); break;
                    case 0x2D: if (!rt) W(rd, G(rs)); else W(rd, soma64(G(rs), G(rt))); break;
                    case 0x2E: estouro64(rd, G(rs), G(rt), true); break;
                    case 0x2F: W(rd, sub64(G(rs), G(rt))); break;
                    case 0x30: se_excecao(nao(menor64(G(rs), G(rt), true)), true); break;
                    case 0x31: se_excecao(nao(menor64(G(rs), G(rt), false)), true); break;
                    case 0x32: se_excecao(menor64(G(rs), G(rt), true), true); break;
                    case 0x33: se_excecao(menor64(G(rs), G(rt), false), true); break;
                    case 0x34: se_excecao(igual64(G(rs), G(rt)), true); break;
                    case 0x36: se_excecao(nao(igual64(G(rs), G(rt))), true); break;
                    case 0x38: { const Par t = G(rt); W(rd, sa ? Par{m.shlk(t.b, sa), m.ou(m.shlk(t.a, sa), m.shrk(t.b, 32 - sa))} : t); break; }
                    case 0x3A: { const Par t = G(rt); W(rd, sa ? Par{m.ou(m.shrk(t.b, sa), m.shlk(t.a, 32 - sa)), m.shrk(t.a, sa)} : t); break; }
                    case 0x3B: { const Par t = G(rt); W(rd, sa ? Par{m.ou(m.shrk(t.b, sa), m.shlk(t.a, 32 - sa)), m.sark(t.a, sa)} : t); break; }
                    case 0x3C: W(rd, Par{m.k(0), m.shlk(B(rt), sa)}); break;
                    case 0x3E: W0(rd, m.shrk(A(rt), sa)); break;
                    case 0x3F: W32(rd, m.sark(A(rt), sa)); break;
                    default: excecao(ExcRI);
                }
                break;
            case 0x01:
                if (rt < 4 || (rt >= 16 && rt < 20)) {
                    const uint32_t neg = m.shrk(A(rs), 31);
                    condicional(rt & 1 ? nao(neg) : neg, rt & 2);
                    if (rt & 16) W32(31, m.k(pc + 8)), bl.retorno = (pc + 8) | modo;
                } else switch (rt) {
                    case 8: se_excecao(nao(menor64(G(rs), IMM(), true)), true); break;
                    case 9: se_excecao(nao(menor64(G(rs), IMM(), false)), true); break;
                    case 10: se_excecao(menor64(G(rs), IMM(), true), true); break;
                    case 11: se_excecao(menor64(G(rs), IMM(), false), true); break;
                    case 12: se_excecao(igual64(G(rs), IMM()), true); break;
                    case 14: se_excecao(nao(igual64(G(rs), IMM())), true); break;
                    default: excecao(ExcRI);
                }
                break;
            case 0x02: saltar(((pc + 4) & 0xF0000000u) | (i & 0x3FFFFFF) << 2); break;
            case 0x03: saltar(((pc + 4) & 0xF0000000u) | (i & 0x3FFFFFF) << 2), W32(31, m.k(pc + 8)), bl.retorno = (pc + 8) | modo; break;
            case 0x04: case 0x14: if (rs == rt) saltar(rel); else condicional(igual64(G(rs), G(rt)), op & 16); break;
            case 0x05: case 0x15: condicional(nao(igual64(G(rs), G(rt))), op & 16); break;
            case 0x06: case 0x16: case 0x07: case 0x17: {
                const Par s = G(rs);
                const uint32_t le = m.ou(m.shrk(s.a, 31), m.igualk(m.ou(s.a, s.b), 0));
                condicional(op & 1 ? nao(le) : le, op & 16);
                break;
            }
            case 0x08: estouro(rt, B(rs), m.k(imm), false); break;
            case 0x09: W32(rt, rs ? m.somak(B(rs), imm) : m.k(imm)); break;
            case 0x0A: W0(rt, menor64(G(rs), IMM(), true)); break;
            case 0x0B: W0(rt, menor64(G(rs), IMM(), false)); break;
            case 0x0C: W0(rt, m.ek(B(rs), i & 0xFFFF)); break;
            case 0x0D: W(rt, Par{m.ouk(B(rs), i & 0xFFFF), A(rs)}); break;
            case 0x0E: W(rt, Par{m.xouk(B(rs), i & 0xFFFF), A(rs)}); break;
            case 0x0F: W32(rt, m.k(i << 16)); break;
            case 0x10:
                if (rs == 0 || rs == 1) W32(rt, m.ajuda(AjMfc0, m.k(rd), m.k(0)));
                else if (rs == 4 || rs == 5) {
                    m.ajuda(AjMtc0, m.k(rd), B(rt));
                    if (rd == C0Status || rd == C0Cause || rd == C0Compare || rd == C0Count || rd == C0EntryHi) fim = Fecha;
                } else if (rs == 16 && fn == 24) vetor = m.ajuda(AjEret, m.k(0), m.k(0)), fim = Sempre;
                else if (rs == 16) m.ajuda(AjTlb, m.k(fn), m.k(0)), fim = Fecha;
                else excecao(ExcRI);
                break;
            case 0x11: {
                const uint32_t FS = f32(rd, fr), FT = f32(rt, fr), FD = f32(sa, fr);
                switch (rs) {
                    case 0: W32(rt, L(FS)); break;
                    case 1: { const uint32_t z = f64(rd, fr); W(rt, Par{L(z), L(z + 1)}); break; }
                    case 2: W32(rt, rd == 31 ? L(FCR31) : m.k(rd == 0 ? 0xA00 : 0)); break;
                    case 4: E(FS, B(rt)); break;
                    case 5: EP(f64(rd, fr), G(rt)); break;
                    case 6:
                        if (rd != 31) break;
                        {
                            const uint32_t v = B(rt);
                            m.ajuda(AjCtc1, v, m.k(0));
                            m.fmodo(m.ou(m.ek(v, 3), m.ek(m.shrk(v, 22), 4)));
                        }
                        fim = Fecha;
                        break;
                    case 8: { const uint32_t c = m.ek(m.shrk(L(FCR31), 23), 1); condicional(rt & 1 ? c : nao(c), rt & 2); break; }
                    case 16: {
                        const auto por_c = [&](uint32_t c) { E(FCR31, m.ou(m.ek(L(FCR31), ~(1u << 23)), m.shlk(c, 23))); };
                        const auto int_de = [&](uint16_t md) {
                            // Fora da faixa e NaN: 7FFFFFFF, como no chip (a IR satura no menor número).
                            const uint32_t x = L(FS), v = m.fparaint(x, md), dentro = m.fmenorig(m.k(0xCF000000u), x);
                            E(FD, m.sel(dentro, v, m.k(0x7FFFFFFFu)));
                        };
                        switch (fn) {
                            case 0: E(FD, m.fsoma(L(FS), L(FT))); break;
                            case 1: E(FD, m.fsub(L(FS), L(FT))); break;
                            case 2: E(FD, m.fmul(L(FS), L(FT))); break;
                            case 3: E(FD, m.fdiv(L(FS), L(FT))); break;
                            case 4: E(FD, m.fraiz(L(FS))); break;
                            case 5: E(FD, m.fabs(L(FS))); break;
                            case 6: if (fr) { const Par v{L(FS), L(FS + 1)}; EP(FD, v); } else E(FD, L(FS)); break;
                            case 7: E(FD, m.fneg(L(FS))); break;
                            case 12: case 13: case 14: case 15: int_de((uint16_t)(fn - 12)); break;
                            case 36: int_de(4); break;
                            case 48: case 56: por_c(m.k(0)); break;
                            case 50: case 58: por_c(m.figual(L(FS), L(FT))); break;
                            case 52: case 60: por_c(m.fmenor(L(FS), L(FT))); break;
                            case 54: case 62: por_c(m.fmenorig(L(FS), L(FT))); break;
                            default: m.ajuda(AjFp, m.k(i), m.k(0));
                        }
                        break;
                    }
                    case 17:
                        if (fn == 6) { const uint32_t z = f64(rd, fr); const Par v{L(z), L(z + 1)}; EP(f64(sa, fr), v); }
                        else m.ajuda(AjFp, m.k(i), m.k(0));
                        break;
                    case 20: if (fn == 32) E(FD, m.fdeint(L(FS))); else m.ajuda(AjFp, m.k(i), m.k(0)); break;
                    case 21: m.ajuda(AjFp, m.k(i), m.k(0)); break;
                    default: excecao(ExcRI);
                }
                break;
            }
            case 0x18: estouro64(rt, G(rs), IMM(), false); break;
            case 0x19: W(rt, soma64(G(rs), IMM())); break;
            case 0x20: W32(rt, m.ext8(m.ler8(ea()))); break;
            case 0x21: W32(rt, m.ext16(m.ler16(ea()))); break;
            case 0x23: W32(rt, m.ler32(ea())); break;
            case 0x24: W0(rt, m.ler8(ea())); break;
            case 0x25: W0(rt, m.ler16(ea())); break;
            case 0x27: W0(rt, m.ler32(ea())); break;
            case 0x22: case 0x26: {
                const uint32_t e = ea(), pos = m.shlk(m.ek(e, 3), 3), v = m.ler32(m.ek(e, ~3u)), um = m.k(~0u), t = B(rt);
                if (op == 0x22) W32(rt, m.ou(m.shl(v, pos), m.e(t, m.nao(m.shl(um, pos)))));
                else { const uint32_t n = m.xouk(pos, 24); W32(rt, m.ou(m.shr(v, n), m.e(t, m.nao(m.shr(um, n))))); }
                break;
            }
            case 0x28: m.esc8(ea(), B(rt)); break;
            case 0x29: m.esc16(ea(), B(rt)); break;
            case 0x2B: m.esc32(ea(), B(rt)); break;
            case 0x2A: case 0x2E: {
                const uint32_t e = ea(), pos = m.shlk(m.ek(e, 3), 3), a = m.ek(e, ~3u), v = m.ler32(a), um = m.k(~0u), t = B(rt);
                if (op == 0x2A) m.esc32(a, m.ou(m.shr(t, pos), m.e(v, m.nao(m.shr(um, pos)))));
                else { const uint32_t n = m.xouk(pos, 24); m.esc32(a, m.ou(m.shl(t, n), m.e(v, m.nao(m.shl(um, n))))); }
                break;
            }
            case 0x2F: break;
            case 0x30: W32(rt, m.ler32(ea())), E(LL, m.k(1)); break;
            case 0x31: E(f32(rt, fr), m.ler32(ea())); break;
            case 0x35: EP(f64(rt, fr), ler64(ea())); break;
            case 0x37: W(rt, ler64(ea())); break;
            case 0x39: m.esc32(ea(), L(f32(rt, fr))); break;
            case 0x3D: { const uint32_t z = f64(rt, fr); esc64(ea(), Par{L(z), L(z + 1)}); break; }
            case 0x3F: esc64(ea(), G(rt)); break;
            default: excecao(ExcRI);
        }
        pc += 4;
        if (!no_slot && desvio == Cond && provavel) {
            // "Likely" não tomado pula o delay slot.
            m.sai_se(nao(cond_v), (pc_desvio + 8) | modo);
            desvio = Fixo;
        }
        if (!no_slot && desvio == SemDesvio && fim == Segue) m.fim_instrucao(pc | modo);
        if (no_slot || fim != Segue) {
            // Para onde vai depois desta instrução.
            const auto destino = [&] {
                if (!no_slot) return m.k(pc | modo);
                if (desvio == Fixo) return m.k(alvo_k | modo);
                if (desvio == Cond) return m.sel(cond_v, m.k(alvo_k | modo), m.k((pc_desvio + 8) | modo));
                return m.ou(m.ek(alvo_v, ~3u), m.k(modo));
            };
            if (fim == Sempre) m.sai(vetor);
            else if (fim == Talvez) m.sai(m.sel(cond_exc, vetor, destino()));
            else if (fim == Fecha) {  // o Status pode ter mudado o FR
                const uint32_t d = destino();
                m.sai(m.ou(m.ek(d, ~3u), m.ek(m.shrk(L(C0 + C0Status), 25), kPcFR)));
            } else if (desvio == Fixo) m.sai_k(alvo_k | modo);
            else if (desvio == Cond) m.sai_se(cond_v, alvo_k | modo), m.sai_k((pc_desvio + 8) | modo);
            else m.sai(destino());
            return true;
        }
    }
    if (bl.instrucoes == 0) return false;
    m.sai_k(pc | modo);
    return true;
}

}  // namespace rhemu::vr4300
