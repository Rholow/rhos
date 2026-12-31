#include "tradutor.hpp"

namespace rhemu::w65816 {
using namespace rhemu::jit;

namespace {

struct Ea {
    uint32_t lo = 0, hi = 0;  // endereços (valores da IR)
    bool imm = false;         // imediato: o valor vem do código
};

// Uma instrução por vez, com a mesma ordem de acessos e de ciclos do LakeSnes.
struct G {
    Montador m;
    const Mapa& mapa;
    Bloco& b;
    uint32_t k = 0, pc = 0;  // próximo byte a buscar (o PC anda dentro do banco)
    uint32_t e = 0, mf = 0, xf = 0;
    bool falhou = false;
    const bool sa1;

    G(Bloco& bb, const Mapa& mp, bool s) : m(bb), mapa(mp), b(bb), sa1(s) {}

    uint32_t pc_de(uint32_t p) const { return montar_pc(k, p, e, mf, xf); }

    // ---- ciclos e acessos
    void cic_k(uint32_t adr) {
        if (sa1) return m.ciclos(velocidade_sa1(adr));
        const uint32_t banco = adr >> 16, a = adr & 0xFFFF;
        if ((!(banco & 0x40) && a < 0x8000) || banco < 0x80) m.ciclos(velocidade(adr, 8));
        else m.ciclos_v(m.ler(VEL_RAPIDA));
    }
    uint32_t vel(uint32_t adr) {
        if (sa1) {   // 4 na BW-RAM ($6000-$7FFF dos bancos baixos e os bancos $40-$6F), 2 no resto
            const uint32_t janela = m.igualk(m.ek(adr, 0x40E000), 0x6000);
            const uint32_t bancos = m.menor_u(m.subk(m.shrk(adr, 20), 4), m.k(3));
            return m.somak(m.shlk(m.ou(janela, bancos), 1), 2);
        }
        const uint32_t banco = m.ek(m.shrk(adr, 16), 0xFF), a = m.ek(adr, 0xFFFF);
        const uint32_t baixo = m.e(m.igualk(m.ek(banco, 0x40), 0), m.menor_u(a, m.k(0x8000)));
        const uint32_t lento = m.ou(m.menor_u(a, m.k(0x2000)), m.xouk(m.menor_u(a, m.k(0x6000)), 1));
        const uint32_t medio = m.ou(m.menor_u(a, m.k(0x4000)), m.xouk(m.menor_u(a, m.k(0x4200)), 1));
        const uint32_t v_baixo = m.sel(lento, m.k(8), m.sel(medio, m.k(6), m.k(12)));
        const uint32_t v_alto = m.sel(m.menor_u(banco, m.k(0x80)), m.k(8), m.ler(VEL_RAPIDA));
        return m.sel(baixo, v_baixo, v_alto);
    }
    uint32_t rd(uint32_t adr) {
        m.ciclos_v(vel(adr));
        return m.ler8(adr);
    }
    uint32_t rdk(uint32_t adr) {
        cic_k(adr);
        return m.ler8(m.k(adr));
    }
    void wr(uint32_t adr, uint32_t v) {
        m.ciclos_v(vel(adr));
        m.esc8(adr, m.ek(v, 0xFF));
    }
    void idle() { m.ciclos(sa1 ? 2 : 6); }
    void idle_se(uint32_t cond) { m.ciclos_v(m.sel(cond, m.k(sa1 ? 2 : 6), m.k(0))); }

    // Busca estática (o código está numa página direta).
    uint32_t op8() {
        const uint32_t adr = k << 16 | pc;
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
        cic_k(adr);
        pc = (pc + 1) & 0xFFFF;
        b.bytes++;
        return p[off];
    }
    uint32_t op16() {
        const uint32_t lo = op8();
        return lo | op8() << 8;
    }

    // ---- registradores
    uint32_t R(Reg r) { return m.ler(r); }
    void W(Reg r, uint32_t v) { m.esc(r, v); }
    void zn(uint32_t v, bool byte) {
        W(FZ, m.igualk(m.ek(v, byte ? 0xFF : 0xFFFF), 0));
        W(FN, m.ek(m.shrk(v, byte ? 7 : 15), 1));
    }
    uint32_t ler_word(uint32_t lo, uint32_t hi) {
        const uint32_t a = rd(lo);
        return m.ou(a, m.shlk(rd(hi), 8));
    }
    void esc_word(uint32_t lo, uint32_t hi, uint32_t v, bool invertido) {
        if (invertido) {
            wr(hi, m.shrk(v, 8));
            wr(lo, v);
        } else {
            wr(lo, v);
            wr(hi, m.shrk(v, 8));
        }
    }
    uint32_t A8(uint32_t novo_baixo) { return m.ou(m.ek(R(A), 0xFF00), m.ek(novo_baixo, 0xFF)); }

