#include "mos6502.h"

namespace rh::cpu {
using namespace rh::tr;

namespace {

enum class Modo : uint8_t { Nenhum, Imp, Acc, Imm, Zp, Zpx, Zpy, Abs, Absx, Absy, Indx, Indy, Ind, Rel };
enum class Mn : uint8_t {
    Inv, Adc, And, Asl, Bcc, Bcs, Beq, Bit, Bmi, Bne, Bpl, Brk, Bvc, Bvs, Clc, Cld, Cli, Clv, Cmp, Cpx,
    Cpy, Dec, Dex, Dey, Eor, Inc, Inx, Iny, Jmp, Jsr, Lda, Ldx, Ldy, Lsr, Nop, Ora, Pha, Php, Pla, Plp,
    Rol, Ror, Rti, Rts, Sbc, Sec, Sed, Sei, Sta, Stx, Sty, Tax, Tay, Tsx, Txa, Txs, Tya
};
struct Info {
    Mn mn = Mn::Inv;
    Modo modo = Modo::Nenhum;
    uint8_t ciclos = 0;
};

struct Tabela {
    Info t[256];
    void d(int op, Mn mn, Modo m, int c) { t[op] = Info{mn, m, (uint8_t)c}; }
    Tabela() {
        // Grupo cc=01 (ORA AND EOR ADC STA LDA CMP SBC): bbb = indx zp imm abs indy zpx absy absx.
        const Mn g1[8] = {Mn::Ora, Mn::And, Mn::Eor, Mn::Adc, Mn::Sta, Mn::Lda, Mn::Cmp, Mn::Sbc};
        const Modo m1[8] = {Modo::Indx, Modo::Zp, Modo::Imm, Modo::Abs, Modo::Indy, Modo::Zpx, Modo::Absy, Modo::Absx};
        const int c1[8] = {6, 3, 2, 4, 5, 4, 4, 4};
        for (int a = 0; a < 8; a++)
            for (int b = 0; b < 8; b++) {
                if (g1[a] == Mn::Sta && m1[b] == Modo::Imm) continue;
                int c = c1[b];
                if (g1[a] == Mn::Sta && (m1[b] == Modo::Indy || m1[b] == Modo::Absy || m1[b] == Modo::Absx)) c++;
                d((a << 5) | (b << 2) | 1, g1[a], m1[b], c);
            }
        // Deslocamentos e INC/DEC (RMW).
        const Mn rmw[6] = {Mn::Asl, Mn::Rol, Mn::Lsr, Mn::Ror, Mn::Dec, Mn::Inc};
        const int base[6] = {0x00, 0x20, 0x40, 0x60, 0xC0, 0xE0};
        for (int k = 0; k < 6; k++) {
            int o = base[k];
            if (k < 4) d(o | 0x0A, rmw[k], Modo::Acc, 2);
            d(o | 0x06, rmw[k], Modo::Zp, 5);
            d(o | 0x16, rmw[k], Modo::Zpx, 6);
            d(o | 0x0E, rmw[k], Modo::Abs, 6);
            d(o | 0x1E, rmw[k], Modo::Absx, 7);
        }
        d(0x90, Mn::Bcc, Modo::Rel, 2); d(0xB0, Mn::Bcs, Modo::Rel, 2); d(0xF0, Mn::Beq, Modo::Rel, 2);
        d(0x30, Mn::Bmi, Modo::Rel, 2); d(0xD0, Mn::Bne, Modo::Rel, 2); d(0x10, Mn::Bpl, Modo::Rel, 2);
        d(0x50, Mn::Bvc, Modo::Rel, 2); d(0x70, Mn::Bvs, Modo::Rel, 2);
        d(0x24, Mn::Bit, Modo::Zp, 3); d(0x2C, Mn::Bit, Modo::Abs, 4);
        d(0x00, Mn::Brk, Modo::Imp, 7);
        d(0x18, Mn::Clc, Modo::Imp, 2); d(0xD8, Mn::Cld, Modo::Imp, 2); d(0x58, Mn::Cli, Modo::Imp, 2);
        d(0xB8, Mn::Clv, Modo::Imp, 2);
        d(0xE0, Mn::Cpx, Modo::Imm, 2); d(0xE4, Mn::Cpx, Modo::Zp, 3); d(0xEC, Mn::Cpx, Modo::Abs, 4);
        d(0xC0, Mn::Cpy, Modo::Imm, 2); d(0xC4, Mn::Cpy, Modo::Zp, 3); d(0xCC, Mn::Cpy, Modo::Abs, 4);
        d(0xCA, Mn::Dex, Modo::Imp, 2); d(0x88, Mn::Dey, Modo::Imp, 2);
        d(0xE8, Mn::Inx, Modo::Imp, 2); d(0xC8, Mn::Iny, Modo::Imp, 2);
        d(0x4C, Mn::Jmp, Modo::Abs, 3); d(0x6C, Mn::Jmp, Modo::Ind, 5);
        d(0x20, Mn::Jsr, Modo::Abs, 6);
        d(0xA2, Mn::Ldx, Modo::Imm, 2); d(0xA6, Mn::Ldx, Modo::Zp, 3); d(0xB6, Mn::Ldx, Modo::Zpy, 4);
        d(0xAE, Mn::Ldx, Modo::Abs, 4); d(0xBE, Mn::Ldx, Modo::Absy, 4);
        d(0xA0, Mn::Ldy, Modo::Imm, 2); d(0xA4, Mn::Ldy, Modo::Zp, 3); d(0xB4, Mn::Ldy, Modo::Zpx, 4);
        d(0xAC, Mn::Ldy, Modo::Abs, 4); d(0xBC, Mn::Ldy, Modo::Absx, 4);
        d(0xEA, Mn::Nop, Modo::Imp, 2);
        d(0x48, Mn::Pha, Modo::Imp, 3); d(0x08, Mn::Php, Modo::Imp, 3);
        d(0x68, Mn::Pla, Modo::Imp, 4); d(0x28, Mn::Plp, Modo::Imp, 4);
        d(0x40, Mn::Rti, Modo::Imp, 6); d(0x60, Mn::Rts, Modo::Imp, 6);
        d(0x38, Mn::Sec, Modo::Imp, 2); d(0xF8, Mn::Sed, Modo::Imp, 2); d(0x78, Mn::Sei, Modo::Imp, 2);
        d(0x86, Mn::Stx, Modo::Zp, 3); d(0x96, Mn::Stx, Modo::Zpy, 4); d(0x8E, Mn::Stx, Modo::Abs, 4);
        d(0x84, Mn::Sty, Modo::Zp, 3); d(0x94, Mn::Sty, Modo::Zpx, 4); d(0x8C, Mn::Sty, Modo::Abs, 4);
        d(0xAA, Mn::Tax, Modo::Imp, 2); d(0xA8, Mn::Tay, Modo::Imp, 2); d(0xBA, Mn::Tsx, Modo::Imp, 2);
        d(0x8A, Mn::Txa, Modo::Imp, 2); d(0x9A, Mn::Txs, Modo::Imp, 2); d(0x98, Mn::Tya, Modo::Imp, 2);
    }
};
const Tabela kTabela;

int tamanho(Modo m) {
    switch (m) {
        case Modo::Imp: case Modo::Acc: return 1;
        case Modo::Abs: case Modo::Absx: case Modo::Absy: case Modo::Ind: return 3;
        case Modo::Nenhum: return 1;
        default: return 2;
    }
}

// --- ajudas (contas raras ficam em C++) ---
uint32_t aj_adc(Contexto*, uint32_t am, uint32_t cd) {
    const int A = am & 0xFF, B = (am >> 8) & 0xFF, Cin = cd & 1, Dm = (cd >> 1) & 1;
    const int bin = A + B + Cin;
    uint32_t res, c, v, n;
    const uint32_t z = (bin & 0xFF) == 0;
    if (!Dm) {
        res = bin & 0xFF;
        c = bin >> 8;
        v = ((A ^ res) & (B ^ res) & 0x80) != 0;
        n = res >> 7;
    } else {  // NMOS (6502.org, "Decimal Mode", apêndice A)
        int al = (A & 0x0F) + (B & 0x0F) + Cin;
        if (al >= 0x0A) al = ((al + 0x06) & 0x0F) + 0x10;
        int s = (A & 0xF0) + (B & 0xF0) + al;
        const int ss = (int)(int8_t)(A & 0xF0) + (int)(int8_t)(B & 0xF0) + al;
        n = (ss & 0x80) != 0;
        v = ss < -128 || ss > 127;
        if (s >= 0xA0) s += 0x60;
        res = s & 0xFF;
        c = s >= 0x100;
    }
    return res | c << 8 | v << 9 | n << 10 | z << 11;
}

uint32_t aj_sbc(Contexto*, uint32_t am, uint32_t cd) {
    const int A = am & 0xFF, B = (am >> 8) & 0xFF, Cin = cd & 1, Dm = (cd >> 1) & 1;
    const int bin = A - B - (1 - Cin);
    uint32_t res = bin & 0xFF;
    const uint32_t c = bin >= 0, v = ((A ^ B) & (A ^ (int)res) & 0x80) != 0, n = res >> 7, z = res == 0;
    if (Dm) {
        int al = (A & 0x0F) - (B & 0x0F) + Cin - 1;
        if (al < 0) al = ((al - 0x06) & 0x0F) - 0x10;
        int s = (A & 0xF0) - (B & 0xF0) + al;
        if (s < 0) s -= 0x60;
        res = s & 0xFF;
    }
    return res | c << 8 | v << 9 | n << 10 | z << 11;
}

uint32_t aj_ilegal(Contexto*, uint32_t pc, uint32_t) { return pc; }  // trava no lugar (como o KIL)

// Montagem de um bloco.
class T {
public:
    T(Bloco& b, bool bcd) : m(b), bcd_(bcd) {}
    Montador m;
    bool bcd_;
    uint32_t ciclos_k = 0;
    uint32_t extra = UINT32_MAX;  // ciclos dinâmicos (valor da IR) ou nenhum

