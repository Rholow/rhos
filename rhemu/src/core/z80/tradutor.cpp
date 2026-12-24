#include "tradutor.hpp"

namespace rhemu::z80 {
using namespace rhemu::jit;

namespace {

constexpr uint32_t CF = 0x01, NF = 0x02, PF = 0x04, XF = 0x08, HF = 0x10, YF = 0x20, ZF = 0x40, SF = 0x80;

// Uma instrução por vez; as contas de flags são as do z80.h do floooh/chips (a referência).
struct G {
    Montador m;
    const Mapa& mapa;
    Bloco& b;
    uint32_t pc = 0;
    bool falhou = false;

    G(Bloco& bb, const Mapa& mp) : m(bb), mapa(mp), b(bb) {}

    // ---- código (busca estática: a página é direta)
    uint32_t op8() {
        const uint32_t adr = pc & 0xFFFF;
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
        pc = (pc + 1) & 0xFFFF;
        b.bytes++;
        return p[off];
    }
    uint32_t op16() {
        const uint32_t lo = op8();
        return lo | op8() << 8;
    }

    // ---- registradores e memória
    uint32_t R(Reg r) { return m.ler(r); }
    void W(Reg r, uint32_t v) { m.esc(r, v); }
    uint32_t k(uint32_t v) { return m.k(v); }
    uint32_t m16(uint32_t v) { return m.ek(v, 0xFFFF); }
    uint32_t m8(uint32_t v) { return m.ek(v, 0xFF); }
    uint32_t rd(uint32_t a) { return m.ler8(a); }
    void wr(uint32_t a, uint32_t v) { m.esc8(a, m8(v)); }
    uint32_t rd16(uint32_t a) {
        const uint32_t lo = rd(a);
        return m.ou(lo, m.shlk(rd(m16(m.somak(a, 1))), 8));
    }
    void wr16(uint32_t a, uint32_t v) {
        wr(a, v);
        wr(m16(m.somak(a, 1)), m.shrk(v, 8));
    }
    uint32_t porta_in(uint32_t p) { return rd(m.ouk(p, kPortas)); }
    void porta_out(uint32_t p, uint32_t v) { wr(m.ouk(p, kPortas), v); }

    uint32_t par(Reg hi, Reg lo) { return m.ou(m.shlk(R(hi), 8), R(lo)); }
    void par_w(Reg hi, Reg lo, uint32_t v) {
        W(hi, m.shrk(v, 8));
        W(lo, m8(v));
    }
    // rp: 0 BC, 1 DE, 2 HL/IX/IY, 3 SP
    uint32_t rp(uint32_t p, uint32_t idx) {
        switch (p) {
            case 0: return par(B, C);
            case 1: return par(D, E);
            case 2: return idx == 1 ? R(IX) : idx == 2 ? R(IY) : par(H, L);
            default: return R(SP);
        }
    }
    void rp_w(uint32_t p, uint32_t idx, uint32_t v) {  // v com 16 bits
        switch (p) {
            case 0: par_w(B, C, v); break;
            case 1: par_w(D, E, v); break;
            case 2:
                if (idx == 1) W(IX, v);
                else if (idx == 2) W(IY, v);
                else par_w(H, L, v);
                break;
            default: W(SP, v); break;
        }
    }
    // rp2: 0 BC, 1 DE, 2 HL/IX/IY, 3 AF
    uint32_t rp2(uint32_t p, uint32_t idx) { return p == 3 ? par(A, F) : rp(p, idx); }
    void rp2_w(uint32_t p, uint32_t idx, uint32_t v) {
        if (p == 3) par_w(A, F, v);
        else rp_w(p, idx, v);
    }
    // r: 0 B, 1 C, 2 D, 3 E, 4 H/IXH/IYH, 5 L/IXL/IYL, 7 A (6 é a memória: fora daqui)
    uint32_t r8(uint32_t r, uint32_t idx) {
        static const Reg t[8] = {B, C, D, E, H, L, A, A};
        if ((r == 4 || r == 5) && idx) {
            const uint32_t x = R(idx == 1 ? IX : IY);
            return r == 4 ? m.shrk(x, 8) : m8(x);
        }
        return R(t[r]);
    }
    void r8_w(uint32_t r, uint32_t idx, uint32_t v) {  // v com 8 bits
        static const Reg t[8] = {B, C, D, E, H, L, A, A};
        if ((r == 4 || r == 5) && idx) {
            const Reg x = idx == 1 ? IX : IY;
            const uint32_t velho = R(x);
            W(x, r == 4 ? m.ou(m.ek(velho, 0xFF), m.shlk(v, 8)) : m.ou(m.ek(velho, 0xFF00), v));
            return;
        }
        W(t[r], v);
    }
    // Endereço de (HL) ou (IX/IY+d) (busca o deslocamento; WZ = IX+d).
    uint32_t end_mem(uint32_t idx) {
        if (!idx) return par(H, L);
        const int32_t d = (int8_t)op8();
        const uint32_t a = m16(m.somak(R(idx == 1 ? IX : IY), (uint32_t)d));
        W(WZ, a);
        return a;
    }

