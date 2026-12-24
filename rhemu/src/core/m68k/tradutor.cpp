#include "tradutor.hpp"

#include "m68k_ponte.h"

namespace rhemu::m68k {
using namespace rhemu::jit;

namespace {

constexpr uint32_t kNada = 0xFFFFFFFFu;

inline uint32_t mascara(uint32_t tam) { return tam == 4 ? 0xFFFFFFFFu : tam == 2 ? 0xFFFFu : 0xFFu; }

// Endereçamento já calculado.
struct Ea {
    uint32_t modo = 0, reg = 0;
    uint32_t end = kNada;  // valor da IR (memória)
    uint32_t imm = 0;      // imediato (modo 7/4)
    bool memoria() const { return end != kNada; }
};

struct G {
    Montador m;
    const Mapa& mapa;
    Bloco& b;
    uint32_t pc = 0;
    bool falhou = false;

    G(Bloco& bb, const Mapa& mp) : m(bb), mapa(mp), b(bb) {}

    // ---- código (busca estática: a página é direta)
    uint32_t byte_codigo(uint32_t adr) {
        adr &= 0xFFFFFF;
        const uint32_t pg = adr >> mapa.bits_pagina, off = adr & (mapa.tamanho_pagina() - 1);
        const uint8_t* p = mapa.ler[pg];
        if (!p) {
            falhou = true;
            return 0;
        }
        bool achou = false;
        for (auto& t : b.trechos)
            if (t.pagina == pg) {
                if (off < t.ini) t.ini = off;
                if (off + 1 > t.fim) t.fim = off + 1;
                achou = true;
            }
        if (!achou) b.trechos.push_back(Trecho{pg, p, off, off + 1});
        b.bytes++;
        return p[off];
    }
    uint32_t op16() {
        const uint32_t hi = byte_codigo(pc), lo = byte_codigo(pc + 1);
        pc = (pc + 2) & 0xFFFFFF;
        return hi << 8 | lo;
    }
    uint32_t op32() {
        const uint32_t hi = op16();
        return hi << 16 | op16();
    }

    // ---- registradores e memória
    uint32_t R(uint32_t r) { return m.ler((uint16_t)r); }
    void W(uint32_t r, uint32_t v) { m.esc((uint16_t)r, v); }
    uint32_t k(uint32_t v) { return m.k(v); }
    uint32_t rd(uint32_t a, uint32_t tam) {
        if (tam == 1) return m.ler8(a);
        if (tam == 2) return m.ler16(a);
        const uint32_t hi = m.ler16(a);
        return m.ou(m.shlk(hi, 16), m.ler16(m.somak(a, 2)));
    }
    void wr(uint32_t a, uint32_t v, uint32_t tam) {
        if (tam == 1) {
            m.esc8(a, m.ek(v, 0xFF));
        } else if (tam == 2) {
            m.esc16(a, m.ek(v, 0xFFFF));
        } else {
            m.esc16(a, m.shrk(v, 16));
            m.esc16(m.somak(a, 2), m.ek(v, 0xFFFF));
        }
    }
    // MOVE.l e MOVEM.l para -(An): a palavra de baixo primeiro (como no 68000 e no Musashi)
    void wr32_baixo_primeiro(uint32_t a, uint32_t v) {
        m.esc16(m.somak(a, 2), m.ek(v, 0xFFFF));
        m.esc16(a, m.shrk(v, 16));
    }
    void empilhar32(uint32_t v) {
        const uint32_t sp = m.subk(R(A7), 4);
        W(A7, sp);
        wr(sp, v, 4);
    }
    uint32_t desempilhar(uint32_t tam) {
        const uint32_t sp = R(A7);
        const uint32_t v = rd(sp, tam);
        W(A7, m.somak(sp, tam));
        return v;
    }
    // Escreve a parte de baixo de Dn.
    void w_d(uint32_t reg, uint32_t v, uint32_t tam) {
        if (tam == 4) {
            W(D0 + reg, v);
            return;
        }
        const uint32_t mk = mascara(tam);
        W(D0 + reg, m.ou(m.ek(R(D0 + reg), ~mk), m.ek(v, mk)));
    }
    uint32_t r_d(uint32_t reg, uint32_t tam) {
        return tam == 4 ? R(D0 + reg) : m.ek(R(D0 + reg), mascara(tam));
    }