    uint32_t r(uint16_t x) { return m.ler(x); }
    void w(uint16_t x, uint32_t v) { m.esc(x, v); }
    void nz(uint32_t v8) {
        w(Mos6502::Z, m.igual(v8, m.k(0)));
        w(Mos6502::N, m.shrk(v8, 7));
    }
    void mais_ciclos(uint32_t v) { extra = extra == UINT32_MAX ? v : m.soma(extra, v); }
    uint32_t ciclos_atuais(uint32_t adicional_k = 0) {
        uint32_t c = m.somak(r(Mos6502::CICLOS), ciclos_k + adicional_k);
        return extra == UINT32_MAX ? c : m.soma(c, extra);
    }
    uint32_t ler16_zp(uint32_t zp_val) {  // ponteiro na página zero (volta em $FF)
        uint32_t lo = m.ler8(zp_val);
        uint32_t hi = m.ler8(m.ek(m.somak(zp_val, 1), 0xFF));
        return m.ou(lo, m.shlk(hi, 8));
    }
    void empilhar(uint32_t v) {
        uint32_t s = r(Mos6502::S);
        m.esc8(m.ou(m.k(0x100), s), v);
        w(Mos6502::S, m.ek(m.sub(s, m.k(1)), 0xFF));
    }
    uint32_t desempilhar() {
        uint32_t s = m.ek(m.somak(r(Mos6502::S), 1), 0xFF);
        w(Mos6502::S, s);
        return m.ler8(m.ou(m.k(0x100), s));
    }
    uint32_t montar_p(bool b) {
        uint32_t p = m.k(0x20 | (b ? 0x10 : 0));
        const uint16_t regs[6] = {Mos6502::N, Mos6502::V, Mos6502::D, Mos6502::I, Mos6502::Z, Mos6502::C};
        const uint32_t bits[6] = {7, 6, 3, 2, 1, 0};
        for (int i = 0; i < 6; i++) p = m.ou(p, m.shlk(r(regs[i]), bits[i]));
        return p;
    }
    void aplicar_p(uint32_t p) {
        w(Mos6502::N, m.ek(m.shrk(p, 7), 1));
        w(Mos6502::V, m.ek(m.shrk(p, 6), 1));
        w(Mos6502::D, m.ek(m.shrk(p, 3), 1));
        w(Mos6502::I, m.ek(m.shrk(p, 2), 1));
        w(Mos6502::Z, m.ek(m.shrk(p, 1), 1));
        w(Mos6502::C, m.ek(p, 1));
    }
    void adc_sbc(uint32_t val, bool sub) {
        uint32_t a = r(Mos6502::A);
        if (bcd_) {
            uint32_t res = m.ajuda(sub ? Mos6502::AjSbc : Mos6502::AjAdc, m.ou(a, m.shlk(val, 8)),
                                   m.ou(r(Mos6502::C), m.shlk(r(Mos6502::D), 1)));
            w(Mos6502::A, m.ek(res, 0xFF));
            w(Mos6502::C, m.ek(m.shrk(res, 8), 1));
            w(Mos6502::V, m.ek(m.shrk(res, 9), 1));
            w(Mos6502::N, m.ek(m.shrk(res, 10), 1));
            w(Mos6502::Z, m.ek(m.shrk(res, 11), 1));
            return;
        }
        if (sub) val = m.xou(val, m.k(0xFF));
        uint32_t t = m.soma(m.soma(a, val), r(Mos6502::C));
        uint32_t res = m.ek(t, 0xFF);
        w(Mos6502::C, m.shrk(t, 8));
        w(Mos6502::V, m.ek(m.shrk(m.e(m.xou(a, res), m.xou(val, res)), 7), 1));
        w(Mos6502::A, res);
        nz(res);
    }
    void comparar(uint16_t reg, uint32_t val) {
        uint32_t x = r(reg);
        w(Mos6502::C, m.xou(m.menor_u(x, val), m.k(1)));
        w(Mos6502::Z, m.igual(x, val));
        w(Mos6502::N, m.shrk(m.ek(m.sub(x, val), 0xFF), 7));
    }
};

}  // namespace

void Mos6502::ler_codigo(uint32_t e, uint32_t n, uint8_t* dst) {
    for (uint32_t i = 0; i < n; i++) dst[i] = espiar(e + i);
}

void Mos6502::instalar_ajudas(Contexto& ctx) {
    ctx.ajudas[AjAdc] = aj_adc;
    ctx.ajudas[AjSbc] = aj_sbc;
    if (!ctx.ajudas[AjIlegal]) ctx.ajudas[AjIlegal] = aj_ilegal;
}

bool Mos6502::traduzir(uint32_t pc0, Bloco& b) {
    b.pc = pc0 & 0xFFFF;
    b.insts.clear();
    T t(b, var_ == Variante::NMOS);
    Montador& m = t.m;
    uint32_t pc = b.pc;
    bool fim = false;
    uint32_t proximo = 0;  // valor da IR com o próximo PC (quando o bloco termina num desvio)
    bool ciclos_gravados = false;

    for (uint32_t n = 0; n < kMaxInstrucoesPorBloco && !fim; n++) {
        const uint8_t op = espiar(pc);
        const Info in = kTabela.t[op];
        const uint32_t b1 = espiar(pc + 1), b2 = espiar(pc + 2);
        const uint32_t abs = b1 | (b2 << 8);
        const uint32_t seguinte = (pc + (uint32_t)tamanho(in.modo)) & 0xFFFF;

        if (in.mn == Mn::Inv) {
            m.esc(CICLOS, t.ciclos_atuais());
            ciclos_gravados = true;
            proximo = m.ajuda(AjIlegal, m.k(pc), m.k(op));
            pc = seguinte;
            fim = true;
            break;
        }
        t.ciclos_k += in.ciclos;

        // Endereço efetivo (ou valor imediato).
        const bool so_leitura = in.mn != Mn::Sta && in.mn != Mn::Stx && in.mn != Mn::Sty && in.mn != Mn::Asl &&
                                in.mn != Mn::Lsr && in.mn != Mn::Rol && in.mn != Mn::Ror && in.mn != Mn::Inc &&
                                in.mn != Mn::Dec;
        auto cruzou = [&](uint32_t base, uint32_t efetivo) {
            if (so_leitura) t.mais_ciclos(m.ek(m.shrk(m.xou(base, efetivo), 8), 1));
        };
        uint32_t end = 0;
        switch (in.modo) {
            case Modo::Zp: end = m.k(b1); break;
            case Modo::Zpx: end = m.ek(m.somak(t.r(X), b1), 0xFF); break;
            case Modo::Zpy: end = m.ek(m.somak(t.r(Y), b1), 0xFF); break;
            case Modo::Abs: end = m.k(abs); break;
            case Modo::Absx: case Modo::Absy: {
                uint32_t base = m.k(abs);
                end = m.ek(m.soma(base, t.r(in.modo == Modo::Absx ? X : Y)), 0xFFFF);
                cruzou(base, end);
                break;
            }
            case Modo::Indx: end = t.ler16_zp(m.ek(m.somak(t.r(X), b1), 0xFF)); break;
            case Modo::Indy: {
                uint32_t base = t.ler16_zp(m.k(b1));
                end = m.ek(m.soma(base, t.r(Y)), 0xFFFF);
                cruzou(base, end);
                break;
            }
            case Modo::Ind: {
                uint32_t lo = m.ler8(m.k(abs));
                uint32_t hi = m.ler8(m.k((abs & 0xFF00) | ((abs + 1) & 0xFF)));  // erro do NMOS na virada de página
                end = m.ou(lo, m.shlk(hi, 8));
                break;
            }
            default: break;
        }
        auto operando = [&]() { return in.modo == Modo::Imm ? m.k(b1) : m.ler8(end); };
        auto rmw = [&](auto conta) {
            if (in.modo == Modo::Acc) {
                uint32_t v = conta(t.r(A));
                t.w(A, v);
                t.nz(v);
            } else {
                uint32_t velho = m.ler8(end);
                uint32_t v = conta(velho);
                m.esc8(end, velho);  // o 6502 escreve o valor velho antes (importa para E/S)
                m.esc8(end, v);
                t.nz(v);
            }
        };
        auto desvio = [&](uint32_t cond) {
            const uint32_t alvo = (seguinte + (uint32_t)(int32_t)(int8_t)b1) & 0xFFFF;
            const uint32_t extra = 1 + (((alvo ^ seguinte) & 0xFF00) ? 1 : 0);
            uint32_t c_nao = t.ciclos_atuais(), c_sim = m.somak(c_nao, extra);
            m.esc(CICLOS, m.sel(cond, c_sim, c_nao));
            ciclos_gravados = true;
            proximo = m.sel(cond, m.k(alvo), m.k(seguinte));
            fim = true;
        };

        switch (in.mn) {
            case Mn::Lda: { uint32_t v = operando(); t.w(A, v); t.nz(v); break; }
            case Mn::Ldx: { uint32_t v = operando(); t.w(X, v); t.nz(v); break; }
            case Mn::Ldy: { uint32_t v = operando(); t.w(Y, v); t.nz(v); break; }
            case Mn::Sta: m.esc8(end, t.r(A)); break;
            case Mn::Stx: m.esc8(end, t.r(X)); break;
            case Mn::Sty: m.esc8(end, t.r(Y)); break;
            case Mn::Adc: t.adc_sbc(operando(), false); break;
            case Mn::Sbc: t.adc_sbc(operando(), true); break;
            case Mn::And: { uint32_t v = m.e(t.r(A), operando()); t.w(A, v); t.nz(v); break; }
            case Mn::Ora: { uint32_t v = m.ou(t.r(A), operando()); t.w(A, v); t.nz(v); break; }
            case Mn::Eor: { uint32_t v = m.xou(t.r(A), operando()); t.w(A, v); t.nz(v); break; }
            case Mn::Cmp: t.comparar(A, operando()); break;
            case Mn::Cpx: t.comparar(X, operando()); break;
            case Mn::Cpy: t.comparar(Y, operando()); break;
            case Mn::Bit: {
                uint32_t v = operando();
                t.w(Z, m.igual(m.e(t.r(A), v), m.k(0)));
                t.w(N, m.shrk(v, 7));
                t.w(V, m.ek(m.shrk(v, 6), 1));
                break;
            }
            case Mn::Asl: rmw([&](uint32_t v) { t.w(C, m.shrk(v, 7)); return m.ek(m.shlk(v, 1), 0xFF); }); break;
            case Mn::Lsr: rmw([&](uint32_t v) { t.w(C, m.ek(v, 1)); return m.shrk(v, 1); }); break;
            case Mn::Rol: rmw([&](uint32_t v) {
                uint32_t c = t.r(C);
                t.w(C, m.shrk(v, 7));
                return m.ek(m.ou(m.shlk(v, 1), c), 0xFF);
            }); break;
            case Mn::Ror: rmw([&](uint32_t v) {
                uint32_t c = t.r(C);
                t.w(C, m.ek(v, 1));
                return m.ou(m.shrk(v, 1), m.shlk(c, 7));
            }); break;
            case Mn::Inc: rmw([&](uint32_t v) { return m.ek(m.somak(v, 1), 0xFF); }); break;
            case Mn::Dec: rmw([&](uint32_t v) { return m.ek(m.sub(v, m.k(1)), 0xFF); }); break;
            case Mn::Inx: { uint32_t v = m.ek(m.somak(t.r(X), 1), 0xFF); t.w(X, v); t.nz(v); break; }
            case Mn::Iny: { uint32_t v = m.ek(m.somak(t.r(Y), 1), 0xFF); t.w(Y, v); t.nz(v); break; }
            case Mn::Dex: { uint32_t v = m.ek(m.sub(t.r(X), m.k(1)), 0xFF); t.w(X, v); t.nz(v); break; }
            case Mn::Dey: { uint32_t v = m.ek(m.sub(t.r(Y), m.k(1)), 0xFF); t.w(Y, v); t.nz(v); break; }
            case Mn::Tax: { uint32_t v = t.r(A); t.w(X, v); t.nz(v); break; }
            case Mn::Tay: { uint32_t v = t.r(A); t.w(Y, v); t.nz(v); break; }
            case Mn::Txa: { uint32_t v = t.r(X); t.w(A, v); t.nz(v); break; }
            case Mn::Tya: { uint32_t v = t.r(Y); t.w(A, v); t.nz(v); break; }
            case Mn::Tsx: { uint32_t v = t.r(S); t.w(X, v); t.nz(v); break; }
            case Mn::Txs: t.w(S, t.r(X)); break;
            case Mn::Clc: t.w(C, m.k(0)); break;
            case Mn::Sec: t.w(C, m.k(1)); break;
            case Mn::Cli: t.w(I, m.k(0)); break;
            case Mn::Sei: t.w(I, m.k(1)); break;
            case Mn::Cld: t.w(D, m.k(0)); break;
            case Mn::Sed: t.w(D, m.k(1)); break;
            case Mn::Clv: t.w(V, m.k(0)); break;
            case Mn::Nop: break;
            case Mn::Pha: t.empilhar(t.r(A)); break;
            case Mn::Php: t.empilhar(t.montar_p(true)); break;
            case Mn::Pla: { uint32_t v = t.desempilhar(); t.w(A, v); t.nz(v); break; }
            case Mn::Plp: t.aplicar_p(t.desempilhar()); break;
            case Mn::Bpl: desvio(m.igual(t.r(N), m.k(0))); break;
            case Mn::Bmi: desvio(t.r(N)); break;
            case Mn::Bvc: desvio(m.igual(t.r(V), m.k(0))); break;
            case Mn::Bvs: desvio(t.r(V)); break;
            case Mn::Bcc: desvio(m.igual(t.r(C), m.k(0))); break;
            case Mn::Bcs: desvio(t.r(C)); break;
            case Mn::Bne: desvio(m.igual(t.r(Z), m.k(0))); break;
            case Mn::Beq: desvio(t.r(Z)); break;
            case Mn::Jmp:
                proximo = in.modo == Modo::Abs ? m.k(abs) : end;
                fim = true;
                break;
            case Mn::Jsr: {
                const uint32_t ret = (pc + 2) & 0xFFFF;
                t.empilhar(m.k(ret >> 8));
                t.empilhar(m.k(ret & 0xFF));
                proximo = m.k(abs);
                fim = true;
                break;
            }
            case Mn::Rts: {
                uint32_t lo = t.desempilhar(), hi = t.desempilhar();
                proximo = m.ek(m.somak(m.ou(lo, m.shlk(hi, 8)), 1), 0xFFFF);
                fim = true;
                break;
            }
            case Mn::Rti: {
                t.aplicar_p(t.desempilhar());
                uint32_t lo = t.desempilhar(), hi = t.desempilhar();
                proximo = m.ou(lo, m.shlk(hi, 8));
                fim = true;
                break;
            }
            case Mn::Brk: {
                const uint32_t ret = (pc + 2) & 0xFFFF;
                t.empilhar(m.k(ret >> 8));
                t.empilhar(m.k(ret & 0xFF));
                t.empilhar(t.montar_p(true));
                t.w(I, m.k(1));
                proximo = m.ou(m.ler8(m.k(0xFFFE)), m.shlk(m.ler8(m.k(0xFFFF)), 8));
                fim = true;
                break;
            }
            case Mn::Inv: break;
        }
        pc = seguinte;
        if (fim) break;
    }
    if (!fim) proximo = m.k(pc);  // bloco cheio: continua no próximo
    if (!ciclos_gravados) m.esc(CICLOS, t.ciclos_atuais());
    m.sai(proximo);
    b.bytes = (pc - b.pc) & 0xFFFF;
    if (b.bytes == 0) b.bytes = 1;
    return true;
}

uint8_t Mos6502::montar_p(const Contexto& c, bool b) {
    return (uint8_t)(c.regs[N] << 7 | c.regs[V] << 6 | 0x20 | (b ? 0x10 : 0) | c.regs[D] << 3 | c.regs[I] << 2 |
                     c.regs[Z] << 1 | c.regs[C]);
}

void Mos6502::aplicar_p(Contexto& c, uint8_t p) {
    c.regs[N] = p >> 7 & 1;
    c.regs[V] = p >> 6 & 1;
    c.regs[D] = p >> 3 & 1;
    c.regs[I] = p >> 2 & 1;
    c.regs[Z] = p >> 1 & 1;
    c.regs[C] = p & 1;
}

uint32_t Mos6502::interromper(Contexto& c, uint32_t pc, bool nmi) {
    auto push = [&](uint32_t v) {
        c.esc8(c.usuario, 0x100 | c.regs[S], v & 0xFF);
        c.regs[S] = (c.regs[S] - 1) & 0xFF;
    };
    push(pc >> 8);
    push(pc);
    push(montar_p(c, false));
    c.regs[I] = 1;
    c.regs[CICLOS] += 7;
    const uint32_t v = nmi ? 0xFFFA : 0xFFFE;
    return c.ler8(c.usuario, v) | c.ler8(c.usuario, v + 1) << 8;
}

uint32_t Mos6502::reset(Contexto& c) {
    c.regs[S] = 0xFD;
    c.regs[I] = 1;
    return c.ler8(c.usuario, 0xFFFC) | c.ler8(c.usuario, 0xFFFD) << 8;
}

}  // namespace rh::cpu