    // ---- flags
    uint32_t sz(uint32_t v) {  // v com 8 bits ou mais (vale o byte de baixo)
        const uint32_t b8 = m8(v);
        return m.sel(m.igualk(b8, 0), k(ZF), m.ek(b8, SF));
    }
    uint32_t paridade(uint32_t v) {  // PF se o número de bits 1 é par
        uint32_t x = m.xou(v, m.shrk(v, 4));
        x = m.xou(x, m.shrk(x, 2));
        x = m.xou(x, m.shrk(x, 1));
        return m.ek(m.xouk(m.shlk(x, 2), PF), PF);
    }
    uint32_t szp(uint32_t v) { return m.ou(m.ou(sz(v), m.ek(v, YF | XF)), paridade(v)); }
    uint32_t szyxch(uint32_t acc, uint32_t val, uint32_t res) {
        uint32_t f = m.ou(sz(res), m.ek(res, YF | XF));
        f = m.ou(f, m.ek(m.shrk(res, 8), CF));
        return m.ou(f, m.ek(m.xou(m.xou(acc, val), res), HF));
    }
    uint32_t flags_soma(uint32_t acc, uint32_t val, uint32_t res) {
        const uint32_t v = m.ek(m.shrk(m.e(m.xouk(m.xou(val, acc), 0x80), m.xou(val, res)), 5), PF);
        return m.ou(szyxch(acc, val, res), v);
    }
    uint32_t flags_sub(uint32_t acc, uint32_t val, uint32_t res) {
        const uint32_t v = m.ek(m.shrk(m.e(m.xou(val, acc), m.xou(res, acc)), 5), PF);
        return m.ouk(m.ou(szyxch(acc, val, res), v), NF);
    }