    // ---- endereçamento (os (An)+ e -(An) andam na hora, como no Musashi)
    uint32_t indice(uint32_t base) {
        const uint32_t ext = op16();
        uint32_t xn = R(ext >> 12);  // 0–7 = D, 8–15 = A
        if (!(ext & 0x800)) xn = m.ext16(xn);
        return m.somak(m.soma(base, xn), (uint32_t)(int32_t)(int8_t)(ext & 0xFF));
    }
    Ea calc(uint32_t modo, uint32_t reg, uint32_t tam) {
        Ea e;
        e.modo = modo, e.reg = reg;
        const uint32_t an = A0 + reg;
        const uint32_t passo = (tam == 1 && reg == 7) ? 2 : tam;
        switch (modo) {
            case 0: case 1: break;
            case 2: e.end = R(an); break;
            case 3: {
                const uint32_t a = R(an);
                W(an, m.somak(a, passo));
                e.end = a;
                break;
            }
            case 4: {
                const uint32_t a = m.subk(R(an), passo);
                W(an, a);
                e.end = a;
                break;
            }
            case 5: e.end = m.somak(R(an), (uint32_t)(int32_t)(int16_t)op16()); break;
            case 6: e.end = indice(R(an)); break;
            default:
                switch (reg) {
                    case 0: e.end = k((uint32_t)(int32_t)(int16_t)op16() & 0xFFFFFFFFu); break;
                    case 1: e.end = k(op32()); break;
                    case 2: {
                        const uint32_t base = pc;
                        e.end = k(base + (uint32_t)(int32_t)(int16_t)op16());
                        break;
                    }
                    case 3: {
                        const uint32_t base = pc;
                        e.end = indice(k(base));
                        break;
                    }
                    default:
                        e.imm = tam == 4 ? op32() : tam == 2 ? op16() : (op16() & 0xFF);
                        break;
                }
        }
        return e;
    }
    uint32_t ler(const Ea& e, uint32_t tam) {
        if (e.modo == 0) return r_d(e.reg, tam);
        if (e.modo == 1) return tam == 4 ? R(A0 + e.reg) : m.ek(R(A0 + e.reg), mascara(tam));
        if (e.memoria()) return rd(e.end, tam);
        return k(e.imm & mascara(tam));
    }
    void escrever(const Ea& e, uint32_t v, uint32_t tam) {
        if (e.modo == 0) w_d(e.reg, v, tam);
        else if (e.modo == 1) W(A0 + e.reg, v);
        else wr(e.end, v, tam);
    }

    // ---- flags: valores 0/1 da IR, kNada = 0 (ou, para X, "não muda")
    void ccr(uint32_t n, uint32_t z, uint32_t v, uint32_t c, uint32_t x) {
        const uint32_t sr = R(SR);
        uint32_t f = m.ek(sr, x == kNada ? 0xFFF0 : 0xFFE0);
        auto pos = [&](uint32_t val, uint32_t s) { if (val != kNada) f = m.ou(f, s ? m.shlk(val, s) : val); };
        pos(n, 3), pos(z, 2), pos(v, 1), pos(c, 0);
        if (x != kNada) pos(x, 4);
        W(SR, f);
    }
    uint32_t bit_n(uint32_t v, uint32_t tam) { return m.ek(m.shrk(v, tam * 8 - 1), 1); }
    uint32_t bit_z(uint32_t v, uint32_t tam) { return m.igualk(tam == 4 ? v : m.ek(v, mascara(tam)), 0); }
    void logico(uint32_t r, uint32_t tam) { ccr(bit_n(r, tam), bit_z(r, tam), kNada, kNada, kNada); }
    uint32_t flag(uint32_t bit) { return m.ek(m.shrk(R(SR), bit), 1); }