    // ---- pilha
    void push(uint32_t v) {
        const uint32_t s = R(S);
        wr(s, v);
        uint32_t n = m.ek(m.subk(s, 1), 0xFFFF);
        if (e) n = m.ouk(m.ek(n, 0xFF), 0x100);
        W(S, n);
    }
    void push16(uint32_t v) {
        push(m.shrk(v, 8));
        push(v);
    }
    uint32_t pull() {
        uint32_t n = m.ek(m.somak(R(S), 1), 0xFFFF);
        if (e) n = m.ouk(m.ek(n, 0xFF), 0x100);
        W(S, n);
        return rd(n);
    }
    uint32_t pull16() {
        const uint32_t lo = pull();
        return m.ou(lo, m.shlk(pull(), 8));
    }
    uint32_t p_atual() {
        uint32_t v = m.k((mf << 5) | (xf << 4));
        v = m.ou(v, m.shlk(R(FN), 7));
        v = m.ou(v, m.shlk(R(FV), 6));
        v = m.ou(v, m.shlk(R(FD), 3));
        v = m.ou(v, m.shlk(R(FI), 2));
        v = m.ou(v, m.shlk(R(FZ), 1));
        return m.ou(v, R(FC));
    }
    // setFlags do LakeSnes com o E de agora (valor da IR, 0/1); devolve (M, X) em valores da IR.
    void por_p(uint32_t v, uint32_t ev, uint32_t& nm, uint32_t& nx) {
        W(FN, m.ek(m.shrk(v, 7), 1));
        W(FV, m.ek(m.shrk(v, 6), 1));
        W(FD, m.ek(m.shrk(v, 3), 1));
        W(FI, m.ek(m.shrk(v, 2), 1));
        W(FZ, m.ek(m.shrk(v, 1), 1));
        W(FC, m.ek(v, 1));
        nm = m.ou(m.ek(m.shrk(v, 5), 1), ev);
        nx = m.ou(m.ek(m.shrk(v, 4), 1), ev);
        W(FM, nm);
        W(FX, nx);
        W(S, m.sel(ev, m.ouk(m.ek(R(S), 0xFF), 0x100), R(S)));
        W(X, m.sel(nx, m.ek(R(X), 0xFF), R(X)));
        W(Y, m.sel(nx, m.ek(R(Y), 0xFF), R(Y)));
    }
    // PC de saída com M/X/E calculados
    uint32_t pc_v(uint32_t k_v, uint32_t pc16, uint32_t ev, uint32_t mv, uint32_t xv) {
        uint32_t v = m.ou(m.ek(pc16, 0xFFFF), m.shlk(m.ek(k_v, 0xFF), 16));
        v = m.ou(v, m.shlk(xv, 24));
        v = m.ou(v, m.shlk(mv, 25));
        return m.ou(v, m.shlk(ev, 26));
    }