    // ALU de 8 bits em A: 0 ADD, 1 ADC, 2 SUB, 3 SBC, 4 AND, 5 XOR, 6 OR, 7 CP
    void alu(uint32_t op, uint32_t val) {
        const uint32_t a = R(A);
        switch (op) {
            case 0: case 1: {
                uint32_t res = m.soma(a, val);
                if (op == 1) res = m.soma(res, m.ek(R(F), CF));
                W(F, flags_soma(a, val, res));
                W(A, m8(res));
                break;
            }
            case 2: case 3: {
                uint32_t res = m.sub(a, val);
                if (op == 3) res = m.sub(res, m.ek(R(F), CF));
                W(F, flags_sub(a, val, res));
                W(A, m8(res));
                break;
            }
            case 4: {
                const uint32_t r = m.e(a, val);
                W(A, r);
                W(F, m.ouk(szp(r), HF));
                break;
            }
            case 5: case 6: {
                const uint32_t r = op == 5 ? m.xou(a, val) : m.ou(a, val);
                W(A, r);
                W(F, szp(r));
                break;
            }
            default: {  // CP: X/Y vêm do operando
                const uint32_t res = m.sub(a, val);
                uint32_t f = m.ou(sz(res), m.ek(val, YF | XF));
                f = m.ou(f, m.ek(m.shrk(res, 8), CF));
                f = m.ou(f, m.ek(m.xou(m.xou(a, val), res), HF));
                f = m.ou(f, m.ek(m.shrk(m.e(m.xou(val, a), m.xou(res, a)), 5), PF));
                W(F, m.ouk(f, NF));
                break;
            }
        }
    }
    uint32_t inc8(uint32_t v) {
        const uint32_t res = m8(m.somak(v, 1));
        uint32_t f = m.ou(m.ou(sz(res), m.ek(res, YF | XF)), m.ek(m.xou(res, v), HF));
        f = m.ou(f, m.sel(m.igualk(res, 0x80), k(PF), k(0)));
        W(F, m.ou(f, m.ek(R(F), CF)));
        return res;
    }
    uint32_t dec8(uint32_t v) {
        const uint32_t res = m8(m.subk(v, 1));
        uint32_t f = m.ou(m.ou(sz(res), m.ek(res, YF | XF)), m.ek(m.xou(res, v), HF));
        f = m.ou(f, m.sel(m.igualk(res, 0x7F), k(PF), k(0)));
        W(F, m.ouk(m.ou(f, m.ek(R(F), CF)), NF));
        return res;
    }
    // CB: 0 RLC, 1 RRC, 2 RL, 3 RR, 4 SLA, 5 SRA, 6 SLL, 7 SRL
    uint32_t rot(uint32_t y, uint32_t v) {
        uint32_t res, c;
        switch (y) {
            case 0: res = m.ou(m.shlk(v, 1), m.shrk(v, 7)); c = m.shrk(v, 7); break;
            case 1: res = m.ou(m.shrk(v, 1), m.shlk(v, 7)); c = m.ek(v, 1); break;
            case 2: res = m.ou(m.shlk(v, 1), m.ek(R(F), CF)); c = m.shrk(v, 7); break;
            case 3: res = m.ou(m.shrk(v, 1), m.shlk(m.ek(R(F), CF), 7)); c = m.ek(v, 1); break;
            case 4: res = m.shlk(v, 1); c = m.shrk(v, 7); break;
            case 5: res = m.ou(m.shrk(v, 1), m.ek(v, 0x80)); c = m.ek(v, 1); break;
            case 6: res = m.ouk(m.shlk(v, 1), 1); c = m.shrk(v, 7); break;
            default: res = m.shrk(v, 1); c = m.ek(v, 1); break;
        }
        res = m8(res);
        W(F, m.ou(szp(res), c));
        return res;
    }
    // BIT y,v; xy = de onde vêm X/Y
    void bit(uint32_t y, uint32_t v, uint32_t xy) {
        const uint32_t res = m.ek(v, 1u << y);
        const uint32_t nz = m.difk(res, 0);
        const uint32_t s = m.sel(nz, k(y == 7 ? SF : 0), k(ZF | PF));
        W(F, m.ou(m.ou(m.ouk(m.ek(R(F), CF), HF), s), m.ek(xy, YF | XF)));
    }
    // Acumulador: 0 RLCA, 1 RRCA, 2 RLA, 3 RRA, 4 DAA, 5 CPL, 6 SCF, 7 CCF
    void acum(uint32_t y) {
        const uint32_t a = R(A), f = R(F);
        const uint32_t szpf = m.ek(f, SF | ZF | PF);
        switch (y) {
            case 0: case 1: case 2: case 3: {
                uint32_t res, c;
                if (y == 0) res = m.ou(m.shlk(a, 1), m.shrk(a, 7)), c = m.shrk(a, 7);
                else if (y == 1) res = m.ou(m.shrk(a, 1), m.shlk(a, 7)), c = m.ek(a, 1);
                else if (y == 2) res = m.ou(m.shlk(a, 1), m.ek(f, CF)), c = m.shrk(a, 7);
                else res = m.ou(m.shrk(a, 1), m.shlk(m.ek(f, CF), 7)), c = m.ek(a, 1);
                res = m8(res);
                W(F, m.ou(m.ou(c, szpf), m.ek(res, YF | XF)));
                W(A, res);
                break;
            }
            case 4: {  // DAA
                const uint32_t lo = m.ou(m.menor_u(k(9), m.ek(a, 0xF)), m.difk(m.ek(f, HF), 0));
                const uint32_t hi = m.ou(m.menor_u(k(0x99), a), m.difk(m.ek(f, CF), 0));
                const uint32_t dif = m.ou(m.sel(lo, k(0x06), k(0)), m.sel(hi, k(0x60), k(0)));
                const uint32_t res = m8(m.sel(m.difk(m.ek(f, NF), 0), m.sub(a, dif), m.soma(a, dif)));
                uint32_t nf = m.ek(f, CF | NF);
                nf = m.ou(nf, m.sel(m.menor_u(k(0x99), a), k(CF), k(0)));
                nf = m.ou(nf, m.ek(m.xou(a, res), HF));
                W(F, m.ou(nf, szp(res)));
                W(A, res);
                break;
            }
            case 5: {  // CPL
                const uint32_t res = m.xouk(a, 0xFF);
                W(A, res);
                W(F, m.ou(m.ouk(m.ek(f, SF | ZF | PF | CF), HF | NF), m.ek(res, YF | XF)));
                break;
            }
            case 6:  // SCF
                W(F, m.ou(m.ouk(m.ek(f, SF | ZF | PF), CF), m.ek(a, YF | XF)));
                break;
            default: {  // CCF
                const uint32_t x = m.ou(m.ou(m.ek(f, SF | ZF | PF | CF), m.shlk(m.ek(f, CF), 4)), m.ek(a, YF | XF));
                W(F, m.xouk(x, CF));
                break;
            }
        }
    }
    // cc: 0 NZ, 1 Z, 2 NC, 3 C, 4 PO, 5 PE, 6 P, 7 M
    uint32_t cond(uint32_t y) {
        static const uint32_t mascara[4] = {ZF, CF, PF, SF};
        const uint32_t bitv = m.ek(R(F), mascara[y >> 1]);
        return (y & 1) ? m.difk(bitv, 0) : m.igualk(bitv, 0);
    }
    uint32_t ncond(uint32_t y) { return cond(y ^ 1); }

    void empilhar(uint32_t v) {  // v com 16 bits
        const uint32_t s1 = m16(m.subk(R(SP), 1));
        wr(s1, m.shrk(v, 8));
        const uint32_t s2 = m16(m.subk(s1, 1));
        wr(s2, v);
        W(SP, s2);
    }
    uint32_t desempilhar() {
        const uint32_t s = R(SP);
        const uint32_t lo = rd(s);
        const uint32_t s1 = m16(m.somak(s, 1));
        const uint32_t hi = rd(s1);
        W(SP, m16(m.somak(s1, 1)));
        return m.ou(lo, m.shlk(hi, 8));
    }

