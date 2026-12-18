#include "tradutor.hpp"

namespace rhemu::sm83 {
using namespace rhemu::jit;

namespace {

constexpr uint32_t kNada = 0xFFFFFFFFu;

// Uma instrução por vez. Flags calculadas na hora (F inteiro), como no interpretador de referência.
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

    uint32_t par(Reg hi, Reg lo) { return m.ou(m.shlk(R(hi), 8), R(lo)); }
    void par_w(Reg hi, Reg lo, uint32_t v) {  // v com 16 bits
        W(hi, m.shrk(v, 8));
        W(lo, m8(v));
    }
    uint32_t hl() { return par(H, L); }
    // rp: 0 BC, 1 DE, 2 HL, 3 SP
    uint32_t rp(uint32_t p) {
        switch (p) {
            case 0: return par(B, C);
            case 1: return par(D, E);
            case 2: return hl();
            default: return R(SP);
        }
    }
    void rp_w(uint32_t p, uint32_t v) {  // v com 16 bits
        switch (p) {
            case 0: par_w(B, C, v); break;
            case 1: par_w(D, E, v); break;
            case 2: par_w(H, L, v); break;
            default: W(SP, v); break;
        }
    }
    // r: 0 B 1 C 2 D 3 E 4 H 5 L 6 (HL) 7 A
    uint32_t r8(uint32_t i) {
        static const Reg t[8] = {B, C, D, E, H, L, A, A};
        return i == 6 ? rd(hl()) : R(t[i]);
    }
    void r8_w(uint32_t i, uint32_t v) {  // v com 8 bits
        static const Reg t[8] = {B, C, D, E, H, L, A, A};
        if (i == 6) wr(hl(), v);
        else W(t[i], v);
    }

    // ---- flags: z, n, h, c são valores 0/1 da IR (ou kNada = constante 0)
    uint32_t bit_de(uint32_t v, uint32_t pos) { return v == kNada ? k(0) : m.shlk(v, pos); }
    void flags(uint32_t z, uint32_t n, uint32_t h, uint32_t c) {
        uint32_t f = m.ou(m.ou(bit_de(z, 7), bit_de(n, 6)), m.ou(bit_de(h, 5), bit_de(c, 4)));
        W(F, f);
    }
    uint32_t um() { return k(1); }
    uint32_t zero8(uint32_t v) { return m.igualk(m8(v), 0); }
    uint32_t fz() { return m.shrk(m.ek(R(F), ZF), 7); }
    uint32_t fc() { return m.shrk(m.ek(R(F), CF), 4); }
    uint32_t cond(uint32_t y) {  // 0 NZ, 1 Z, 2 NC, 3 C (valor 0/1)
        const uint32_t v = y < 2 ? m.ek(R(F), ZF) : m.ek(R(F), CF);
        return (y & 1) ? m.difk(v, 0) : m.igualk(v, 0);
    }