    // ---- modos de endereçamento
    void dl_idle() { idle_se(m.difk(m.ek(R(D), 0xFF), 0)); }
    Ea dp() {
        const uint32_t a = op8();
        dl_idle();
        const uint32_t s = m.somak(R(D), a);
        return {m.ek(s, 0xFFFF), m.ek(m.somak(s, 1), 0xFFFF)};
    }
    Ea dpi(Reg idx) {
        const uint32_t a = op8();
        dl_idle();
        idle();
        const uint32_t s = m.soma(m.somak(R(D), a), R(idx));
        return {m.ek(s, 0xFFFF), m.ek(m.somak(s, 1), 0xFFFF)};
    }
    uint32_t base_db() { return m.shlk(R(DB), 16); }
    Ea com_ponteiro(uint32_t p, uint32_t somar) {  // DB:ponteiro (+ Y)
        uint32_t lo = m.soma(base_db(), p);
        if (somar != kSem) lo = m.ek(m.soma(lo, somar), 0xFFFFFF);
        return {lo, m.ek(m.somak(lo, 1), 0xFFFFFF)};
    }
    static constexpr uint32_t kSem = 0xFFFFFFFFu;
    Ea idp() {
        const Ea d = dp();
        return com_ponteiro(ler_word(d.lo, d.hi), kSem);
    }
    Ea idx() {
        const Ea d = dpi(X);
        return com_ponteiro(ler_word(d.lo, d.hi), kSem);
    }
    uint32_t cruza(uint32_t base16, uint32_t idxv) { return m.dif(m.shrk(base16, 8), m.shrk(m.soma(base16, idxv), 8)); }
    Ea idy(bool escrita) {
        const Ea d = dp();
        const uint32_t p = ler_word(d.lo, d.hi);
        const uint32_t y = R(Y);
        if (escrita || !xf) idle();
        else idle_se(cruza(p, y));
        return com_ponteiro(p, y);
    }
    uint32_t ponteiro24(const Ea& d) {
        const uint32_t p = ler_word(d.lo, d.hi);
        const uint32_t banco = rd(m.ek(m.somak(d.lo, 2), 0xFFFF));
        return m.ou(p, m.shlk(banco, 16));
    }
    Ea idl() {
        const Ea d = dp();
        const uint32_t p = ponteiro24(d);
        return {p, m.ek(m.somak(p, 1), 0xFFFFFF)};
    }
    Ea ily() {
        const Ea d = dp();
        const uint32_t p = m.ek(m.soma(ponteiro24(d), R(Y)), 0xFFFFFF);
        return {p, m.ek(m.somak(p, 1), 0xFFFFFF)};
    }
    Ea sr() {
        const uint32_t a = op8();
        idle();
        const uint32_t s = m.somak(R(S), a);
        return {m.ek(s, 0xFFFF), m.ek(m.somak(s, 1), 0xFFFF)};
    }
    Ea isy() {
        const Ea s = sr();
        const uint32_t p = ler_word(s.lo, s.hi);
        idle();
        return com_ponteiro(p, R(Y));
    }
    Ea abs_() {
        const uint32_t a = op16();
        const uint32_t lo = m.ou(base_db(), m.k(a));
        return {lo, m.ek(m.somak(lo, 1), 0xFFFFFF)};
    }
    Ea abi(Reg idx, bool escrita) {
        const uint32_t a = op16();
        const uint32_t iv = R(idx);
        if (escrita || !xf) idle();
        else idle_se(cruza(m.k(a), iv));
        const uint32_t lo = m.ek(m.soma(m.ou(base_db(), m.k(a)), iv), 0xFFFFFF);
        return {lo, m.ek(m.somak(lo, 1), 0xFFFFFF)};
    }
    Ea abl() {
        uint32_t a = op16();
        a |= op8() << 16;
        return {m.k(a), m.k((a + 1) & 0xFFFFFF)};
    }
    Ea alx() {
        uint32_t a = op16();
        a |= op8() << 16;
        const uint32_t lo = m.ek(m.somak(R(X), a), 0xFFFFFF);
        return {lo, m.ek(m.somak(lo, 1), 0xFFFFFF)};
    }
    // Lê o operando (imediato do código ou memória) com a largura pedida.
    uint32_t ler_op(const Ea& ea, bool largo) {
        if (ea.imm) return m.k(largo ? op16() : op8());
        return largo ? ler_word(ea.lo, ea.hi) : rd(ea.lo);
    }
    // Modo do grupo 1 (ORA..SBC) pelos 5 bits de baixo do opcode.
    Ea modo1(uint32_t baixo, bool escrita) {
        switch (baixo) {
            case 0x01: return idx();
            case 0x03: return sr();
            case 0x05: return dp();
            case 0x07: return idl();
            case 0x09: { Ea x; x.imm = true; return x; }
            case 0x0D: return abs_();
            case 0x0F: return abl();
            case 0x11: return idy(escrita);
            case 0x12: return idp();
            case 0x13: return isy();
            case 0x15: return dpi(X);
            case 0x17: return ily();
            case 0x19: return abi(Y, escrita);
            case 0x1D: return abi(X, escrita);
            default: return alx();
        }
    }