    void add16(uint32_t idx, uint32_t val) {
        const uint32_t acc = rp(2, idx);
        W(WZ, m16(m.somak(acc, 1)));
        const uint32_t res = m.soma(acc, val);
        rp_w(2, idx, m16(res));
        uint32_t f = m.ek(R(F), SF | ZF | PF);
        f = m.ou(f, m.ek(m.shrk(m.xou(m.xou(acc, res), val), 8), HF));
        f = m.ou(f, m.ek(m.shrk(res, 16), CF));
        W(F, m.ou(f, m.ek(m.shrk(res, 8), YF | XF)));
    }
    void adc_sbc16(bool sub, uint32_t val) {
        const uint32_t acc = par(H, L);
        W(WZ, m16(m.somak(acc, 1)));
        const uint32_t c = m.ek(R(F), CF);
        const uint32_t res = sub ? m.sub(m.sub(acc, val), c) : m.soma(m.soma(acc, val), c);
        par_w(H, L, m16(res));
        uint32_t v;
        if (sub) v = m.shrk(m.ek(m.e(m.xou(val, acc), m.xou(acc, res)), 0x8000), 13);
        else v = m.shrk(m.ek(m.e(m.xouk(m.xou(val, acc), 0x8000), m.xou(val, res)), 0x8000), 13);
        uint32_t f = m.ou(v, m.ek(m.shrk(m.xou(m.xou(acc, res), val), 8), HF));
        f = m.ou(f, m.ek(m.shrk(res, 16), CF));
        f = m.ou(f, m.ek(m.shrk(res, 8), SF | YF | XF));
        f = m.ou(f, m.sel(m.igualk(m16(res), 0), k(ZF), k(0)));
        W(F, sub ? m.ouk(f, NF) : f);
    }
};

}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    b = Bloco{};
    b.pc = pc0 & 0xFFFF;
    G g(b, mapa);
    Montador& m = g.m;
    g.pc = pc0 & 0xFFFF;
    g.W(EI, m.k(0));  // EI vale só até a instrução seguinte (o console olha entre blocos)

