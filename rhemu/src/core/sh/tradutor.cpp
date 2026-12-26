#include "tradutor.hpp"

namespace rhemu::sh {
using namespace rhemu::jit;

namespace {
uint32_t reg_ctl(uint32_t k) {  // campo de STC e LDC, menos o SR
    static const uint8_t t[5] = {SR, GBR, VBR, SSR, SPC};
    return k < 5 ? t[k] : (uint32_t)RB + (k & 7);
}
}  // namespace

template <Modelo K>
bool TradutorSh<K>::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    constexpr bool S4 = K == Modelo::Sh4;
    b = Bloco{};
    b.pc = pc0;
    const uint32_t bits = mapa.bits_pagina, mask_pag = (1u << bits) - 1, mask_end = mapa.mascara_end();
    // O modo (PR e SZ do FPSCR) vale para o bloco inteiro: vai nos destinos fixos.
    const uint32_t modo = S4 ? pc0 & kPcModo : 0;
    const bool pr = modo & kPcPR, sz = modo & kPcSZ, virt = S4 && mmu;
    Montador m(b);
    // `pc` anda sem os bits do modo, igual à referência; a busca usa o endereço com eles, como o executor.
    auto buscar = [&](uint32_t pc, uint32_t& inst, bool anotar) -> bool {
        const uint32_t fis = (pc | modo) & mask_end, pg = fis >> bits, off = fis & mask_pag;
        const uint8_t* p = mapa.de_codigo()[pg];
        if (!p) return false;
        inst = ler_direto(p + off, 2, mapa.grande_endian);
        if (!anotar) return true;
        for (auto& t : b.trechos)
            if (t.pagina == pg) {
                if (off < t.ini) t.ini = off;
                if (off + 2 > t.fim) t.fim = off + 2;
                return true;
            }
        b.trechos.push_back(Trecho{pg, p, off, off + 2});
        return true;
    };
    const auto R = [&](uint32_t k) { return m.ler((uint16_t)k); };
    const auto W = [&](uint32_t k, uint32_t v) { m.esc((uint16_t)k, v); };
    const auto dest_k = [&](uint32_t pc) { return S4 ? (pc & ~kPcModo) | modo : pc; };
    // Bits do modo lidos do FPSCR de agora (depois de uma troca).
    const auto dest_v = [&](uint32_t v) {
        if (!S4) return v;
        const uint32_t f = R(FPSCR);
        return m.ou(m.ek(v, ~kPcModo), m.ou(m.shlk(m.ek(f, kFpPR), 11), m.shlk(m.ek(f, kFpSZ), 8)));
    };
    const auto sr = [&] { return m.ou(m.ou(R(SR), R(T)), m.ou(m.shlk(R(Q), 8), m.shlk(R(M), 9))); };