    uint32_t soma(uint32_t a, uint32_t b, uint32_t tam, uint32_t x_in, bool estendido) {
        const uint32_t r = m.somaf((uint8_t)(tam * 8), a, b, x_in == kNada ? k(0) : x_in);
        const uint32_t c = m.carry(r), v = m.overflow(r);
        const uint32_t z = estendido ? m.e(bit_z(r, tam), flag(2)) : bit_z(r, tam);
        ccr(bit_n(r, tam), z, v, c, c);
        return r;
    }
    // a - b (com X se estendido); cmp = não mexe no X
    uint32_t subtrai(uint32_t a, uint32_t b, uint32_t tam, uint32_t x_in, bool estendido, bool cmp) {
        const uint32_t r = m.subf((uint8_t)(tam * 8), a, b, x_in == kNada ? k(0) : x_in);
        const uint32_t c = m.xouk(m.carry(r), 1), v = m.overflow(r);
        const uint32_t z = estendido ? m.e(bit_z(r, tam), flag(2)) : bit_z(r, tam);
        ccr(bit_n(r, tam), z, v, c, cmp ? kNada : c);
        return r;
    }
    // cc: 0 T, 1 F, 2 HI, 3 LS, 4 CC, 5 CS, 6 NE, 7 EQ, 8 VC, 9 VS, 10 PL, 11 MI, 12 GE, 13 LT, 14 GT, 15 LE
    uint32_t cond(uint32_t cc) {
        if (cc < 2) return k(cc == 0);
        const uint32_t sr = R(SR);
        const uint32_t c = m.ek(sr, 1), v = m.ek(m.shrk(sr, 1), 1), z = m.ek(m.shrk(sr, 2), 1),
                       n = m.ek(m.shrk(sr, 3), 1);
        uint32_t r;
        switch (cc >> 1) {
            case 1: r = m.ou(c, z); break;  // LS (HI = !LS)
            case 2: r = c; break;           // CS
            case 3: r = z; break;           // EQ
            case 4: r = v; break;           // VS
            case 5: r = n; break;           // MI
            case 6: r = m.xou(n, v); break; // LT
            default: r = m.ou(z, m.xou(n, v)); break;  // LE
        }
        // ímpar = a condição "verdadeira" da tabela acima para LS, CS, EQ, VS, MI, LT, LE
        return (cc & 1) ? r : m.xouk(r, 1);
    }
};

// Tamanho, em bytes, de uma instrução que fica com o interpretador; 0 = não continua na seguinte (RTE, inválida).
uint32_t tamanho(uint32_t op) {
    const uint32_t modo = op >> 3 & 7, reg = op & 7, ss = op >> 6 & 3, tam = 1u << ss;
    const auto ea = [&](uint32_t t) -> uint32_t {
        if (modo == 5 || modo == 6) return 2;
        if (modo != 7) return 0;
        return reg == 1 ? 4 : reg == 4 ? (t == 4 ? 4 : 2) : reg < 4 ? 2 : 0;
    };
    if (!m68kp_existe(op) || op == 0x4E73) return 0;
    switch (op >> 12) {
        case 0x0:
            if (op & 0x100) return modo == 1 ? 4 : 2 + ea(1);
            if ((op & 0xF00) == 0x800) return 4 + ea(1);
            if ((op & 0x3F) == 0x3C) return 4;                     // ORI, ANDI, EORI com CCR ou SR
            return 2 + (tam == 4 ? 4 : 2) + ea(tam);
        case 0x4:
            if (op == 0x4E72) return 4;                            // STOP
            if ((op & 0xFFC0) == 0x4E40) return (op & 0xFFF8) == 0x4E50 ? 4 : 2;  // TRAP, LINK, UNLK, USP
            if ((op & 0xFFF0) == 0x4E70) return 2;
            if ((op & 0xFB80) == 0x4880 && modo > 1) return 4 + ea(2);  // MOVEM
            return 2 + ea((op & 0x1C0) == 0x180 || (op & 0xFDC0) == 0x44C0 ? 2 : tam);
        case 0x6: return (op & 0xFF) ? 2 : 4;
        case 0x8: case 0xC: return 2 + ea(ss == 3 ? 2 : tam);
        case 0x9: case 0xB: case 0xD: return 2 + ea(ss == 3 ? (op & 0x100 ? 4 : 2) : tam);
        case 0xE: return 2 + (ss == 3 ? ea(2) : 0);
        default: return 2;
    }
}
}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    b = Bloco{};
    b.pc = pc0 & 0xFFFFFF;
    G g(b, mapa);
    Montador& m = g.m;
    g.pc = pc0 & 0xFFFFFF;
    if (g.pc & 1) return false;  // PC ímpar: erro de endereço (fica com a referência)
    static m68kp_extras ex;
    static bool tem_ex = false;
    if (!tem_ex) {
        m68kp_ler_extras(&ex);
        tem_ex = true;
    }