    while (b.instrucoes < max_instrucoes) {
        const uint32_t pc_inst = g.pc;
        const size_t ninsts = b.insts.size(), ntrechos = b.trechos.size();
        const uint32_t nbytes = b.bytes;
        uint32_t op = g.op8();
        if (g.falhou) break;
        b.instrucoes++;
        uint32_t idx = 0, m1 = 1, ciclos = 0;
        while ((op == 0xDD || op == 0xFD) && !g.falhou) {  // prefixos (o último vale)
            idx = op == 0xDD ? 1 : 2;
            ciclos += 4;
            m1++;
            op = g.op8();
        }
        bool fim = false;              // termina depois desta instrução, no próximo PC
        uint32_t saida = 0xFFFFFFFFu;  // saída calculada (valor da IR)
        auto proximo = [&] { return g.pc; };
        auto contar = [&](uint32_t n) {  // ciclos e R (uma vez por instrução, antes dos acessos)
            g.W(R, m.somak(g.R(R), m1));
            m.ciclos(ciclos + n);
        };
        const uint32_t x = op >> 6, y = (op >> 3) & 7, z = op & 7, p = y >> 1, q = y & 1;

        if (g.falhou) {
        } else if (op == 0xCB && idx) {  // DDCB/FDCB d op
            const uint32_t a = g.end_mem(idx);
            const uint32_t o = g.op8();
            if (!g.falhou) {  // o d e o opcode do DDCB não são M1: R anda só pelo DD e pelo CB
                const uint32_t ox = o >> 6, oy = (o >> 3) & 7, oz = o & 7;
                contar(ox == 1 ? 16 : 19);
                const uint32_t v = g.rd(a);
                if (ox == 1) {
                    g.bit(oy, v, m.shrk(a, 8));
                } else {
                    uint32_t res;
                    if (ox == 0) res = g.rot(oy, v);
                    else if (ox == 2) res = m.ek(v, ~(1u << oy) & 0xFF);
                    else res = m.ouk(v, 1u << oy);
                    g.wr(a, res);
                    if (oz != 6) g.r8_w(oz, 0, res);
                }
            }
        } else if (op == 0xCB) {
            const uint32_t o = g.op8();
            if (!g.falhou) {
                m1++;
                const uint32_t ox = o >> 6, oy = (o >> 3) & 7, oz = o & 7;
                if (oz == 6) {
                    contar(ox == 1 ? 12 : 15);
                    const uint32_t a = g.par(H, L);
                    const uint32_t v = g.rd(a);
                    if (ox == 1) {
                        g.bit(oy, v, m.shrk(g.R(WZ), 8));
                    } else {
                        uint32_t res;
                        if (ox == 0) res = g.rot(oy, v);
                        else if (ox == 2) res = m.ek(v, ~(1u << oy) & 0xFF);
                        else res = m.ouk(v, 1u << oy);
                        g.wr(a, res);
                    }
                } else {
                    contar(8);
                    const uint32_t v = g.r8(oz, 0);
                    if (ox == 1) {
                        g.bit(oy, v, v);
                    } else {
                        uint32_t res;
                        if (ox == 0) res = g.rot(oy, v);
                        else if (ox == 2) res = m.ek(v, ~(1u << oy) & 0xFF);
                        else res = m.ouk(v, 1u << oy);
                        g.r8_w(oz, 0, res);
                    }
                }
            }
        } else if (op == 0xED) {
            const uint32_t o = g.op8();
            if (!g.falhou) {
                m1++;
                const uint32_t ox = o >> 6, oy = (o >> 3) & 7, oz = o & 7, op_ = oy >> 1, oq = oy & 1;
                if (ox == 1) {
                    switch (oz) {
                        case 0: {  // IN r,(C)
                            contar(12);
                            const uint32_t bc = g.par(B, C);
                            const uint32_t v = g.porta_in(bc);
                            g.W(WZ, g.m16(m.somak(bc, 1)));
                            g.W(F, m.ou(m.ek(g.R(F), CF), g.szp(v)));
                            if (oy != 6) g.r8_w(oy, 0, v);
                            break;
                        }
                        case 1: {  // OUT (C),r
                            contar(12);
                            const uint32_t bc = g.par(B, C);
                            g.porta_out(bc, oy == 6 ? m.k(0) : g.r8(oy, 0));
                            g.W(WZ, g.m16(m.somak(bc, 1)));
                            break;
                        }
                        case 2:  // SBC/ADC HL,rp
                            contar(15);
                            g.adc_sbc16(oq == 0, g.rp(op_, 0));
                            break;
                        case 3: {  // LD (nn),rp / LD rp,(nn)
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            contar(20);
                            if (oq == 0) g.wr16(m.k(nn), g.rp(op_, 0));
                            else g.rp_w(op_, 0, g.rd16(m.k(nn)));
                            g.W(WZ, m.k((nn + 1) & 0xFFFF));
                            break;
                        }
                        case 4: {  // NEG
                            contar(8);
                            const uint32_t a = g.R(A);
                            const uint32_t res = m.sub(m.k(0), a);
                            g.W(F, g.flags_sub(m.k(0), a, res));
                            g.W(A, g.m8(res));
                            break;
                        }
                        case 5:  // RETN/RETI
                            contar(14);
                            saida = g.desempilhar();
                            g.W(WZ, saida);
                            g.W(IFF1, g.R(IFF2));
                            break;
                        case 6:  // IM
                            contar(8);
                            g.W(IM, m.k((oy & 3) == 0 || (oy & 3) == 1 ? 0 : (oy & 3) == 2 ? 1 : 2));
                            break;
                        default:
                            switch (oy) {
                                case 0: contar(9); g.W(I, g.R(A)); break;  // LD I,A
                                case 1:                                    // LD R,A
                                    contar(9);
                                    g.W(R, g.R(A));
                                    g.W(R7, m.ek(g.R(A), 0x80));
                                    break;
                                case 2: case 3: {  // LD A,I / LD A,R
                                    contar(9);
                                    const uint32_t v = oy == 2 ? g.R(I)
                                                               : m.ou(m.ek(g.R(R7), 0x80), m.ek(g.R(R), 0x7F));
                                    g.W(A, v);
                                    uint32_t f = m.ou(m.ek(g.R(F), CF), g.sz(v));
                                    f = m.ou(f, m.ek(v, YF | XF));
                                    f = m.ou(f, m.sel(m.difk(g.R(IFF2), 0), m.k(PF), m.k(0)));
                                    g.W(F, f);
                                    break;
                                }
                                case 4: case 5: {  // RRD / RLD
                                    contar(18);
                                    const uint32_t hl = g.par(H, L);
                                    const uint32_t v = g.rd(hl);
                                    const uint32_t a = g.R(A);
                                    const uint32_t l = m.ek(a, 0x0F);
                                    uint32_t na, nv;
                                    if (oy == 4) {
                                        na = m.ou(m.ek(a, 0xF0), m.ek(v, 0x0F));
                                        nv = g.m8(m.ou(m.shrk(v, 4), m.shlk(l, 4)));
                                    } else {
                                        na = m.ou(m.ek(a, 0xF0), m.shrk(v, 4));
                                        nv = g.m8(m.ou(m.shlk(v, 4), l));
                                    }
                                    g.W(A, na);
                                    g.W(F, m.ou(m.ek(g.R(F), CF), g.szp(na)));
                                    g.W(WZ, g.m16(m.somak(hl, 1)));
                                    g.wr(hl, nv);
                                    break;
                                }
                                default: contar(8); break;  // ED NOP
                            }
                            break;
                    }
                } else if (ox == 2 && oz <= 3 && oy >= 4) {  // blocos
                    const bool dec = oy & 1, rep = oy >= 6;
                    const uint32_t passo = dec ? 0xFFFF : 1;
                    uint32_t repete = 0;
                    contar(16);
                    switch (oz) {
                        case 0: {  // LDI/LDD/LDIR/LDDR
                            const uint32_t hl = g.par(H, L), de = g.par(D, E);
                            const uint32_t v = g.rd(hl);
                            g.wr(de, v);
                            g.par_w(H, L, g.m16(m.somak(hl, passo)));
                            g.par_w(D, E, g.m16(m.somak(de, passo)));
                            const uint32_t bc = g.m16(m.subk(g.par(B, C), 1));
                            g.par_w(B, C, bc);
                            const uint32_t n = m.soma(g.R(A), v);
                            uint32_t f = m.ek(g.R(F), SF | ZF | CF);
                            f = m.ou(f, m.shlk(m.ek(n, 2), 4));  // bit 1 -> Y
                            f = m.ou(f, m.ek(n, XF));            // bit 3 -> X
                            repete = m.difk(bc, 0);
                            f = m.ou(f, m.sel(repete, m.k(PF), m.k(0)));
                            g.W(F, f);
                            break;
                        }
                        case 1: {  // CPI/CPD/CPIR/CPDR
                            const uint32_t hl = g.par(H, L);
                            const uint32_t v = g.rd(hl);
                            g.par_w(H, L, g.m16(m.somak(hl, passo)));
                            g.W(WZ, g.m16(m.somak(g.R(WZ), passo)));
                            const uint32_t a = g.R(A);
                            uint32_t res = m.sub(a, v);
                            const uint32_t bc = g.m16(m.subk(g.par(B, C), 1));
                            g.par_w(B, C, bc);
                            uint32_t f = m.ouk(m.ou(m.ek(g.R(F), CF), g.sz(res)), NF);
                            const uint32_t h = m.menor_u(m.ek(a, 0xF), m.ek(res, 0xF));
                            f = m.ou(f, m.sel(h, m.k(HF), m.k(0)));
                            res = m.sub(res, h);
                            f = m.ou(f, m.shlk(m.ek(res, 2), 4));
                            f = m.ou(f, m.ek(res, XF));
                            const uint32_t nz = m.difk(bc, 0);
                            f = m.ou(f, m.sel(nz, m.k(PF), m.k(0)));
                            g.W(F, f);
                            repete = m.e(nz, m.igualk(m.ek(f, ZF), 0));
                            break;
                        }
                        case 2: {  // INI/IND/INIR/INDR
                            const uint32_t bc = g.par(B, C);
                            const uint32_t v = g.porta_in(bc);
                            g.W(WZ, g.m16(m.somak(bc, passo)));
                            const uint32_t nb = g.m8(m.subk(g.R(B), 1));
                            g.W(B, nb);
                            const uint32_t hl = g.par(H, L);
                            g.wr(hl, v);
                            g.par_w(H, L, g.m16(m.somak(hl, passo)));
                            const uint32_t c1 = g.m8(m.somak(g.R(C), dec ? 0xFFFFFFFFu : 1));
                            uint32_t f = m.ou(g.sz(nb), m.ek(nb, XF | YF));
                            f = m.ou(f, m.shrk(m.ek(v, SF), 6));  // bit 7 -> N
                            const uint32_t t = m.soma(c1, v);
                            f = m.ou(f, m.sel(m.difk(m.ek(t, 0x100), 0), m.k(HF | CF), m.k(0)));
                            f = m.ou(f, g.paridade(m.xou(m.ek(t, 7), nb)));
                            g.W(F, f);
                            repete = m.difk(nb, 0);
                            break;
                        }
                        default: {  // OUTI/OUTD/OTIR/OTDR
                            const uint32_t hl = g.par(H, L);
                            const uint32_t v = g.rd(hl);
                            const uint32_t nb = g.m8(m.subk(g.R(B), 1));
                            g.W(B, nb);
                            const uint32_t bc = g.par(B, C);
                            g.porta_out(bc, v);
                            g.par_w(H, L, g.m16(m.somak(hl, passo)));
                            g.W(WZ, g.m16(m.somak(bc, passo)));
                            uint32_t f = m.ou(g.sz(nb), m.ek(nb, XF | YF));
                            f = m.ou(f, m.shrk(m.ek(v, SF), 6));
                            const uint32_t t = m.soma(g.R(L), v);
                            f = m.ou(f, m.sel(m.difk(m.ek(t, 0x100), 0), m.k(HF | CF), m.k(0)));
                            f = m.ou(f, g.paridade(m.xou(m.ek(t, 7), nb)));
                            g.W(F, f);
                            repete = m.difk(nb, 0);
                            break;
                        }
                    }
                    if (rep) {  // repete a instrução: o PC volta, +5 ciclos, WZ = PC + 1
                        m.ciclos_v(m.sel(repete, m.k(5), m.k(0)));
                        g.W(WZ, m.sel(repete, m.k((pc_inst + 1) & 0xFFFF), g.R(WZ)));
                        saida = m.sel(repete, m.k(pc_inst), m.k(proximo()));
                    }
                } else {
                    contar(8);  // ED NOP
                }
            }
        } else {
            // ---- tabela principal (com IX/IY no lugar de HL quando idx != 0)
            switch (x) {
                case 0:
                    switch (z) {
                        case 0:
                            if (y == 0) {
                                contar(4);
                            } else if (y == 1) {  // EX AF,AF'
                                contar(4);
                                const uint32_t af = g.par(A, F);
                                g.par_w(A, F, g.R(AF2));
                                g.W(AF2, af);
                            } else if (y == 2) {  // DJNZ
                                const int32_t d = (int8_t)g.op8();
                                if (g.falhou) break;
                                const uint32_t alvo = (g.pc + (uint32_t)d) & 0xFFFF;
                                contar(8);
                                const uint32_t nb = g.m8(m.subk(g.R(B), 1));
                                g.W(B, nb);
                                const uint32_t c = m.difk(nb, 0);
                                m.ciclos_v(m.sel(c, m.k(5), m.k(0)));
                                g.W(WZ, m.sel(c, m.k(alvo), g.R(WZ)));
                                m.sai_se(c, alvo);
                            } else if (y == 3) {  // JR
                                const int32_t d = (int8_t)g.op8();
                                if (g.falhou) break;
                                const uint32_t alvo = (g.pc + (uint32_t)d) & 0xFFFF;
                                contar(12);
                                g.W(WZ, m.k(alvo));
                                saida = m.k(alvo);
                            } else {  // JR cc
                                const int32_t d = (int8_t)g.op8();
                                if (g.falhou) break;
                                const uint32_t alvo = (g.pc + (uint32_t)d) & 0xFFFF;
                                contar(7);
                                const uint32_t c = g.cond(y - 4);
                                m.ciclos_v(m.sel(c, m.k(5), m.k(0)));
                                g.W(WZ, m.sel(c, m.k(alvo), g.R(WZ)));
                                m.sai_se(c, alvo);
                            }
                            break;
                        case 1:
                            if (q == 0) {  // LD rp,nn
                                const uint32_t nn = g.op16();
                                if (g.falhou) break;
                                contar(10);
                                g.rp_w(p, idx, m.k(nn));
                            } else {  // ADD HL,rp
                                contar(11);
                                g.add16(idx, g.rp(p, idx));
                            }
                            break;
                        case 2:
                            if (p < 2) {
                                contar(7);
                                const uint32_t a = p == 0 ? g.par(B, C) : g.par(D, E);
                                if (q == 0) {  // LD (BC/DE),A
                                    g.wr(a, g.R(A));
                                    g.W(WZ, m.ou(g.m8(m.somak(a, 1)), m.shlk(g.R(A), 8)));
                                } else {  // LD A,(BC/DE)
                                    g.W(A, g.rd(a));
                                    g.W(WZ, g.m16(m.somak(a, 1)));
                                }
                            } else {
                                const uint32_t nn = g.op16();
                                if (g.falhou) break;
                                const uint32_t a = m.k(nn);
                                if (p == 2) {
                                    contar(16);
                                    if (q == 0) g.wr16(a, g.rp(2, idx));
                                    else g.rp_w(2, idx, g.rd16(a));
                                    g.W(WZ, m.k((nn + 1) & 0xFFFF));
                                } else {
                                    contar(13);
                                    if (q == 0) {
                                        g.wr(a, g.R(A));
                                        g.W(WZ, m.ou(m.k((nn + 1) & 0xFF), m.shlk(g.R(A), 8)));
                                    } else {
                                        g.W(A, g.rd(a));
                                        g.W(WZ, m.k((nn + 1) & 0xFFFF));
                                    }
                                }
                            }
                            break;
                        case 3:  // INC/DEC rp
                            contar(6);
                            g.rp_w(p, idx, g.m16(q == 0 ? m.somak(g.rp(p, idx), 1) : m.subk(g.rp(p, idx), 1)));
                            break;
                        case 4: case 5:  // INC/DEC r
                            if (y == 6) {
                                const uint32_t a = g.end_mem(idx);
                                if (g.falhou) break;
                                contar(idx ? 19 : 11);
                                const uint32_t v = g.rd(a);
                                g.wr(a, z == 4 ? g.inc8(v) : g.dec8(v));
                            } else {
                                contar(4);
                                const uint32_t v = g.r8(y, idx);
                                g.r8_w(y, idx, z == 4 ? g.inc8(v) : g.dec8(v));
                            }
                            break;
                        case 6:  // LD r,n
                            if (y == 6) {
                                const uint32_t a = g.end_mem(idx);
                                const uint32_t n = g.op8();
                                if (g.falhou) break;
                                contar(idx ? 15 : 10);
                                g.wr(a, m.k(n));
                            } else {
                                const uint32_t n = g.op8();
                                if (g.falhou) break;
                                contar(7);
                                g.r8_w(y, idx, m.k(n));
                            }
                            break;
                        default:
                            contar(4);
                            g.acum(y);
                            break;
                    }
                    break;
                case 1:
                    if (op == 0x76) {  // HALT: o PC fica no byte 76 (depois de um prefixo, também)
                        contar(4);
                        g.W(HALT, m.k(1));
                        m.ajuda(AjSair, m.k(0), m.k(0));
                        saida = m.k((g.pc - 1) & 0xFFFF);
                    } else if (y == 6 || z == 6) {  // com memória: H/L são os de verdade
                        const uint32_t a = g.end_mem(idx);
                        if (g.falhou) break;
                        contar(idx ? 15 : 7);
                        if (y == 6) g.wr(a, g.r8(z, 0));
                        else g.r8_w(y, 0, g.rd(a));
                    } else {
                        contar(4);
                        g.r8_w(y, idx, g.r8(z, idx));
                    }
                    break;
                case 2:
                    if (z == 6) {
                        const uint32_t a = g.end_mem(idx);
                        if (g.falhou) break;
                        contar(idx ? 15 : 7);
                        g.alu(y, g.rd(a));
                    } else {
                        contar(4);
                        g.alu(y, g.r8(z, idx));
                    }
                    break;
                default:
                    switch (z) {
                        case 0: {  // RET cc
                            contar(5);
                            const uint32_t c = g.cond(y);
                            m.ciclos_v(m.sel(c, m.k(6), m.k(0)));
                            m.sai_se(m.igualk(c, 0), proximo());
                            saida = g.desempilhar();
                            g.W(WZ, saida);
                            break;
                        }
                        case 1:
                            if (q == 0) {  // POP
                                contar(10);
                                g.rp2_w(p, idx, g.desempilhar());
                            } else if (p == 0) {  // RET
                                contar(10);
                                saida = g.desempilhar();
                                g.W(WZ, saida);
                            } else if (p == 1) {  // EXX
                                contar(4);
                                const uint32_t bc = g.par(B, C), de = g.par(D, E), hl = g.par(H, L);
                                g.par_w(B, C, g.R(BC2));
                                g.par_w(D, E, g.R(DE2));
                                g.par_w(H, L, g.R(HL2));
                                g.W(BC2, bc);
                                g.W(DE2, de);
                                g.W(HL2, hl);
                            } else if (p == 2) {  // JP (HL)
                                contar(4);
                                saida = g.rp(2, idx);
                            } else {  // LD SP,HL
                                contar(6);
                                g.W(SP, g.rp(2, idx));
                            }
                            break;
                        case 2: {  // JP cc,nn
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            contar(10);
                            g.W(WZ, m.k(nn));
                            m.sai_se(g.cond(y), nn);
                            break;
                        }
                        case 3:
                            switch (y) {
                                case 0: {  // JP nn
                                    const uint32_t nn = g.op16();
                                    if (g.falhou) break;
                                    contar(10);
                                    g.W(WZ, m.k(nn));
                                    saida = m.k(nn);
                                    break;
                                }
                                case 2: case 3: {  // OUT (n),A / IN A,(n)
                                    const uint32_t n = g.op8();
                                    if (g.falhou) break;
                                    contar(11);
                                    const uint32_t a = g.R(A);
                                    const uint32_t porta = m.ouk(m.shlk(a, 8), n);
                                    if (y == 2) {
                                        g.porta_out(porta, a);
                                        g.W(WZ, m.ouk(m.shlk(a, 8), (n + 1) & 0xFF));
                                    } else {
                                        g.W(A, g.porta_in(porta));
                                        g.W(WZ, g.m16(m.somak(porta, 1)));
                                    }
                                    break;
                                }
                                case 4: {  // EX (SP),HL
                                    contar(19);
                                    const uint32_t s = g.R(SP);
                                    const uint32_t s1 = g.m16(m.somak(s, 1));
                                    const uint32_t lo = g.rd(s);
                                    const uint32_t hi = g.rd(s1);
                                    const uint32_t hl = g.rp(2, idx);
                                    g.wr(s1, m.shrk(hl, 8));
                                    g.wr(s, hl);
                                    const uint32_t novo = m.ou(lo, m.shlk(hi, 8));
                                    g.rp_w(2, idx, novo);
                                    g.W(WZ, novo);
                                    break;
                                }
                                case 5: {  // EX DE,HL (sempre HL)
                                    contar(4);
                                    const uint32_t de = g.par(D, E), hl = g.par(H, L);
                                    g.par_w(D, E, hl);
                                    g.par_w(H, L, de);
                                    break;
                                }
                                case 6:  // DI
                                    contar(4);
                                    g.W(IFF1, m.k(0));
                                    g.W(IFF2, m.k(0));
                                    break;
                                default:  // EI
                                    contar(4);
                                    g.W(IFF1, m.k(1));
                                    g.W(IFF2, m.k(1));
                                    g.W(EI, m.k(1));
                                    fim = true;
                                    break;
                            }
                            break;
                        case 4: {  // CALL cc,nn
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            contar(10);
                            const uint32_t c = g.cond(y);
                            m.ciclos_v(m.sel(c, m.k(7), m.k(0)));
                            g.W(WZ, m.k(nn));
                            m.sai_se(m.igualk(c, 0), proximo());
                            g.empilhar(m.k(proximo()));
                            b.retorno = g.pc & 0xFFFF;
                            saida = m.k(nn);
                            break;
                        }
                        case 5:
                            if (q == 0) {  // PUSH
                                contar(11);
                                g.empilhar(g.rp2(p, idx));
                            } else {  // CALL nn (p == 0; DD/ED/FD já tratados)
                                const uint32_t nn = g.op16();
                                if (g.falhou) break;
                                contar(17);
                                g.W(WZ, m.k(nn));
                                g.empilhar(m.k(proximo()));
                                b.retorno = g.pc & 0xFFFF;
                                saida = m.k(nn);
                            }
                            break;
                        case 6: {  // ALU n
                            const uint32_t n = g.op8();
                            if (g.falhou) break;
                            contar(7);
                            g.alu(y, m.k(n));
                            break;
                        }
                        default:  // RST
                            contar(11);
                            g.empilhar(m.k(proximo()));
                            b.retorno = g.pc & 0xFFFF;
                            g.W(WZ, m.k(y * 8));
                            saida = m.k(y * 8);
                            break;
                    }
                    break;
            }
        }
        if (g.falhou) {  // a instrução saiu da memória direta: o bloco acaba antes dela
            b.insts.resize(ninsts);
            b.trechos.resize(ntrechos);
            b.bytes = nbytes;
            b.instrucoes--;
            g.pc = pc_inst;
            break;
        }
        if (saida != 0xFFFFFFFFu) {
            m.sai(saida);
            return true;
        }
        if (fim) break;
        // escreveu numa página com código (talvez a próxima instrução deste bloco): sai e o executor retraduz
        m.fim_instrucao(g.pc & 0xFFFF);
    }
    if (b.instrucoes == 0) return false;
    m.sai_k(g.pc & 0xFFFF);
    return true;
}

}  // namespace rhemu::z80