    enum { SemDesvio, Fixo, Cond, Calc } desvio = SemDesvio;
    uint32_t alvo_k = 0, cond_v = 0, alvo_v = 0, pc_desvio = 0;
    uint32_t pc = S4 ? pc0 & ~kPcModo : pc0;
    while (true) {
        uint32_t i = 0;
        const bool no_slot = desvio != SemDesvio;
        if (!buscar(pc, i, false)) break;
        if (!no_slot) {
            if (b.instrucoes >= max_instrucoes || b.insts.size() > 2000) break;
            if (eh_desvio(i)) {
                uint32_t prox = 0;
                // Desvio, TRAPA ou troca de modo no delay slot: o interpretador faz.
                if (!buscar(pc + 2, prox, false) || eh_desvio(prox) || (prox >> 8) == 0xC3 || (prox >> 8) == 0x89 || (prox >> 8) == 0x8B || prox == 0xF3FD) {
                    if (b.instrucoes == 0) return false;
                    break;
                }
            }
        }
        buscar(pc, i, true);
        b.instrucoes++;
        b.bytes += 2;
        m.ciclos(ciclos_de(i, K));
        const uint32_t n = i >> 8 & 15, mm = i >> 4 & 15, d = i & 15, im = i & 255;
        const uint32_t ims = (uint32_t)(int32_t)(int8_t)im;
        bool fim = false, troca = false;   // fim = fecha o bloco; troca = o modo do PC pode ter mudado
        const auto saltar = [&](uint32_t alvo) { pc_desvio = pc, alvo_k = alvo, desvio = Fixo; };
        const auto calcular = [&](uint32_t v) { pc_desvio = pc, alvo_v = v, desvio = Calc; };
        const auto ilegal = [&] { m.ajuda(AjIlegal, m.k(i), m.k(pc)); };
        const auto ctl = [&](uint32_t k) { return k == 0 ? sr() : R(reg_ctl(k)); };
        const auto por_ctl = [&](uint32_t k, uint32_t v) {
            if (k) return W(reg_ctl(k), v);
            m.ajuda(AjSr, v, m.k(0));
            fim = true;
        };
        const auto tem_ctl = [&](uint32_t k) { return k < 3 || (S4 && (k < 5 || k >= 8)); };
        const auto por_fp = [&](uint32_t v) {
            m.ajuda(AjFpscr, v, m.k(0));
            m.fmodo(m.ou(m.ek(v, 3), m.ek(m.shrk(v, 16), 4)));
            fim = troca = true;
        };
        static const uint8_t sis[3] = {MACH, MACL, PR};
        // Com a MMU, o acesso que faltou sai antes de a instrução mudar qualquer registrador.
        const auto falta = [&] { if (virt) m.sai_se(m.ek(R(kRegCodigoEscrito), kFaltou), dest_k(no_slot ? pc_desvio : pc)); };
        const auto espera = [&](uint16_t linha, uint32_t e) { if (!S4) m.ciclos_tab(linha, m.xou(m.xou(e, m.shrk(e, 7)), m.shrk(e, 2))); };
        const auto L8 = [&](uint32_t e) { const uint32_t v = m.ler8(e); return falta(), espera(EspLe16, e), v; };
        const auto L16 = [&](uint32_t e) { const uint32_t v = m.ler16(e); return falta(), espera(EspLe16, e), v; };
        const auto L32 = [&](uint32_t e) { const uint32_t v = m.ler32(e); return falta(), espera(EspLe32, e), v; };
        const auto E8 = [&](uint32_t e, uint32_t v) { m.esc8(e, v), falta(), espera(EspEsc16, e); };
        const auto E16 = [&](uint32_t e, uint32_t v) { m.esc16(e, v), falta(), espera(EspEsc16, e); };
        const auto E32 = [&](uint32_t e, uint32_t v) { m.esc32(e, v), falta(), espera(EspEsc32, e); };
        const auto empilha = [&](uint32_t v) { const uint32_t e = m.subk(R(n), 4); E32(e, v), W(n, e); };
        const auto desempilha = [&] { const uint32_t e = R(n), v = L32(e); W(n, m.somak(e, 4)); return v; };
        const uint32_t rel8 = pc + 4 + 2 * ims, rel12 = pc + 4 + 2 * (uint32_t)((int32_t)(i << 20) >> 20);

        switch (i >> 12) {
            case 0x0:
                switch (d) {
                    case 2: if (tem_ctl(mm)) W(n, ctl(mm)); else ilegal(); break;
                    case 3:
                        if (mm == 0 || mm == 2) {
                            calcular(m.somak(R(n), pc + 4));
                            if (mm == 0) W(PR, m.k(pc + 4)), b.retorno = dest_k(pc + 4);
                        } else if (S4 && mm == 8) {
                            const uint32_t e = R(n);
                            E32(m.sel(m.igualk(m.shrk(e, 26), 0x38), m.ouk(e, kPrefFila), m.k(kPrefNada)), m.k(0));
                        } else if (S4 && mm >= 9 && mm <= 11) {
                        } else if (S4 && mm == 12) E32(R(n), R(0));
                        else ilegal();
                        break;
                    case 4: E8(m.soma(R(0), R(n)), R(mm)); break;
                    case 5: E16(m.soma(R(0), R(n)), R(mm)); break;
                    case 6: E32(m.soma(R(0), R(n)), R(mm)); break;
                    case 7: W(MACL, m.mul(R(n), R(mm))); break;
                    case 8:
                        if (mm < 2) W(T, m.k(mm));
                        else if (mm == 2) W(MACH, m.k(0)), W(MACL, m.k(0));
                        else if (S4 && mm == 3) E32(m.k(kLdtlb), m.k(0));
                        else if (S4 && mm == 4) W(SR, m.ek(R(SR), ~kSrS));
                        else if (S4 && mm == 5) W(SR, m.ouk(R(SR), kSrS));
                        else ilegal();
                        break;
                    case 9:
                        if (mm == 0) {}
                        else if (mm == 1) W(T, m.k(0)), W(M, m.k(0)), W(Q, m.k(0));
                        else if (mm == 2) W(n, R(T));
                        else ilegal();
                        break;
                    case 10:
                        if (mm < 3) W(n, R(sis[mm]));
                        else if (S4 && (mm == 3 || mm == 5 || mm == 6 || mm == 15)) W(n, R(mm == 3 ? SGR : mm == 5 ? FPUL : mm == 6 ? FPSCR : DBR));
                        else ilegal();
                        break;
                    case 11:
                        if (mm == 0) calcular(R(PR));
                        else if (mm == 1) m.ajuda(AjDormir, m.k(0), m.k(0)), fim = true;
                        else if (mm == 2 && S4) calcular(R(SPC)), m.ajuda(AjSr, R(SSR), m.k(0));
                        else if (mm == 2) {
                            const uint32_t e = R(15), a = L32(e), s = L32(m.somak(e, 4));
                            W(15, m.somak(e, 8)), calcular(a), m.ajuda(AjSr, s, m.k(0));
                        } else ilegal();
                        break;
                    case 12: W(n, m.ext8(L8(m.soma(R(0), R(mm))))); break;
                    case 13: W(n, m.ext16(L16(m.soma(R(0), R(mm))))); break;
                    case 14: W(n, L32(m.soma(R(0), R(mm)))); break;
                    case 15: {
                        const uint32_t e = R(n), x = L32(e), e2 = m.somak(e, 4), f = n == mm ? e2 : R(mm), y = L32(f);
                        W(n, e2), W(mm, m.somak(f, 4));
                        m.ajuda(AjMacL, x, y);
                        break;
                    }
                    default: ilegal();
                }
                break;
            case 0x1: E32(m.somak(R(n), 4 * d), R(mm)); break;
            case 0x2:
                switch (d) {
                    case 0: E8(R(n), R(mm)); break;
                    case 1: E16(R(n), R(mm)); break;
                    case 2: E32(R(n), R(mm)); break;
                    case 4: case 5: case 6: {
                        const uint32_t v = R(mm), e = m.subk(R(n), 1u << (d - 4));
                        d == 4 ? E8(e, v) : d == 5 ? E16(e, v) : E32(e, v);
                        W(n, e);
                        break;
                    }
                    case 7: { const uint32_t q = m.shrk(R(n), 31), z = m.shrk(R(mm), 31); W(Q, q), W(M, z), W(T, m.xou(q, z)); break; }
                    case 8: W(T, m.igualk(n == mm ? R(n) : m.e(R(n), R(mm)), 0)); break;
                    case 9: W(n, m.e(R(n), R(mm))); break;
                    case 10: W(n, m.xou(R(n), R(mm))); break;
                    case 11: W(n, m.ou(R(n), R(mm))); break;
                    case 12: {
                        const uint32_t x = m.xou(R(n), R(mm));
                        uint32_t t = m.igualk(m.ek(x, 0xFF), 0);
                        for (uint32_t z = 0xFF00; z; z <<= 8) t = m.ou(t, m.igualk(m.ek(x, z), 0));
                        W(T, t);
                        break;
                    }
                    case 13: W(n, m.ou(m.shlk(R(mm), 16), m.shrk(R(n), 16))); break;
                    case 14: W(MACL, m.mul(m.ek(R(n), 0xFFFF), m.ek(R(mm), 0xFFFF))); break;
                    case 15: W(MACL, m.mul(m.ext16(R(n)), m.ext16(R(mm)))); break;
                    default: ilegal();
                }
                break;
            case 0x3: {
                const uint32_t x = R(n), y = R(mm);
                switch (d) {
                    case 0: W(T, m.igual(x, y)); break;
                    case 2: W(T, m.xouk(m.menor_u(x, y), 1)); break;
                    case 3: W(T, m.xouk(m.menor_s(x, y), 1)); break;
                    case 4: {
                        const uint32_t z = R(M), v = m.ou(m.shlk(x, 1), R(T)), sub = m.igual(R(Q), z), som = m.soma(v, y);
                        const uint32_t vai = m.sel(sub, m.menor_u(v, y), m.menor_u(som, v));
                        const uint32_t q = m.xou(m.xou(m.shrk(x, 31), vai), z);
                        W(n, m.sel(sub, m.sub(v, y), som)), W(Q, q), W(T, m.igual(q, z));
                        break;
                    }
                    case 5: W(MACH, m.emitir(Op::MulAltoU, x, y)), W(MACL, m.mul(x, y)); break;
                    case 6: W(T, m.menor_u(y, x)); break;
                    case 7: W(T, m.menor_s(y, x)); break;
                    case 8: W(n, m.sub(x, y)); break;
                    case 10: { const uint32_t v = m.subf(32, x, y, R(T)); W(n, v), W(T, m.xouk(m.carry(v), 1)); break; }
                    case 11: { const uint32_t v = m.subf(32, x, y, m.k(0)); W(n, v), W(T, m.overflow(v)); break; }
                    case 12: W(n, m.soma(x, y)); break;
                    case 13: W(MACH, m.emitir(Op::MulAltoS, x, y)), W(MACL, m.mul(x, y)); break;
                    case 14: { const uint32_t v = m.somaf(32, x, y, R(T)); W(n, v), W(T, m.carry(v)); break; }
                    case 15: { const uint32_t v = m.somaf(32, x, y, m.k(0)); W(n, v), W(T, m.overflow(v)); break; }
                    default: ilegal();
                }
                break;
            }
            case 0x4: {
                if (d == 15) {
                    const uint32_t e = R(n), x = L16(e), e2 = m.somak(e, 2), f = n == mm ? e2 : R(mm), y = L16(f);
                    W(n, e2), W(mm, m.somak(f, 2));
                    m.ajuda(AjMacW, x, y);
                    break;
                }
                if (S4 && (d == 12 || d == 13)) {
                    // Negativo: desloca para a direita de 1 a 32 casas.
                    const uint32_t x = R(n), y = R(mm), inv = m.nao(y), um = m.k(1);
                    const uint32_t dir = d == 12 ? m.sar(m.sar(x, inv), um) : m.shr(m.shr(x, inv), um);
                    W(n, m.sel(m.shrk(y, 31), dir, m.shl(x, y)));
                    break;
                }
                if (d == 3 && tem_ctl(mm)) { empilha(ctl(mm)); break; }
                if (d == 7 && tem_ctl(mm)) { por_ctl(mm, desempilha()); break; }
                if (d == 14 && tem_ctl(mm)) { por_ctl(mm, R(n)); break; }
                const auto x = [&] { return R(n); };
                bool feito = true;
                switch (im) {
                    case 0x00: case 0x20: { const uint32_t v = x(); W(T, m.shrk(v, 31)), W(n, m.shlk(v, 1)); break; }
                    case 0x01: { const uint32_t v = x(); W(T, m.ek(v, 1)), W(n, m.shrk(v, 1)); break; }
                    case 0x21: { const uint32_t v = x(); W(T, m.ek(v, 1)), W(n, m.sark(v, 1)); break; }
                    case 0x04: { const uint32_t v = x(); W(T, m.shrk(v, 31)), W(n, m.ror(v, m.k(31))); break; }
                    case 0x05: { const uint32_t v = x(); W(T, m.ek(v, 1)), W(n, m.ror(v, m.k(1))); break; }
                    case 0x24: { const uint32_t v = x(); W(n, m.ou(m.shlk(v, 1), R(T))), W(T, m.shrk(v, 31)); break; }
                    case 0x25: { const uint32_t v = x(); W(n, m.ou(m.shrk(v, 1), m.shlk(R(T), 31))), W(T, m.ek(v, 1)); break; }
                    case 0x10: { const uint32_t v = m.subk(x(), 1); W(n, v), W(T, m.igualk(v, 0)); break; }
                    case 0x11: W(T, m.xouk(m.shrk(x(), 31), 1)); break;
                    case 0x15: W(T, m.menor_s(m.k(0), x())); break;
                    case 0x08: W(n, m.shlk(x(), 2)); break;
                    case 0x18: W(n, m.shlk(x(), 8)); break;
                    case 0x28: W(n, m.shlk(x(), 16)); break;
                    case 0x09: W(n, m.shrk(x(), 2)); break;
                    case 0x19: W(n, m.shrk(x(), 8)); break;
                    case 0x29: W(n, m.shrk(x(), 16)); break;
                    case 0x02: case 0x12: case 0x22: empilha(R(sis[mm])); break;
                    case 0x06: case 0x16: case 0x26: W(sis[mm], desempilha()); break;
                    case 0x0A: case 0x1A: case 0x2A: W(sis[mm], x()); break;
                    case 0x0B: calcular(x()), W(PR, m.k(pc + 4)), b.retorno = dest_k(pc + 4); break;
                    case 0x2B: calcular(x()); break;
                    case 0x1B: { const uint32_t e = x(), v = L8(e); E8(e, m.ouk(v, 0x80)), W(T, m.igualk(v, 0)); break; }
                    default: feito = false;
                }
                if (feito) break;
                if constexpr (S4) {
                    feito = true;
                    switch (im) {
                        case 0x32: empilha(R(SGR)); break;
                        case 0xF2: empilha(R(DBR)); break;
                        case 0x52: empilha(R(FPUL)); break;
                        case 0x62: empilha(R(FPSCR)); break;
                        case 0x56: W(FPUL, desempilha()); break;
                        case 0x66: por_fp(desempilha()); break;
                        case 0xF6: W(DBR, desempilha()); break;
                        case 0x5A: W(FPUL, x()); break;
                        case 0x6A: por_fp(x()); break;
                        case 0xFA: W(DBR, x()); break;
                        default: feito = false;
                    }
                }
                if (!feito) ilegal();
                break;
            }
            case 0x5: W(n, L32(m.somak(R(mm), 4 * d))); break;
            case 0x6: {
                const uint32_t x = R(mm);
                switch (d) {
                    case 0: W(n, m.ext8(L8(x))); break;
                    case 1: W(n, m.ext16(L16(x))); break;
                    case 2: W(n, L32(x)); break;
                    case 3: W(n, x); break;
                    case 4: { const uint32_t v = m.ext8(L8(x)); W(mm, m.somak(x, 1)), W(n, v); break; }
                    case 5: { const uint32_t v = m.ext16(L16(x)); W(mm, m.somak(x, 2)), W(n, v); break; }
                    case 6: { const uint32_t v = L32(x); W(mm, m.somak(x, 4)), W(n, v); break; }
                    case 7: W(n, m.nao(x)); break;
                    case 8: W(n, m.ou(m.ek(x, 0xFFFF0000u), m.ou(m.shlk(m.ek(x, 255), 8), m.ek(m.shrk(x, 8), 255)))); break;
                    case 9: W(n, m.ror(x, m.k(16))); break;
                    case 10: { const uint32_t v = m.subf(32, m.k(0), x, R(T)); W(n, v), W(T, m.xouk(m.carry(v), 1)); break; }
                    case 11: W(n, m.sub(m.k(0), x)); break;
                    case 12: W(n, m.ek(x, 255)); break;
                    case 13: W(n, m.ek(x, 0xFFFF)); break;
                    case 14: W(n, m.ext8(x)); break;
                    default: W(n, m.ext16(x));
                }
                break;
            }
            case 0x7: W(n, m.somak(R(n), ims)); break;
            case 0x8:
                switch (n) {
                    case 0: E8(m.somak(R(mm), d), R(0)); break;
                    case 1: E16(m.somak(R(mm), 2 * d), R(0)); break;
                    case 4: W(0, m.ext8(L8(m.somak(R(mm), d)))); break;
                    case 5: W(0, m.ext16(L16(m.somak(R(mm), 2 * d)))); break;
                    case 8: W(T, m.igualk(R(0), ims)); break;
                    case 9: case 11:
                        m.sai_se(n == 9 ? R(T) : m.xouk(R(T), 1), dest_k(rel8));
                        m.sai_k(dest_k(pc + 2));
                        return true;
                    case 13: case 15:
                        pc_desvio = pc, alvo_k = rel8, cond_v = n == 13 ? R(T) : m.xouk(R(T), 1), desvio = Cond;
                        break;
                    default: ilegal();
                }
                break;
            case 0x9: W(n, m.ext16(L16(m.k(pc + 4 + 2 * im)))); break;
            case 0xA: saltar(rel12); break;
            case 0xB: saltar(rel12), W(PR, m.k(pc + 4)), b.retorno = dest_k(pc + 4); break;
            case 0xC: {
                const auto g = [&](uint32_t esc) { return m.somak(R(GBR), esc * im); };
                const auto rmw = [&](Op op) { const uint32_t e = m.soma(R(0), R(GBR)); E8(e, m.emitir(op, L8(e), m.k(im))); };
                switch (n) {
                    case 0: E8(g(1), R(0)); break;
                    case 1: E16(g(2), R(0)); break;
                    case 2: E32(g(4), R(0)); break;
                    case 3: {
                        if (S4) {
                            const uint32_t a = m.ajuda(AjTrapa, m.k(im << 2), m.k(pc));
                            m.sai(dest_v(a));
                            return true;
                        }
                        const uint32_t e = R(15), s = m.subk(e, 8);
                        E32(m.subk(e, 4), sr()), E32(s, m.k(pc + 2)), W(15, s);
                        m.sai(L32(m.somak(R(VBR), 4 * im)));
                        return true;
                    }
                    case 4: W(0, m.ext8(L8(g(1)))); break;
                    case 5: W(0, m.ext16(L16(g(2)))); break;
                    case 6: W(0, L32(g(4))); break;
                    case 7: W(0, m.k(((pc + 4) & ~3u) + 4 * im)); break;
                    case 8: W(T, m.igualk(m.ek(R(0), im), 0)); break;
                    case 9: W(0, m.ek(R(0), im)); break;
                    case 10: W(0, m.xouk(R(0), im)); break;
                    case 11: W(0, m.ouk(R(0), im)); break;
                    case 12: W(T, m.igualk(m.ek(L8(m.soma(R(0), R(GBR))), im), 0)); break;
                    case 13: rmw(Op::E); break;
                    case 14: rmw(Op::Xou); break;
                    default: rmw(Op::Ou);
                }
                break;
            }
            case 0xD: W(n, L32(m.k(((pc + 4) & ~3u) + 4 * im))); break;
            case 0xE: W(n, m.k(ims)); break;
            default: {
                if (!S4) { ilegal(); break; }
                const uint32_t N = FR + n, G = FR + mm;
                const auto par = [&](uint32_t k) { return (k & 1 ? XF : FR) + (k & 14); };
                const uint32_t tam = sz ? 8 : 4;
                const auto le = [&](uint32_t e) {
                    if (!sz) return W(N, L32(e));
                    const uint32_t x = L32(e), y = L32(m.somak(e, 4));
                    W(par(n), x), W(par(n) + 1, y);
                };
                const auto escreve = [&](uint32_t e) {
                    if (!sz) return E32(e, R(G));
                    E32(e, R(par(mm))), E32(m.somak(e, 4), R(par(mm) + 1));
                };
                if (pr && (d < 6 || (d == 13 && (mm == 2 || mm == 3 || mm == 6 || mm == 10 || mm == 11)))) { m.ajuda(AjDobro, m.k(i), m.k(0)); break; }
                switch (d) {
                    case 0: W(N, m.fsoma(R(N), R(G))); break;
                    case 1: W(N, m.fsub(R(N), R(G))); break;
                    case 2: W(N, m.fmul(R(N), R(G))); break;
                    case 3: W(N, m.fdiv(R(N), R(G))); break;
                    case 4: W(T, m.figual(R(N), R(G))); break;
                    case 5: W(T, m.fmenor(R(G), R(N))); break;
                    case 6: le(m.soma(R(0), R(mm))); break;
                    case 7: escreve(m.soma(R(0), R(n))); break;
                    case 8: le(R(mm)); break;
                    case 9: { const uint32_t e = R(mm); le(e), W(mm, m.somak(e, tam)); break; }
                    case 10: escreve(R(n)); break;
                    case 11: { const uint32_t e = m.subk(R(n), tam); escreve(e), W(n, e); break; }
                    case 12:
                        if (!sz) W(N, R(G));
                        else { const uint32_t x = R(par(mm)), y = R(par(mm) + 1); W(par(n), x), W(par(n) + 1, y); }
                        break;
                    case 14: W(N, m.fmulsoma(R(FR), R(G), R(N))); break;
                    case 13:
                        switch (mm) {
                            case 0: W(N, R(FPUL)); break;
                            case 1: W(FPUL, R(N)); break;
                            case 2: W(N, m.fdeint(R(FPUL))); break;
                            case 3: { const uint32_t x = R(N); W(FPUL, m.sel(m.figual(x, x), m.fparaint(x, 1), m.k(0x80000000u))); break; }
                            case 4: { const uint32_t z = pr ? FR + (n & 14) : N; W(z, m.fneg(R(z))); break; }
                            case 5: { const uint32_t z = pr ? FR + (n & 14) : N; W(z, m.fabs(R(z))); break; }
                            case 6: W(N, m.fraiz(R(N))); break;
                            case 7: W(N, m.fdiv(m.k(0x3F800000u), m.fraiz(R(N)))); break;
                            case 8: W(N, m.k(0)); break;
                            case 9: W(N, m.k(0x3F800000u)); break;
                            case 14: {
                                const uint32_t x = FR + (n & 12), y = FR + 4 * (n & 3);
                                uint32_t s = m.fmul(R(x), R(y));
                                for (uint32_t k = 1; k < 4; k++) s = m.fsoma(s, m.fmul(R(x + k), R(y + k)));
                                W(x + 3, s);
                                break;
                            }
                            case 15:
                                if (!(n & 1)) m.ajuda(AjFsca, m.k(n), m.k(0));
                                else if ((n & 3) == 1) {
                                    const uint32_t x = FR + (n & 12);
                                    uint32_t v[4], s[4];
                                    for (uint32_t k = 0; k < 4; k++) v[k] = R(x + k);
                                    for (uint32_t l = 0; l < 4; l++) {
                                        s[l] = m.fmul(R(XF + l), v[0]);
                                        for (uint32_t k = 1; k < 4; k++) s[l] = m.fsoma(s[l], m.fmul(R(XF + 4 * k + l), v[k]));
                                    }
                                    for (uint32_t l = 0; l < 4; l++) W(x + l, s[l]);
                                } else if (n == 3) {  // FSCHG: o próximo bloco já é do outro modo
                                    W(FPSCR, m.xouk(R(FPSCR), kFpSZ));
                                    m.sai_k(dest_k(pc + 2) ^ kPcSZ);
                                    return true;
                                } else if (n == 11) m.ajuda(AjFrchg, m.k(0), m.k(0));
                                else ilegal();
                                break;
                            default: ilegal();
                        }
                        break;
                    default: ilegal();
                }
            }
        }
        pc += 2;
        if (!no_slot && desvio == SemDesvio && !fim) m.fim_instrucao(dest_k(pc));
        if (no_slot) {
            if (desvio == Calc) {
                if (virt) W(PCX, alvo_v), m.sai_se(m.ek(alvo_v, kPcNaoCabe), kPcEspecial | modo);
                m.sai(dest_v(alvo_v));
            }
            else if (troca) m.sai(dest_v(desvio == Fixo ? m.k(alvo_k) : m.sel(cond_v, m.k(alvo_k), m.k(pc_desvio + 4))));
            else if (desvio == Fixo) m.sai_k(dest_k(alvo_k));
            else m.sai_se(cond_v, dest_k(alvo_k)), m.sai_k(dest_k(pc_desvio + 4));
            return true;
        }
        if (fim) {
            if (troca) m.sai(dest_v(m.k(pc)));
            else m.sai_k(dest_k(pc));
            return true;
        }
    }
    if (b.instrucoes == 0) return false;
    m.sai_k(dest_k(pc));
    return true;
}
template class TradutorSh<Modelo::Sh2>;
template class TradutorSh<Modelo::Sh4>;

}  // namespace rhemu::sh