    // ---- operações
    void alu(uint32_t op, const Ea& ea) {
        const bool b8 = mf;
        if (op == 4) {  // STA
            if (b8) wr(ea.lo, R(A));
            else esc_word(ea.lo, ea.hi, R(A), false);
            return;
        }
        const uint32_t v = ler_op(ea, !b8);
        const uint32_t a = R(A);
        switch (op) {
            case 0: case 1: case 2: {
                const uint32_t r = op == 0 ? m.ou(a, v) : op == 1 ? m.e(a, v) : m.xou(a, v);
                const uint32_t na = b8 ? A8(r) : m.ek(r, 0xFFFF);
                W(A, na);
                zn(na, b8);
                break;
            }
            case 3: case 7: {
                const uint32_t arg = m.ou(m.ou(m.ek(a, 0xFFFF), m.shlk(R(FC), 16)), m.ou(m.shlk(R(FD), 17), m.k(b8 ? 0 : 1u << 18)));
                const uint32_t r = m.ajuda(op == 3 ? AjAdc : AjSbc, arg, v);
                W(FC, m.ek(m.shrk(r, 16), 1));
                W(FV, m.ek(m.shrk(r, 17), 1));
                const uint32_t na = b8 ? A8(r) : m.ek(r, 0xFFFF);
                W(A, na);
                zn(na, b8);
                break;
            }
            case 5: {
                const uint32_t na = b8 ? A8(v) : v;
                W(A, na);
                zn(na, b8);
                break;
            }
            default:  // CMP
                comparar(a, v, b8);
                break;
        }
    }
    void comparar(uint32_t r, uint32_t v, bool b8) {
        const uint32_t mask = b8 ? 0xFF : 0xFFFF;
        const uint32_t s = m.somak(m.soma(m.ek(r, mask), m.xouk(v, mask)), 1);
        W(FC, m.ek(m.shrk(s, b8 ? 8 : 16), 1));
        zn(s, b8);
    }
    void bit(const Ea& ea) {
        const bool b8 = mf;
        const uint32_t v = ler_op(ea, !b8);
        W(FZ, m.igualk(m.e(m.ek(R(A), b8 ? 0xFF : 0xFFFF), v), 0));
        W(FN, m.ek(m.shrk(v, b8 ? 7 : 15), 1));
        W(FV, m.ek(m.shrk(v, b8 ? 6 : 14), 1));
    }
    // RMW: 0 ASL, 1 ROL, 2 LSR, 3 ROR, 4 INC, 5 DEC, 6 TSB, 7 TRB
    uint32_t rmw_conta(uint32_t op, uint32_t v, bool b8) {
        const uint32_t topo = b8 ? 8 : 16, mask = b8 ? 0xFF : 0xFFFF;
        switch (op) {
            case 0: { const uint32_t r = m.shlk(v, 1); W(FC, m.ek(m.shrk(r, topo), 1)); zn(r, b8); return r; }
            case 1: { const uint32_t r = m.ou(m.shlk(v, 1), R(FC)); W(FC, m.ek(m.shrk(r, topo), 1)); zn(r, b8); return r; }
            case 2: { W(FC, m.ek(v, 1)); const uint32_t r = m.shrk(v, 1); zn(r, b8); return r; }
            case 3: {
                const uint32_t r = m.ou(m.shrk(v, 1), m.shlk(R(FC), topo - 1));
                W(FC, m.ek(v, 1));
                zn(r, b8);
                return r;
            }
            case 4: { const uint32_t r = m.somak(v, 1); zn(r, b8); return r; }
            case 5: { const uint32_t r = m.subk(v, 1); zn(r, b8); return r; }
            case 6: {
                const uint32_t a = m.ek(R(A), mask);
                W(FZ, m.igualk(m.e(a, v), 0));
                return m.ou(v, a);
            }
            default: {
                const uint32_t a = m.ek(R(A), mask);
                W(FZ, m.igualk(m.e(a, v), 0));
                return m.e(v, m.nao(a));
            }
        }
    }
    void rmw(uint32_t op, const Ea& ea) {
        const bool b8 = mf;
        if (b8) {
            const uint32_t v = rd(ea.lo);
            idle();
            wr(ea.lo, rmw_conta(op, v, true));
        } else {
            const uint32_t v = ler_word(ea.lo, ea.hi);
            idle();
            esc_word(ea.lo, ea.hi, rmw_conta(op, v, false), true);
        }
    }
    void rmw_a(uint32_t op) {  // no acumulador (ciclo interno do adrImp antes)
        idle();
        const bool b8 = mf;
        const uint32_t a = R(A);
        const uint32_t r = rmw_conta(op, b8 ? m.ek(a, 0xFF) : a, b8);
        W(A, b8 ? A8(r) : m.ek(r, 0xFFFF));
    }
    void ld_idx(Reg r, const Ea& ea) {
        const uint32_t v = ler_op(ea, !xf);
        W(r, v);
        zn(v, xf);
    }
    void st(Reg r, const Ea& ea, bool largura_x) {
        const bool b8 = largura_x ? xf : mf;
        const uint32_t v = r == FN ? m.k(0) : R(r);  // FN aqui = STZ
        if (b8) wr(ea.lo, v);
        else esc_word(ea.lo, ea.hi, v, false);
    }
    void cmp_idx(Reg r, const Ea& ea) { comparar(R(r), ler_op(ea, !xf), xf); }
};

}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    b = Bloco{};
    b.pc = pc0;
    G g(b, mapa, sa1);
    Montador& m = g.m;
    g.k = (pc0 >> 16) & 0xFF;
    g.pc = pc0 & 0xFFFF;
    g.e = (pc0 >> 26) & 1;
    g.mf = (pc0 >> 25) & 1;
    g.xf = (pc0 >> 24) & 1;
    const uint32_t e = g.e;