    void alu(uint32_t op, uint32_t v) {
        const uint32_t a = R(A);
        switch (op) {
            case 0: case 1: {
                uint32_t ci = op == 1 ? fc() : kNada;
                uint32_t res = m.soma(a, v);
                uint32_t lo = m.soma(m.ek(a, 0xF), m.ek(v, 0xF));
                if (ci != kNada) res = m.soma(res, ci), lo = m.soma(lo, ci);
                flags(zero8(res), kNada, m.menor_u(k(0xF), lo), m.menor_u(k(0xFF), res));
                W(A, m8(res));
                break;
            }
            case 2: case 3: case 7: {
                uint32_t vv = v, vlo = m.ek(v, 0xF);
                if (op == 3) {
                    const uint32_t ci = fc();
                    vv = m.soma(v, ci);
                    vlo = m.soma(vlo, ci);
                }
                const uint32_t res = m.sub(a, vv);
                flags(zero8(res), um(), m.menor_u(m.ek(a, 0xF), vlo), m.menor_u(a, vv));
                if (op != 7) W(A, m8(res));
                break;
            }
            case 4: {
                const uint32_t r = m.e(a, v);
                W(A, r);
                flags(zero8(r), kNada, um(), kNada);
                break;
            }
            default: {
                const uint32_t r = op == 5 ? m.xou(a, v) : m.ou(a, v);
                W(A, r);
                flags(zero8(r), kNada, kNada, kNada);
                break;
            }
        }
    }
    uint32_t cb_rot(uint32_t y, uint32_t v) {
        uint32_t res, c;
        switch (y) {
            case 0: res = m.ou(m.shlk(v, 1), m.shrk(v, 7)); c = m.shrk(v, 7); break;
            case 1: res = m.ou(m.shrk(v, 1), m.shlk(v, 7)); c = m.ek(v, 1); break;
            case 2: res = m.ou(m.shlk(v, 1), fc()); c = m.shrk(v, 7); break;
            case 3: res = m.ou(m.shrk(v, 1), m.shlk(fc(), 7)); c = m.ek(v, 1); break;
            case 4: res = m.shlk(v, 1); c = m.shrk(v, 7); break;
            case 5: res = m.ou(m.shrk(v, 1), m.ek(v, 0x80)); c = m.ek(v, 1); break;
            case 6: res = m.ou(m.shrk(v, 4), m.shlk(v, 4)); c = kNada; break;
            default: res = m.shrk(v, 1); c = m.ek(v, 1); break;
        }
        res = m8(res);
        flags(zero8(res), kNada, kNada, c);
        return res;
    }
    uint32_t sp_mais(uint32_t e8) {  // ADD SP,e / LD HL,SP+e (e8 constante)
        const uint32_t sp = R(SP);
        const uint32_t h = m.menor_u(k(0xF), m.somak(m.ek(sp, 0xF), e8 & 0xF));
        const uint32_t c = m.menor_u(k(0xFF), m.somak(m.ek(sp, 0xFF), e8 & 0xFF));
        flags(kNada, kNada, h, c);
        return m16(m.somak(sp, (uint32_t)(int32_t)(int8_t)e8));
    }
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
};

}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    b = Bloco{};
    b.pc = pc0 & 0xFFFF;
    G g(b, mapa);
    Montador& m = g.m;
    g.pc = pc0 & 0xFFFF;
    // EI da instrução anterior: o IME liga agora (EI sempre fecha o bloco, então só pode ser no começo)
    g.W(IME, m.ou(g.R(IME), g.R(EI)));
    g.W(EI, m.k(0));

    while (b.instrucoes < max_instrucoes) {
        const uint32_t pc_inst = g.pc;
        const size_t ninsts = b.insts.size(), ntrechos = b.trechos.size();
        const uint32_t nbytes = b.bytes;
        const uint32_t op = g.op8();
        if (g.falhou) break;
        b.instrucoes++;
        bool fim = false;        // termina depois desta instrução, no próximo PC
        uint32_t saida = kNada;  // saída calculada (valor da IR)
        const uint32_t x = op >> 6, y = (op >> 3) & 7, z = op & 7, p = y >> 1, q = y & 1;
        auto parar = [&](Reg r, uint32_t v, uint32_t pc_saida) {
            g.W(r, m.k(v));
            m.ajuda(AjSair, m.k(0), m.k(0));
            saida = m.k(pc_saida);
        };
        auto invalido = [&] {
            m.ciclos(4);
            parar(PARADO, 2, pc_inst);
        };

        switch (x) {
            case 0:
                switch (z) {
                    case 0:
                        if (y == 0) {
                            m.ciclos(4);
                        } else if (y == 1) {  // LD (nn),SP
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            m.ciclos(20);
                            const uint32_t sp = g.R(SP);
                            g.wr(m.k(nn), sp);
                            g.wr(m.k((nn + 1) & 0xFFFF), m.shrk(sp, 8));
                        } else if (y == 2) {  // STOP
                            m.ciclos(4);
                            parar(PARADO, 1, g.pc);
                        } else {  // JR / JR cc
                            const uint32_t d = g.op8();
                            if (g.falhou) break;
                            const uint32_t alvo = (g.pc + (uint32_t)(int32_t)(int8_t)d) & 0xFFFF;
                            if (y == 3) {
                                m.ciclos(12);
                                saida = m.k(alvo);
                            } else {
                                const uint32_t c = g.cond(y - 4);
                                m.ciclos(8);
                                m.ciclos_v(m.shlk(c, 2));
                                m.sai_se(c, alvo);
                            }
                        }
                        break;
                    case 1:
                        if (q == 0) {
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            m.ciclos(12);
                            g.rp_w(p, m.k(nn));
                        } else {  // ADD HL,rp
                            m.ciclos(8);
                            const uint32_t hl = g.hl(), v = g.rp(p);
                            const uint32_t res = m.soma(hl, v);
                            const uint32_t h = m.menor_u(m.k(0xFFF), m.soma(m.ek(hl, 0xFFF), m.ek(v, 0xFFF)));
                            g.flags(g.fz(), kNada, h, m.menor_u(m.k(0xFFFF), res));
                            g.par_w(H, L, g.m16(res));
                        }
                        break;
                    case 2: {
                        m.ciclos(8);
                        const uint32_t a = p == 0 ? g.par(B, C) : p == 1 ? g.par(D, E) : g.hl();
                        if (q == 0) g.wr(a, g.R(A));
                        else g.W(A, g.rd(a));
                        if (p == 2) g.par_w(H, L, g.m16(m.somak(a, 1)));
                        if (p == 3) g.par_w(H, L, g.m16(m.subk(a, 1)));
                        break;
                    }
                    case 3:
                        m.ciclos(8);
                        g.rp_w(p, g.m16(q == 0 ? m.somak(g.rp(p), 1) : m.subk(g.rp(p), 1)));
                        break;
                    case 4: case 5: {
                        m.ciclos(y == 6 ? 12 : 4);
                        const uint32_t v = g.r8(y);
                        const uint32_t res = g.m8(z == 4 ? m.somak(v, 1) : m.subk(v, 1));
                        const uint32_t h = m.igualk(m.ek(v, 0xF), z == 4 ? 0xF : 0);
                        g.flags(g.zero8(res), z == 5 ? g.um() : kNada, h, g.fc());
                        g.r8_w(y, res);
                        break;
                    }
                    case 6: {
                        const uint32_t n = g.op8();
                        if (g.falhou) break;
                        m.ciclos(y == 6 ? 12 : 8);
                        g.r8_w(y, m.k(n));
                        break;
                    }
                    default: {
                        m.ciclos(4);
                        const uint32_t a = g.R(A);
                        switch (y) {
                            case 0: g.W(A, g.m8(m.ou(m.shlk(a, 1), m.shrk(a, 7)))); g.flags(kNada, kNada, kNada, m.shrk(a, 7)); break;
                            case 1: g.W(A, g.m8(m.ou(m.shrk(a, 1), m.shlk(a, 7)))); g.flags(kNada, kNada, kNada, m.ek(a, 1)); break;
                            case 2: g.W(A, g.m8(m.ou(m.shlk(a, 1), g.fc()))); g.flags(kNada, kNada, kNada, m.shrk(a, 7)); break;
                            case 3: g.W(A, m.ou(m.shrk(a, 1), m.shlk(g.fc(), 7))); g.flags(kNada, kNada, kNada, m.ek(a, 1)); break;
                            case 4: {  // DAA
                                const uint32_t f = g.R(F);
                                const uint32_t n = m.difk(m.ek(f, NF), 0), h = m.difk(m.ek(f, HF), 0);
                                const uint32_t c = m.difk(m.ek(f, CF), 0);
                                // soma: +60 se C ou A > 99 (e liga C); +06 se H ou nibble > 9
                                const uint32_t c_soma = m.ou(c, m.menor_u(m.k(0x99), a));
                                const uint32_t h_soma = m.ou(h, m.menor_u(m.k(9), m.ek(a, 0xF)));
                                const uint32_t ajuste_s = m.ou(m.sel(c_soma, m.k(0x60), m.k(0)), m.sel(h_soma, m.k(6), m.k(0)));
                                const uint32_t ajuste_n = m.ou(m.sel(c, m.k(0x60), m.k(0)), m.sel(h, m.k(6), m.k(0)));
                                const uint32_t res = g.m8(m.sel(n, m.sub(a, ajuste_n), m.soma(a, ajuste_s)));
                                const uint32_t c_novo = m.sel(n, c, c_soma);
                                g.W(A, res);
                                g.flags(g.zero8(res), n, kNada, c_novo);
                                break;
                            }
                            case 5:
                                g.W(A, m.xouk(a, 0xFF));
                                g.W(F, m.ouk(g.R(F), NF | HF));
                                break;
                            case 6: g.flags(g.fz(), kNada, kNada, g.um()); break;
                            default: g.flags(g.fz(), kNada, kNada, m.xouk(g.fc(), 1)); break;
                        }
                        break;
                    }
                }
                break;
            case 1:
                if (op == 0x76) {  // HALT: o PC vai para a instrução seguinte
                    m.ciclos(4);
                    parar(HALT, 1, g.pc);
                } else {
                    m.ciclos((y == 6 || z == 6) ? 8 : 4);
                    g.r8_w(y, g.r8(z));
                }
                break;
            case 2:
                m.ciclos(z == 6 ? 8 : 4);
                g.alu(y, g.r8(z));
                break;
            default:
                switch (z) {
                    case 0:
                        if (y < 4) {  // RET cc
                            const uint32_t c = g.cond(y);
                            m.ciclos(8);
                            m.ciclos_v(m.sel(c, m.k(12), m.k(0)));
                            m.sai_se(m.igualk(c, 0), g.pc);
                            saida = g.desempilhar();
                        } else if (y == 4 || y == 6) {  // LDH (n),A / LDH A,(n)
                            const uint32_t n = g.op8();
                            if (g.falhou) break;
                            m.ciclos(12);
                            if (y == 4) g.wr(m.k(0xFF00 | n), g.R(A));
                            else g.W(A, g.rd(m.k(0xFF00 | n)));
                        } else {  // ADD SP,e / LD HL,SP+e
                            const uint32_t e8 = g.op8();
                            if (g.falhou) break;
                            m.ciclos(y == 5 ? 16 : 12);
                            const uint32_t v = g.sp_mais(e8);
                            if (y == 5) g.W(SP, v);
                            else g.par_w(H, L, v);
                        }
                        break;
                    case 1:
                        if (q == 0) {  // POP
                            m.ciclos(12);
                            const uint32_t v = g.desempilhar();
                            if (p == 3) {
                                g.W(A, m.shrk(v, 8));
                                g.W(F, m.ek(v, 0xF0));
                            } else {
                                g.rp_w(p, v);
                            }
                        } else if (p < 2) {  // RET / RETI
                            m.ciclos(16);
                            saida = g.desempilhar();
                            if (p == 1) g.W(IME, m.k(1));
                        } else if (p == 2) {  // JP HL
                            m.ciclos(4);
                            saida = g.hl();
                        } else {  // LD SP,HL
                            m.ciclos(8);
                            g.W(SP, g.hl());
                        }
                        break;
                    case 2:
                        if (y < 4) {  // JP cc,nn
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            const uint32_t c = g.cond(y);
                            m.ciclos(12);
                            m.ciclos_v(m.shlk(c, 2));
                            m.sai_se(c, nn);
                        } else if (y == 4 || y == 6) {  // LD (C),A / LD A,(C)
                            m.ciclos(8);
                            const uint32_t a = m.ouk(g.R(C), 0xFF00);
                            if (y == 4) g.wr(a, g.R(A));
                            else g.W(A, g.rd(a));
                        } else {  // LD (nn),A / LD A,(nn)
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            m.ciclos(16);
                            if (y == 5) g.wr(m.k(nn), g.R(A));
                            else g.W(A, g.rd(m.k(nn)));
                        }
                        break;
                    case 3:
                        if (y == 0) {  // JP nn
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            m.ciclos(16);
                            saida = m.k(nn);
                        } else if (y == 1) {  // CB
                            const uint32_t o = g.op8();
                            if (g.falhou) break;
                            const uint32_t ox = o >> 6, oy = (o >> 3) & 7, oz = o & 7;
                            m.ciclos(oz == 6 ? (ox == 1 ? 12 : 16) : 8);
                            const uint32_t v = g.r8(oz);
                            if (ox == 0) {
                                g.r8_w(oz, g.cb_rot(oy, v));
                            } else if (ox == 1) {
                                const uint32_t z0 = m.igualk(m.ek(v, 1u << oy), 0);
                                g.flags(z0, kNada, g.um(), g.fc());
                            } else if (ox == 2) {
                                g.r8_w(oz, m.ek(v, ~(1u << oy) & 0xFF));
                            } else {
                                g.r8_w(oz, m.ouk(v, 1u << oy));
                            }
                        } else if (y == 6) {  // DI
                            m.ciclos(4);
                            g.W(IME, m.k(0));
                        } else if (y == 7) {  // EI: o IME liga depois da instrução seguinte
                            m.ciclos(4);
                            g.W(EI, m.k(1));
                            fim = true;
                        } else {
                            invalido();
                        }
                        break;
                    case 4:
                        if (y < 4) {  // CALL cc,nn
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            const uint32_t c = g.cond(y);
                            m.ciclos(12);
                            m.ciclos_v(m.sel(c, m.k(12), m.k(0)));
                            m.sai_se(m.igualk(c, 0), g.pc);
                            g.empilhar(m.k(g.pc));
                            saida = m.k(nn);
                        } else {
                            invalido();
                        }
                        break;
                    case 5:
                        if (q == 0) {  // PUSH
                            m.ciclos(16);
                            const uint32_t v = p == 3 ? m.ou(m.shlk(g.R(A), 8), m.ek(g.R(F), 0xF0)) : g.rp(p);
                            g.empilhar(v);
                        } else if (p == 0) {  // CALL nn
                            const uint32_t nn = g.op16();
                            if (g.falhou) break;
                            m.ciclos(24);
                            g.empilhar(m.k(g.pc));
                            saida = m.k(nn);
                        } else {
                            invalido();
                        }
                        break;
                    case 6: {
                        const uint32_t n = g.op8();
                        if (g.falhou) break;
                        m.ciclos(8);
                        g.alu(y, m.k(n));
                        break;
                    }
                    default:  // RST
                        m.ciclos(16);
                        g.empilhar(m.k(g.pc));
                        saida = m.k(y * 8);
                        break;
                }
                break;
        }
        if (g.falhou) {  // a instrução saiu da memória direta: o bloco acaba antes dela
            b.insts.resize(ninsts);
            b.trechos.resize(ntrechos);
            b.bytes = nbytes;
            b.instrucoes--;
            g.pc = pc_inst;
            break;
        }
        if (saida != kNada) {
            m.sai(saida);
            return true;
        }
        if (fim) break;
        m.fim_instrucao(g.pc);  // escrita em página com código: retraduz (D-75)
    }
    if (b.instrucoes == 0) return false;
    m.sai_k(g.pc & 0xFFFF);
    return true;
}

}  // namespace rhemu::sm83