    while (b.instrucoes < max_instrucoes) {
        const uint32_t pc_inst = g.pc;
        const size_t ninsts = b.insts.size(), ntrechos = b.trechos.size();
        const uint32_t nbytes = b.bytes;
        const uint32_t op = g.op16();
        if (g.falhou) break;
        b.instrucoes++;
        bool fim = false, traduziu = true;
        uint32_t saida = kNada;
        const uint32_t base = m68kp_existe(op) ? m68kp_ciclos_op(op) : 0;
        const uint32_t modo = (op >> 3) & 7, reg = op & 7, rx = (op >> 9) & 7, opm = (op >> 6) & 7;
        static const uint32_t tam_de[4] = {1, 2, 4, 0};
        const uint32_t ss = (op >> 6) & 3, tam = tam_de[ss];
        auto ciclos = [&] { m.ciclos(base); };

        if (base == 0) {
            traduziu = false;
        } else {
            switch (op >> 12) {
                case 0x0: {
                    if (op & 0x100) {  // bits dinâmicos (modo 1 = MOVEP)
                        if (modo == 1) { traduziu = false; break; }
                        ciclos();
                        const uint32_t tipo = (op >> 6) & 3;
                        const uint32_t nbit = g.R(D0 + rx);
                        if (modo == 0) {
                            const uint32_t mk = m.shl(g.k(1), m.ek(nbit, 31));
                            const uint32_t d = g.R(D0 + reg);
                            g.W(SR, m.ou(m.ek(g.R(SR), ~0x4u), m.shlk(m.igualk(m.e(d, mk), 0), 2)));
                            if (tipo == 1) g.W(D0 + reg, m.xou(d, mk));
                            if (tipo == 2) g.W(D0 + reg, m.e(d, m.nao(mk)));
                            if (tipo == 3) g.W(D0 + reg, m.ou(d, mk));
                        } else {
                            const Ea e = g.calc(modo, reg, 1);
                            const uint32_t mk = m.shl(g.k(1), m.ek(nbit, 7));
                            const uint32_t v = g.ler(e, 1);
                            g.W(SR, m.ou(m.ek(g.R(SR), ~0x4u), m.shlk(m.igualk(m.e(v, mk), 0), 2)));
                            if (tipo == 1) g.wr(e.end, m.xou(v, mk), 1);
                            if (tipo == 2) g.wr(e.end, m.e(v, m.xouk(mk, 0xFF)), 1);
                            if (tipo == 3) g.wr(e.end, m.ou(v, mk), 1);
                        }
                        break;
                    }
                    const uint32_t qual = (op >> 9) & 7;
                    if (qual == 4) {  // bits estáticos
                        const uint32_t tipo = (op >> 6) & 3;
                        const uint32_t nb = g.op16() & 0xFF;
                        ciclos();
                        if (modo == 0) {
                            const uint32_t mk = 1u << (nb & 31);
                            const uint32_t d = g.R(D0 + reg);
                            g.W(SR, m.ou(m.ek(g.R(SR), ~0x4u), m.shlk(m.igualk(m.ek(d, mk), 0), 2)));
                            if (tipo == 1) g.W(D0 + reg, m.xouk(d, mk));
                            if (tipo == 2) g.W(D0 + reg, m.ek(d, ~mk));
                            if (tipo == 3) g.W(D0 + reg, m.ouk(d, mk));
                        } else {
                            const uint32_t mk = 1u << (nb & 7);
                            const Ea e = g.calc(modo, reg, 1);
                            const uint32_t v = g.ler(e, 1);
                            g.W(SR, m.ou(m.ek(g.R(SR), ~0x4u), m.shlk(m.igualk(m.ek(v, mk), 0), 2)));
                            if (tipo == 1) g.wr(e.end, m.xouk(v, mk), 1);
                            if (tipo == 2) g.wr(e.end, m.ek(v, ~mk & 0xFF), 1);
                            if (tipo == 3) g.wr(e.end, m.ouk(v, mk), 1);
                        }
                        break;
                    }
                    if (tam == 0) { traduziu = false; break; }
                    if (modo == 7 && reg == 4) {  // ORI/ANDI/EORI para o CCR (o SR fica com a referência)
                        if (tam != 1 || !(qual == 0 || qual == 1 || qual == 5)) { traduziu = false; break; }
                        const uint32_t imm = g.op16() & 0x1F;
                        ciclos();
                        const uint32_t sr = g.R(SR);
                        if (qual == 0) g.W(SR, m.ouk(sr, imm));
                        else if (qual == 1) g.W(SR, m.ek(sr, 0xFFE0 | imm));
                        else g.W(SR, m.xouk(sr, imm));
                        break;
                    }
                    if (qual == 7) { traduziu = false; break; }
                    const uint32_t imm = tam == 4 ? g.op32() : tam == 2 ? g.op16() : (g.op16() & 0xFF);
                    ciclos();
                    const Ea e = g.calc(modo, reg, tam);
                    const uint32_t dst = g.ler(e, tam);
                    const uint32_t src = g.k(imm);
                    switch (qual) {
                        case 0: { const uint32_t r = m.ou(dst, src); g.logico(r, tam); g.escrever(e, r, tam); break; }
                        case 1: { const uint32_t r = m.e(dst, src); g.logico(r, tam); g.escrever(e, r, tam); break; }
                        case 2: g.escrever(e, g.subtrai(dst, src, tam, kNada, false, false), tam); break;
                        case 3: g.escrever(e, g.soma(dst, src, tam, kNada, false), tam); break;
                        case 5: { const uint32_t r = m.xou(dst, src); g.logico(r, tam); g.escrever(e, r, tam); break; }
                        default: g.subtrai(dst, src, tam, kNada, false, true); break;  // CMPI
                    }
                    break;
                }
                case 0x1: case 0x2: case 0x3: {  // MOVE / MOVEA
                    const uint32_t t = (op >> 12) == 1 ? 1 : (op >> 12) == 2 ? 4 : 2;
                    ciclos();
                    const Ea s = g.calc(modo, reg, t);
                    const uint32_t v = g.ler(s, t);
                    if (opm == 1) {  // MOVEA
                        g.W(A0 + rx, t == 2 ? m.ext16(v) : v);
                    } else {
                        const Ea d = g.calc(opm, rx, t);
                        g.logico(v, t);
                        if (t == 4 && opm == 4) g.wr32_baixo_primeiro(d.end, v);
                        else g.escrever(d, v, t);
                    }
                    break;
                }
                case 0x4: {
                    if ((op & 0xFFF8) == 0x4840) {  // SWAP
                        ciclos();
                        const uint32_t d = g.R(D0 + reg);
                        const uint32_t r = m.ou(m.shlk(d, 16), m.shrk(d, 16));
                        g.W(D0 + reg, r);
                        g.logico(r, 4);
                    } else if ((op & 0xFFB8) == 0x4880) {  // EXT.w / EXT.l
                        ciclos();
                        const uint32_t d = g.R(D0 + reg);
                        if (op & 0x40) {
                            const uint32_t r = m.ext16(d);
                            g.W(D0 + reg, r);
                            g.logico(r, 4);
                        } else {
                            const uint32_t r = m.ek(m.ext8(d), 0xFFFF);
                            g.w_d(reg, r, 2);
                            g.logico(r, 2);
                        }
                    } else if ((op & 0xFB80) == 0x4880) {  // MOVEM
                        const bool para_reg = op & 0x400;
                        const uint32_t t = (op & 0x40) ? 4 : 2;
                        const uint32_t lista = g.op16();
                        uint32_t n = 0;
                        for (int i = 0; i < 16; i++) n += (lista >> i) & 1;
                        m.ciclos(base + (n << (t == 4 ? ex.movem_l : ex.movem_w)));
                        if (!para_reg && modo == 4) {
                            uint32_t a = g.R(A0 + reg);
                            for (int i = 0; i < 16; i++)
                                if (lista & (1u << i)) {
                                    a = m.subk(a, t);
                                    if (t == 4) g.wr32_baixo_primeiro(a, g.R(15 - i));
                                    else g.wr(a, g.R(15 - i), t);
                                }
                            g.W(A0 + reg, a);
                        } else if (para_reg && modo == 3) {
                            uint32_t a = g.R(A0 + reg);
                            for (int i = 0; i < 16; i++)
                                if (lista & (1u << i)) {
                                    const uint32_t v = g.rd(a, t);
                                    g.W(i, t == 2 ? m.ext16(v) : v);
                                    a = m.somak(a, t);
                                }
                            g.W(A0 + reg, a);
                        } else {
                            uint32_t a = g.calc(modo, reg, t).end;
                            for (int i = 0; i < 16; i++)
                                if (lista & (1u << i)) {
                                    if (para_reg) {
                                        const uint32_t v = g.rd(a, t);
                                        g.W(i, t == 2 ? m.ext16(v) : v);
                                    } else {
                                        g.wr(a, g.R(i), t);
                                    }
                                    a = m.somak(a, t);
                                }
                        }
                    } else if ((op & 0xF1C0) == 0x41C0) {  // LEA
                        ciclos();
                        g.W(A0 + rx, g.calc(modo, reg, 4).end);
                    } else if ((op & 0xFFC0) == 0x4840) {  // PEA
                        ciclos();
                        g.empilhar32(g.calc(modo, reg, 4).end);
                    } else if ((op & 0xFFC0) == 0x40C0) {  // MOVE do SR
                        ciclos();
                        const Ea e = g.calc(modo, reg, 2);
                        g.escrever(e, g.R(SR), 2);
                    } else if ((op & 0xFFC0) == 0x44C0) {  // MOVE para o CCR
                        ciclos();
                        const Ea e = g.calc(modo, reg, 2);
                        const uint32_t v = g.ler(e, 2);
                        g.W(SR, m.ou(m.ek(g.R(SR), 0xFF00), m.ek(v, 0x1F)));
                    } else if ((op & 0xF900) == 0x4000 && tam) {  // NEGX/CLR/NEG/NOT
                        const uint32_t qual = (op >> 9) & 3;
                        ciclos();
                        const Ea e = g.calc(modo, reg, tam);
                        if (qual == 1) {  // CLR: só escreve (como no Musashi)
                            g.escrever(e, g.k(0), tam);
                            g.ccr(kNada, g.k(1), kNada, kNada, kNada);
                        } else {
                            const uint32_t v = g.ler(e, tam);
                            uint32_t r;
                            if (qual == 0) r = g.subtrai(g.k(0), v, tam, g.flag(4), true, false);
                            else if (qual == 2) r = g.subtrai(g.k(0), v, tam, kNada, false, false);
                            else {
                                r = m.xouk(v, mascara(tam));
                                g.logico(r, tam);
                            }
                            g.escrever(e, r, tam);
                        }
                    } else if ((op & 0xFF00) == 0x4A00 && tam) {  // TST
                        ciclos();
                        const Ea e = g.calc(modo, reg, tam);
                        g.logico(g.ler(e, tam), tam);
                    } else if (op == 0x4E71) {  // NOP
                        ciclos();
                    } else if ((op & 0xFFF8) == 0x4E50) {  // LINK
                        const uint32_t d = (uint32_t)(int32_t)(int16_t)g.op16();
                        ciclos();
                        const uint32_t sp = m.subk(g.R(A7), 4);
                        g.wr(sp, reg == 7 ? sp : g.R(A0 + reg), 4);
                        g.W(A0 + reg, sp);
                        g.W(A7, m.somak(sp, d));
                    } else if ((op & 0xFFF8) == 0x4E58) {  // UNLK
                        ciclos();
                        const uint32_t a = g.R(A0 + reg);
                        const uint32_t v = g.rd(a, 4);
                        g.W(A7, m.somak(a, 4));
                        g.W(A0 + reg, v);
                    } else if (op == 0x4E75) {  // RTS
                        ciclos();
                        saida = m.ek(g.desempilhar(4), 0xFFFFFF);
                    } else if (op == 0x4E77) {  // RTR
                        ciclos();
                        const uint32_t ccr = g.desempilhar(2);
                        g.W(SR, m.ou(m.ek(g.R(SR), 0xFF00), m.ek(ccr, 0x1F)));
                        saida = m.ek(g.desempilhar(4), 0xFFFFFF);
                    } else if ((op & 0xFF80) == 0x4E80) {  // JSR / JMP
                        ciclos();
                        const uint32_t alvo = g.calc(modo, reg, 4).end;
                        if (!(op & 0x40)) g.empilhar32(g.k(g.pc)), b.retorno = g.pc & 0xFFFFFF;
                        saida = m.ek(alvo, 0xFFFFFF);
                    } else {
                        traduziu = false;
                    }
                    break;
                }
                case 0x5: {
                    if (ss == 3) {
                        const uint32_t cc = (op >> 8) & 15;
                        if (modo == 1) {  // DBcc
                            const uint32_t base_pc = g.pc;
                            const uint32_t alvo = (base_pc + (uint32_t)(int32_t)(int16_t)g.op16()) & 0xFFFFFF;
                            const uint32_t c = g.cond(cc);
                            const uint32_t d = g.R(D0 + reg);
                            const uint32_t baixo = m.ek(m.subk(d, 1), 0xFFFF);
                            const uint32_t novo = m.sel(c, d, m.ou(m.ek(d, 0xFFFF0000u), baixo));
                            g.W(D0 + reg, novo);
                            const uint32_t expirou = m.e(m.xouk(c, 1), m.igualk(baixo, 0xFFFF));
                            const uint32_t salta = m.e(m.xouk(c, 1), m.xouk(m.igualk(baixo, 0xFFFF), 1));
                            m.ciclos_v(m.sel(salta, g.k(base + ex.dbcc_falso_nao_expirou),
                                             m.sel(expirou, g.k(base + ex.dbcc_falso_expirou), g.k(base))));
                            m.sai_se(salta, alvo);
                        } else {  // Scc
                            const uint32_t c = g.cond(cc);
                            const uint32_t v = m.sel(c, g.k(0xFF), g.k(0));
                            if (modo == 0) {
                                // ST/SF têm rotina própria no Musashi, sem os ciclos extras
                                if (cc < 2) m.ciclos(base);
                                else m.ciclos_v(m.sel(c, g.k(base + ex.scc_reg_verdade), g.k(base)));
                                g.w_d(reg, v, 1);
                            } else {
                                ciclos();
                                const Ea e = g.calc(modo, reg, 1);
                                g.wr(e.end, v, 1);
                            }
                        }
                        break;
                    }
                    const uint32_t q = rx == 0 ? 8 : rx;  // ADDQ / SUBQ
                    ciclos();
                    if (modo == 1) {
                        const uint32_t a = g.R(A0 + reg);
                        g.W(A0 + reg, (op & 0x100) ? m.subk(a, q) : m.somak(a, q));
                        break;
                    }
                    const Ea e = g.calc(modo, reg, tam);
                    const uint32_t v = g.ler(e, tam);
                    const uint32_t r = (op & 0x100) ? g.subtrai(v, g.k(q), tam, kNada, false, false)
                                                    : g.soma(v, g.k(q), tam, kNada, false);
                    g.escrever(e, r, tam);
                    break;
                }
                case 0x6: {  // Bcc / BRA / BSR
                    const uint32_t cc = (op >> 8) & 15;
                    const uint32_t d8 = op & 0xFF;
                    if (d8 == 0xFF) { traduziu = false; break; }
                    const uint32_t base_pc = g.pc;
                    const uint32_t d = d8 ? (uint32_t)(int32_t)(int8_t)d8 : (uint32_t)(int32_t)(int16_t)g.op16();
                    const uint32_t alvo = (base_pc + d) & 0xFFFFFF;
                    if (cc == 0) {
                        ciclos();
                        saida = g.k(alvo);
                    } else if (cc == 1) {
                        ciclos();
                        g.empilhar32(g.k(g.pc));
                        b.retorno = g.pc & 0xFFFFFF;
                        saida = g.k(alvo);
                    } else {
                        const uint32_t c = g.cond(cc);
                        const uint32_t nao = d8 ? base + ex.bcc_nao_b : base + ex.bcc_nao_w;
                        m.ciclos_v(m.sel(c, g.k(base), g.k(nao)));
                        m.sai_se(c, alvo);
                    }
                    break;
                }
                case 0x7: {  // MOVEQ
                    if (op & 0x100) { traduziu = false; break; }
                    ciclos();
                    const uint32_t v = g.k((uint32_t)(int32_t)(int8_t)(op & 0xFF));
                    g.W(D0 + rx, v);
                    g.logico(v, 4);
                    break;
                }
                case 0x8: case 0x9: case 0xB: case 0xC: case 0xD: {
                    const uint32_t grupo = op >> 12;
                    // DIVU/DIVS, SBCD/ABCD, MULU/MULS, EXG, ADDX/SUBX, CMPA/ADDA/SUBA, CMPM, EOR
                    if (opm == 3 || opm == 7) {
                        if (grupo == 0x8) { traduziu = false; break; }  // DIVU/DIVS: referência
                        if (grupo == 0xC) {  // MULU / MULS
                            const Ea e = g.calc(modo, reg, 2);
                            const uint32_t src = g.ler(e, 2);
                            const bool sinal = opm == 7;
                            m.ciclos(base);
                            m.ciclos_v(m.ajuda(AjCiclosMul, g.k(sinal ? 1 : 0), src));
                            const uint32_t dn = g.R(D0 + rx);
                            const uint32_t r = sinal ? m.mul(m.ext16(src), m.ext16(dn)) : m.mul(src, m.ek(dn, 0xFFFF));
                            g.W(D0 + rx, r);
                            g.logico(r, 4);
                            break;
                        }
                        // ADDA / SUBA / CMPA
                        const uint32_t t = opm == 3 ? 2 : 4;
                        ciclos();
                        const Ea e = g.calc(modo, reg, t);
                        uint32_t src = g.ler(e, t);
                        if (t == 2) src = m.ext16(src);
                        const uint32_t a = g.R(A0 + rx);
                        if (grupo == 0xD) g.W(A0 + rx, m.soma(a, src));
                        else if (grupo == 0x9) g.W(A0 + rx, m.sub(a, src));
                        else g.subtrai(a, src, 4, kNada, false, true);
                        break;
                    }
                    const bool para_ea = opm >= 4;
                    if (para_ea && modo <= 1) {
                        if (grupo == 0x8 || (grupo == 0xC && opm == 4)) { traduziu = false; break; }  // SBCD/ABCD
                        if (grupo == 0xC) {  // EXG
                            ciclos();
                            uint32_t ra, rb;
                            if (opm == 5 && modo == 0) ra = D0 + rx, rb = D0 + reg;
                            else if (opm == 5) ra = A0 + rx, rb = A0 + reg;
                            else ra = D0 + rx, rb = A0 + reg;
                            const uint32_t va = g.R(ra), vb = g.R(rb);
                            g.W(ra, vb);
                            g.W(rb, va);
                            break;
                        }
                        if (grupo == 0xB) {
                            if (modo == 1) {  // CMPM (Ay)+,(Ax)+
                                ciclos();
                                const Ea s = g.calc(3, reg, tam);
                                const uint32_t vs = g.ler(s, tam);
                                const Ea d = g.calc(3, rx, tam);
                                const uint32_t vd = g.ler(d, tam);
                                g.subtrai(vd, vs, tam, kNada, false, true);
                                break;
                            }
                            // EOR Dn,Dy: cai no caso geral abaixo
                        } else {  // ADDX / SUBX
                            if (modo == 1) { traduziu = false; break; }  // -(Ay),-(Ax): referência
                            ciclos();
                            const uint32_t s = g.r_d(reg, tam), d = g.r_d(rx, tam);
                            const uint32_t r = grupo == 0xD ? g.soma(d, s, tam, g.flag(4), true)
                                                            : g.subtrai(d, s, tam, g.flag(4), true, false);
                            g.w_d(rx, r, tam);
                            break;
                        }
                    }
                    ciclos();
                    if (!para_ea) {  // <ea>,Dn
                        const Ea e = g.calc(modo, reg, tam);
                        const uint32_t s = g.ler(e, tam);
                        const uint32_t d = g.r_d(rx, tam);
                        switch (grupo) {
                            case 0x8: { const uint32_t r = m.ou(d, s); g.logico(r, tam); g.w_d(rx, r, tam); break; }
                            case 0xC: { const uint32_t r = m.e(d, s); g.logico(r, tam); g.w_d(rx, r, tam); break; }
                            case 0x9: g.w_d(rx, g.subtrai(d, s, tam, kNada, false, false), tam); break;
                            case 0xD: g.w_d(rx, g.soma(d, s, tam, kNada, false), tam); break;
                            default: g.subtrai(d, s, tam, kNada, false, true); break;  // CMP
                        }
                    } else {  // Dn,<ea>
                        const Ea e = g.calc(modo, reg, tam);
                        const uint32_t s = g.r_d(rx, tam);
                        const uint32_t d = g.ler(e, tam);
                        uint32_t r;
                        switch (grupo) {
                            case 0x8: r = m.ou(d, s); g.logico(r, tam); break;
                            case 0xC: r = m.e(d, s); g.logico(r, tam); break;
                            case 0xB: r = m.xou(d, s); g.logico(r, tam); break;
                            case 0x9: r = g.subtrai(d, s, tam, kNada, false, false); break;
                            default: r = g.soma(d, s, tam, kNada, false); break;
                        }
                        g.escrever(e, r, tam);
                    }
                    break;
                }
                case 0xE: {  // deslocamentos
                    if (ss == 3) {  // na memória, de 1
                        if (op & 0x800) { traduziu = false; break; }
                        ciclos();
                        const Ea e = g.calc(modo, reg, 2);
                        const uint32_t v = g.ler(e, 2);
                        g.wr(e.end, m.ajuda(AjDeslocarMem, g.k(op), v), 2);
                        break;
                    }
                    ciclos();
                    const uint32_t n = (op & 0x20) ? m.ek(g.R(D0 + rx), 63) : g.k(rx == 0 ? 8 : rx);
                    m.ciclos_v(m.ajuda(AjDeslocarReg, g.k(op), n));
                    break;
                }
                default:
                    traduziu = false;
                    break;
            }
        }
        if (!traduziu || g.falhou) {  // fica com a referência (ou saiu da memória direta): o bloco acaba antes
            b.insts.resize(ninsts);
            b.trechos.resize(ntrechos);
            b.bytes = nbytes;
            b.instrucoes--;
            m.esquecer_escrita();
            if (const uint32_t t = traduziu ? 0 : tamanho(op); t) b.talvez[0] = (pc_inst + t) & 0xFFFFFF;
            g.pc = pc_inst;
            break;
        }
        if (saida != kNada) {
            m.sai(saida);
            return true;
        }
        if (fim) break;
        m.fim_instrucao(g.pc);
    }
    if (b.instrucoes == 0) return false;
    m.sai_k(g.pc & 0xFFFFFF);
    return true;
}

}  // namespace rhemu::m68k