    while (b.instrucoes < max_instrucoes) {
        const uint32_t pc_inst = g.pc;
        const size_t ninsts = b.insts.size(), ntrechos = b.trechos.size();
        const uint32_t nbytes = b.bytes;
        const uint32_t op = g.op8();
        if (g.falhou) break;
        b.instrucoes++;
        auto proximo = [&] { return g.pc_de(g.pc); };
        bool fim = false;           // termina depois desta instrução, no próximo PC
        uint32_t saida = 0xFFFFFFFFu;  // saída calculada
        const uint32_t baixo = op & 0x1F;
        const bool grupo1 = (op & 3) == 1 || baixo == 0x12 || baixo == 0x03 || baixo == 0x07 || baixo == 0x0F ||
                            baixo == 0x13 || baixo == 0x17 || baixo == 0x1F;
        if (grupo1 && op != 0x89) {
            const uint32_t oper = op >> 5;
            const Ea ea = g.modo1(baixo, oper == 4);
            if (oper == 4 && ea.imm) {  // STA imediato não existe (0x89 é BIT #)
            } else {
                g.alu(oper, ea);
            }
        } else {
            switch (op) {
                // ---- leitura-modificação-escrita
                case 0x06: case 0x26: case 0x46: case 0x66: case 0xC6: case 0xE6:
                case 0x0E: case 0x2E: case 0x4E: case 0x6E: case 0xCE: case 0xEE:
                case 0x16: case 0x36: case 0x56: case 0x76: case 0xD6: case 0xF6:
                case 0x1E: case 0x3E: case 0x5E: case 0x7E: case 0xDE: case 0xFE: {
                    static const uint8_t qual[8] = {0, 1, 2, 3, 0, 0, 5, 4};
                    const uint32_t o = qual[op >> 5];
                    Ea ea;
                    switch (op & 0x1F) {
                        case 0x06: ea = g.dp(); break;
                        case 0x0E: ea = g.abs_(); break;
                        case 0x16: ea = g.dpi(X); break;
                        default: ea = g.abi(X, true); break;
                    }
                    g.rmw(o, ea);
                    break;
                }
                case 0x04: g.rmw(6, g.dp()); break;
                case 0x0C: g.rmw(6, g.abs_()); break;
                case 0x14: g.rmw(7, g.dp()); break;
                case 0x1C: g.rmw(7, g.abs_()); break;
                case 0x0A: g.rmw_a(0); break;
                case 0x2A: g.rmw_a(1); break;
                case 0x4A: g.rmw_a(2); break;
                case 0x6A: g.rmw_a(3); break;
                case 0x1A: g.rmw_a(4); break;
                case 0x3A: g.rmw_a(5); break;
                // ---- BIT
                case 0x24: g.bit(g.dp()); break;
                case 0x2C: g.bit(g.abs_()); break;
                case 0x34: g.bit(g.dpi(X)); break;
                case 0x3C: g.bit(g.abi(X, false)); break;
                case 0x89: {
                    const uint32_t v = m.k(g.mf ? g.op8() : g.op16());
                    g.W(FZ, m.igualk(m.e(m.ek(g.R(A), g.mf ? 0xFF : 0xFFFF), v), 0));
                    break;
                }
                // ---- LDX/LDY/STX/STY/STZ/CPX/CPY
                case 0xA2: { Ea x; x.imm = true; g.ld_idx(X, x); break; }
                case 0xA0: { Ea x; x.imm = true; g.ld_idx(Y, x); break; }
                case 0xA6: g.ld_idx(X, g.dp()); break;
                case 0xA4: g.ld_idx(Y, g.dp()); break;
                case 0xAE: g.ld_idx(X, g.abs_()); break;
                case 0xAC: g.ld_idx(Y, g.abs_()); break;
                case 0xB6: g.ld_idx(X, g.dpi(Y)); break;
                case 0xB4: g.ld_idx(Y, g.dpi(X)); break;
                case 0xBE: g.ld_idx(X, g.abi(Y, false)); break;
                case 0xBC: g.ld_idx(Y, g.abi(X, false)); break;
                case 0x86: g.st(X, g.dp(), true); break;
                case 0x84: g.st(Y, g.dp(), true); break;
                case 0x8E: g.st(X, g.abs_(), true); break;
                case 0x8C: g.st(Y, g.abs_(), true); break;
                case 0x96: g.st(X, g.dpi(Y), true); break;
                case 0x94: g.st(Y, g.dpi(X), true); break;
                case 0x64: g.st(FN, g.dp(), false); break;
                case 0x74: g.st(FN, g.dpi(X), false); break;
                case 0x9C: g.st(FN, g.abs_(), false); break;
                case 0x9E: g.st(FN, g.abi(X, true), false); break;
                case 0xE0: { Ea x; x.imm = true; g.cmp_idx(X, x); break; }
                case 0xC0: { Ea x; x.imm = true; g.cmp_idx(Y, x); break; }
                case 0xE4: g.cmp_idx(X, g.dp()); break;
                case 0xC4: g.cmp_idx(Y, g.dp()); break;
                case 0xEC: g.cmp_idx(X, g.abs_()); break;
                case 0xCC: g.cmp_idx(Y, g.abs_()); break;
                // ---- desvios
                case 0x10: case 0x30: case 0x50: case 0x70: case 0x90: case 0xB0: case 0xD0: case 0xF0: case 0x80: {
                    const int8_t off = (int8_t)g.op8();
                    if (g.falhou) break;
                    uint32_t c;
                    switch (op) {
                        case 0x10: c = m.xouk(g.R(FN), 1); break;
                        case 0x30: c = g.R(FN); break;
                        case 0x50: c = m.xouk(g.R(FV), 1); break;
                        case 0x70: c = g.R(FV); break;
                        case 0x90: c = m.xouk(g.R(FC), 1); break;
                        case 0xB0: c = g.R(FC); break;
                        case 0xD0: c = m.xouk(g.R(FZ), 1); break;
                        case 0xF0: c = g.R(FZ); break;
                        default: c = m.k(1); break;
                    }
                    const uint32_t alvo = g.pc_de((g.pc + (uint32_t)(int32_t)off) & 0xFFFF);
                    if (op == 0x80) {
                        g.idle();
                        m.sai_k(alvo);
                    } else {
                        g.idle_se(c);
                        m.sai_se(c, alvo);
                        m.sai_k(proximo());
                    }
                    return true;
                }
                case 0x82: {  // BRL
                    const uint32_t off = g.op16();
                    if (g.falhou) break;
                    g.idle();
                    m.sai_k(g.pc_de((g.pc + off) & 0xFFFF));
                    return true;
                }
                // ---- saltos
                case 0x4C: {
                    const uint32_t a = g.op16();
                    if (g.falhou) break;
                    m.sai_k(g.pc_de(a));
                    return true;
                }
                case 0x5C: {
                    const uint32_t a = g.op16();
                    const uint32_t kk = g.op8();
                    if (g.falhou) break;
                    m.sai_k(montar_pc(kk, a, e, g.mf, g.xf));
                    return true;
                }
                case 0x6C: {
                    const uint32_t a = g.op16();
                    saida = m.ou(m.k(g.pc_de(0)), g.ler_word(m.k(a), m.k((a + 1) & 0xFFFF)));
                    break;
                }
                case 0x7C: case 0xFC: {
                    uint32_t a;
                    if (op == 0xFC) {
                        const uint32_t lo = g.op8();
                        g.push16(m.k(g.pc));
                        a = lo | g.op8() << 8;
                    } else {
                        a = g.op16();
                    }
                    g.idle();
                    const uint32_t s = m.somak(g.R(X), a);
                    const uint32_t lo = m.ouk(m.ek(s, 0xFFFF), g.k << 16), hi = m.ouk(m.ek(m.somak(s, 1), 0xFFFF), g.k << 16);
                    saida = m.ou(m.k(g.pc_de(0)), g.ler_word(lo, hi));
                    break;
                }
                case 0xDC: {
                    const uint32_t a = g.op16();
                    const uint32_t p = g.ler_word(m.k(a), m.k((a + 1) & 0xFFFF));
                    const uint32_t kk = g.rdk((a + 2) & 0xFFFF);
                    saida = m.ou(m.ou(p, m.shlk(kk, 16)), m.k(montar_pc(0, 0, e, g.mf, g.xf)));
                    break;
                }
                case 0x20: {
                    const uint32_t a = g.op16();
                    g.idle();
                    g.push16(m.k((g.pc - 1) & 0xFFFF));
                    if (g.falhou) break;
                    m.sai_k(g.pc_de(a));
                    b.retorno = g.pc_de(g.pc);
                    return true;
                }
                case 0x22: {
                    const uint32_t a = g.op16();
                    g.push(m.k(g.k));
                    g.idle();
                    const uint32_t kk = g.op8();
                    g.push16(m.k((g.pc - 1) & 0xFFFF));
                    if (g.falhou) break;
                    m.sai_k(montar_pc(kk, a, e, g.mf, g.xf));
                    b.retorno = g.pc_de(g.pc);
                    return true;
                }
                case 0x60: {
                    g.idle();
                    g.idle();
                    const uint32_t p = m.somak(g.pull16(), 1);
                    g.idle();
                    saida = m.ou(m.ek(p, 0xFFFF), m.k(g.pc_de(0)));
                    break;
                }
                case 0x6B: {
                    g.idle();
                    g.idle();
                    const uint32_t p = m.somak(g.pull16(), 1);
                    const uint32_t kk = g.pull();
                    saida = m.ou(m.ou(m.ek(p, 0xFFFF), m.shlk(kk, 16)), m.k(montar_pc(0, 0, e, g.mf, g.xf)));
                    break;
                }
                case 0x40: {  // RTI
                    g.idle();
                    g.idle();
                    uint32_t nm, nx;
                    const uint32_t ev = m.k(e);
                    g.por_p(g.pull(), ev, nm, nx);
                    const uint32_t p = g.pull16();
                    const uint32_t kk = g.pull();
                    saida = g.pc_v(kk, p, ev, nm, nx);
                    break;
                }
                case 0x00: case 0x02: {  // BRK, COP
                    const uint32_t vec = op == 0x00 ? (e ? 0xFFFE : 0xFFE6) : (e ? 0xFFF4 : 0xFFE4);
                    g.op8();
                    if (!e) g.push(m.k(g.k));
                    g.push16(m.k(g.pc));
                    g.push(g.p_atual());
                    g.W(FI, m.k(1));
                    g.W(FD, m.k(0));
                    const uint32_t lo = g.rdk(vec);
                    const uint32_t hi = g.rdk(vec + 1);
                    saida = m.ou(m.ou(lo, m.shlk(hi, 8)), m.k(montar_pc(0, 0, e, g.mf, g.xf)));
                    break;
                }
                // ---- pilha
                case 0x08: g.idle(); g.push(g.p_atual()); break;
                case 0x48: g.idle(); if (g.mf) g.push(g.R(A)); else g.push16(g.R(A)); break;
                case 0xDA: g.idle(); if (g.xf) g.push(g.R(X)); else g.push16(g.R(X)); break;
                case 0x5A: g.idle(); if (g.xf) g.push(g.R(Y)); else g.push16(g.R(Y)); break;
                case 0x8B: g.idle(); g.push(g.R(DB)); break;
                case 0x4B: g.idle(); g.push(m.k(g.k)); break;
                case 0x0B: g.idle(); g.push16(g.R(D)); break;
                case 0xF4: g.push16(m.k(g.op16())); break;
                case 0xD4: {
                    const Ea d = g.dp();
                    g.push16(g.ler_word(d.lo, d.hi));
                    break;
                }
                case 0x62: {
                    const uint32_t off = g.op16();
                    g.idle();
                    g.push16(m.k((g.pc + off) & 0xFFFF));
                    break;
                }
                case 0x68: {
                    g.idle();
                    g.idle();
                    const uint32_t v = g.mf ? g.A8(g.pull()) : g.pull16();
                    g.W(A, v);
                    g.zn(v, g.mf);
                    break;
                }
                case 0xFA: case 0x7A: {
                    g.idle();
                    g.idle();
                    const uint32_t v = g.xf ? g.pull() : g.pull16();
                    g.W(op == 0xFA ? X : Y, v);
                    g.zn(v, g.xf);
                    break;
                }
                case 0xAB: {
                    g.idle();
                    g.idle();
                    const uint32_t v = g.pull();
                    g.W(DB, v);
                    g.zn(v, true);
                    break;
                }
                case 0x2B: {
                    g.idle();
                    g.idle();
                    const uint32_t v = g.pull16();
                    g.W(D, v);
                    g.zn(v, false);
                    break;
                }
                case 0x28: {  // PLP
                    g.idle();
                    g.idle();
                    uint32_t nm, nx;
                    const uint32_t ev = m.k(e);
                    g.por_p(g.pull(), ev, nm, nx);
                    saida = g.pc_v(m.k(g.k), m.k(g.pc), ev, nm, nx);
                    b.talvez[0] = g.pc_de(g.pc);   // a palavra de estado volta da pilha: o mais comum é a mesma largura
                    break;
                }
                case 0xC2: case 0xE2: {  // REP, SEP
                    const uint32_t v = g.op8();
                    uint32_t nm, nx;
                    const uint32_t ev = m.k(e);
                    const uint32_t p = g.p_atual();
                    g.por_p(op == 0xC2 ? m.ek(p, ~v & 0xFF) : m.ouk(p, v), ev, nm, nx);
                    g.idle();
                    saida = g.pc_v(m.k(g.k), m.k(g.pc), ev, nm, nx);
                    {
                        const auto novo = [&](uint32_t bit, uint32_t era) { return e || (v & bit ? op == 0xE2 : era != 0); };
                        b.talvez[0] = montar_pc(g.k, g.pc, e, novo(0x20, g.mf), novo(0x10, g.xf));
                    }
                    break;
                }
                case 0xFB: {  // XCE
                    g.idle();
                    const uint32_t novo_e = g.R(FC);
                    g.W(FC, m.k(e));
                    g.W(FE, novo_e);
                    uint32_t nm, nx;
                    g.por_p(g.p_atual(), novo_e, nm, nx);
                    saida = g.pc_v(m.k(g.k), m.k(g.pc), novo_e, nm, nx);
                    b.talvez[0] = montar_pc(g.k, g.pc, 0, g.mf, g.xf), b.talvez[1] = montar_pc(g.k, g.pc, 1, 1, 1);
                    break;
                }
                // ---- transferências e flags
                case 0xAA: case 0xA8: {
                    g.idle();
                    const uint32_t v = g.xf ? m.ek(g.R(A), 0xFF) : g.R(A);
                    g.W(op == 0xAA ? X : Y, v);
                    g.zn(v, g.xf);
                    break;
                }
                case 0x8A: case 0x98: {
                    g.idle();
                    const uint32_t src = g.R(op == 0x8A ? X : Y);
                    const uint32_t v = g.mf ? g.A8(src) : src;
                    g.W(A, v);
                    g.zn(v, g.mf);
                    break;
                }
                case 0x9B: case 0xBB: {
                    g.idle();
                    const uint32_t src = g.R(op == 0x9B ? X : Y);
                    const uint32_t v = g.xf ? m.ek(src, 0xFF) : src;
                    g.W(op == 0x9B ? Y : X, v);
                    g.zn(v, g.xf);
                    break;
                }
                case 0xBA: {
                    g.idle();
                    const uint32_t v = g.xf ? m.ek(g.R(S), 0xFF) : g.R(S);
                    g.W(X, v);
                    g.zn(v, g.xf);
                    break;
                }
                case 0x9A: g.idle(); g.W(S, e ? m.ouk(m.ek(g.R(X), 0xFF), 0x100) : g.R(X)); break;
                case 0x1B: g.idle(); g.W(S, e ? m.ouk(m.ek(g.R(A), 0xFF), 0x100) : g.R(A)); break;
                case 0x3B: { g.idle(); const uint32_t v = g.R(S); g.W(A, v); g.zn(v, false); break; }
                case 0x5B: { g.idle(); const uint32_t v = g.R(A); g.W(D, v); g.zn(v, false); break; }
                case 0x7B: { g.idle(); const uint32_t v = g.R(D); g.W(A, v); g.zn(v, false); break; }
                case 0xEB: {
                    const uint32_t a = g.R(A);
                    const uint32_t hi = m.shrk(a, 8);
                    g.W(A, m.ou(m.shlk(m.ek(a, 0xFF), 8), hi));
                    g.zn(hi, true);
                    g.idle();
                    g.idle();
                    break;
                }
                case 0xE8: case 0xC8: case 0xCA: case 0x88: {
                    g.idle();
                    const Reg r = (op == 0xE8 || op == 0xCA) ? X : Y;
                    const uint32_t v = m.ek(op == 0xE8 || op == 0xC8 ? m.somak(g.R(r), 1) : m.subk(g.R(r), 1), g.xf ? 0xFF : 0xFFFF);
                    g.W(r, v);
                    g.zn(v, g.xf);
                    break;
                }
                case 0x18: g.idle(); g.W(FC, m.k(0)); break;
                case 0x38: g.idle(); g.W(FC, m.k(1)); break;
                case 0x58: g.idle(); g.W(FI, m.k(0)); break;
                case 0x78: g.idle(); g.W(FI, m.k(1)); break;
                case 0xD8: g.idle(); g.W(FD, m.k(0)); break;
                case 0xF8: g.idle(); g.W(FD, m.k(1)); break;
                case 0xB8: g.idle(); g.W(FV, m.k(0)); break;
                case 0xEA: g.idle(); break;
                case 0x42: g.op8(); break;
                // ---- MVN/MVP: um byte por vez; a instrução se repete até A = $FFFF
                case 0x54: case 0x44: {
                    const uint32_t dest = g.op8(), src = g.op8();
                    g.W(DB, m.k(dest));
                    const uint32_t v = g.rd(m.ouk(g.R(X), src << 16));
                    g.wr(m.ouk(g.R(Y), dest << 16), v);
                    const uint32_t na = m.ek(m.subk(g.R(A), 1), 0xFFFF);
                    g.W(A, na);
                    const uint32_t mx = g.xf ? 0xFF : 0xFFFF;
                    if (op == 0x54) {
                        g.W(X, m.ek(m.somak(g.R(X), 1), mx));
                        g.W(Y, m.ek(m.somak(g.R(Y), 1), mx));
                    } else {
                        g.W(X, m.ek(m.subk(g.R(X), 1), mx));
                        g.W(Y, m.ek(m.subk(g.R(Y), 1), mx));
                    }
                    g.idle();
                    g.idle();
                    saida = m.sel(m.difk(na, 0xFFFF), m.k(g.pc_de(pc_inst)), m.k(proximo()));
                    break;
                }
                case 0xCB: case 0xDB:  // WAI, STP
                    g.W(op == 0xCB ? ESPERA : PARADO, m.k(1));
                    g.idle();
                    g.idle();
                    m.ajuda(AjSair, m.k(0), m.k(0));
                    fim = true;
                    break;
                default:
                    // grupo 1 já tratado; não deveria chegar aqui
                    b.insts.resize(ninsts);
                    b.trechos.resize(ntrechos);
                    b.bytes = nbytes;
                    b.instrucoes--;
                    g.falhou = true;
                    break;
            }
        }
        if (g.falhou) {  // a instrução saiu da memória direta: o bloco acaba antes dela
            if (b.insts.size() != ninsts) {
                b.insts.resize(ninsts);
                b.trechos.resize(ntrechos);
                b.bytes = nbytes;
                b.instrucoes--;
            }
            g.pc = pc_inst;
            break;
        }
        if (saida != 0xFFFFFFFFu) {
            m.sai(saida);
            return true;
        }
        if (fim) break;
        // escreveu numa página com código (talvez a próxima instrução deste bloco): sai e o executor retraduz
        m.fim_instrucao(proximo());
    }
    if (b.instrucoes == 0) return false;
    m.sai_k(g.pc_de(g.pc));
    return true;
}

}  // namespace rhemu::w65816
