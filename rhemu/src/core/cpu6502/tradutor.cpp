#include "tradutor.hpp"

namespace rhemu::cpu6502 {
using namespace rhemu::jit;

namespace {

// --- ajudas do modo decimal (só no 6502 NMOS; o 2A03 não tem). Resultado empacotado:
//     bits 0–7 = A, 8 = C, 9 = V, 10 = N, 11 = Z.
uint32_t aj_adc_bcd(Contexto*, uint32_t am, uint32_t c) {
    const uint32_t a = am & 0xFF, m = (am >> 8) & 0xFF, ci = c & 1;
    const uint32_t z = ((a + m + ci) & 0xFF) == 0;
    uint32_t baixo = (a & 0x0F) + (m & 0x0F) + ci, alto = (a & 0xF0) + (m & 0xF0);
    if (baixo >= 0x0A) {
        baixo += 0x06;
        alto += 0x10;
    }
    const uint32_t parcial = (alto | (baixo & 0x0F)) & 0xFF;
    const uint32_t n = parcial >> 7;
    const uint32_t v = (((a ^ parcial) & ~(a ^ m)) >> 7) & 1;
    if (alto >= 0xA0) alto += 0x60;
    const uint32_t carry = alto >= 0x100;
    const uint32_t res = (alto & 0xF0) | (baixo & 0x0F);
    return res | carry << 8 | v << 9 | n << 10 | z << 11;
}

uint32_t aj_sbc_bcd(Contexto*, uint32_t am, uint32_t c) {
    const uint32_t a = am & 0xFF, m = (am >> 8) & 0xFF, ci = c & 1;
    const uint32_t bin = (a - m - (ci ^ 1)) & 0x1FF;
    const uint32_t carry = (bin >> 8) ^ 1, n = (bin >> 7) & 1, z = (bin & 0xFF) == 0;
    const uint32_t v = (((a ^ m) & (a ^ bin)) >> 7) & 1;
    int32_t baixo = (int32_t)(a & 0x0F) - (int32_t)(m & 0x0F) - (int32_t)(ci ^ 1);
    int32_t alto = (int32_t)(a >> 4) - (int32_t)(m >> 4);
    if (baixo < 0) {
        baixo -= 6;
        alto -= 1;
    }
    if (alto < 0) alto -= 6;
    const uint32_t res = (((uint32_t)alto << 4) & 0xF0) | ((uint32_t)baixo & 0x0F);
    return res | carry << 8 | v << 9 | n << 10 | z << 11;
}

class Montagem {
public:
    Montagem(Bloco& b, bool bcd) : m(b), bcd_(bcd) {}
    Montador m;
    bool bcd_;

    uint32_t r(uint16_t x) { return m.ler(x); }
    void w(uint16_t x, uint32_t v) { m.esc(x, v); }
    void nz(uint32_t v8) { w(RN, v8); w(RZ, v8); }
    uint32_t e16(uint32_t v) { return m.ek(v, 0xFFFF); }
    uint32_t e8(uint32_t v) { return m.ek(v, 0xFF); }

    void empilhar(uint32_t v) {
        const uint32_t s = r(S);
        m.esc8(m.ouk(s, 0x100), v);
        w(S, e8(m.sub(s, m.k(1))));
    }
    uint32_t desempilhar() {
        const uint32_t s = e8(m.somak(r(S), 1));
        w(S, s);
        return m.ler8(m.ouk(s, 0x100));
    }
    uint32_t montar_p(bool b) {
        uint32_t p = m.k(0x20 | (b ? 0x10 : 0));
        p = m.ou(p, m.ek(r(RN), 0x80));
        p = m.ou(p, m.shlk(r(V), 6));
        p = m.ou(p, m.shlk(r(D), 3));
        p = m.ou(p, m.shlk(r(I), 2));
        p = m.ou(p, m.shlk(m.igual(e8(r(RZ)), m.k(0)), 1));
        return m.ou(p, r(C));
    }
    void aplicar_p(uint32_t p) {
        w(RN, m.ek(p, 0x80));
        w(V, m.ek(m.shrk(p, 6), 1));
        w(D, m.ek(m.shrk(p, 3), 1));
        w(I, m.ek(m.shrk(p, 2), 1));
        w(RZ, m.xouk(m.ek(p, 2), 2));
        w(C, m.ek(p, 1));
    }
    void adc(uint32_t val) {
        const uint32_t a = r(A), c = r(C);
        const uint32_t s = m.somaf(8, a, val, c);
        uint32_t ra = s, rc = m.carry(s), rv = m.overflow(s), rn = s, rz = s;
        if (bcd_) {
            const uint32_t d = r(D);
            const uint32_t pk = m.ajuda(AjAdcBcdIndice, m.ou(a, m.shlk(val, 8)), c);
            ra = m.sel(d, e8(pk), ra);
            rc = m.sel(d, m.ek(m.shrk(pk, 8), 1), rc);
            rv = m.sel(d, m.ek(m.shrk(pk, 9), 1), rv);
            rn = m.sel(d, m.ek(m.shrk(pk, 3), 0x80), rn);
            rz = m.sel(d, m.xouk(m.ek(m.shrk(pk, 11), 1), 1), rz);
        }
        w(A, ra);
        w(C, rc);
        w(V, rv);
        w(RN, rn);
        w(RZ, rz);
    }
    void sbc(uint32_t val) {
        const uint32_t a = r(A), c = r(C);
        const uint32_t s = m.subf(8, a, val, m.xouk(c, 1));
        uint32_t ra = s;
        if (bcd_) {
            const uint32_t pk = m.ajuda(AjSbcBcdIndice, m.ou(a, m.shlk(val, 8)), c);
            ra = m.sel(r(D), e8(pk), ra);
        }
        w(A, ra);
        w(C, m.carry(s));
        w(V, m.overflow(s));
        nz(s);
    }
    void cmp(uint32_t reg, uint32_t val) {
        const uint32_t s = m.subf(8, reg, val, m.k(0));
        w(C, m.carry(s));
        nz(s);
    }
    static constexpr uint16_t AjAdcBcdIndice = Tradutor::AjAdcBcd;
    static constexpr uint16_t AjSbcBcdIndice = Tradutor::AjSbcBcd;
};

}  // namespace

void Tradutor::instalar_ajudas(Contexto& ctx) {
    ctx.ajudas[AjAdcBcd] = aj_adc_bcd;
    ctx.ajudas[AjSbcBcd] = aj_sbc_bcd;
}

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    b = Bloco{};
    b.pc = pc0 & 0xFFFF;
    const uint32_t bits = mapa.bits_pagina, mask_pag = (1u << bits) - 1;

    // Lê um byte de código; anota o trecho. false = página de chip.
    auto byte = [&](uint32_t end, uint8_t& v) -> bool {
        end &= 0xFFFF;
        const uint32_t pg = end >> bits;
        const uint8_t* p = mapa.ler[pg];
        if (!p) return false;
        v = p[end & mask_pag];
        const uint32_t off = end & mask_pag;
        for (auto& t : b.trechos)
            if (t.pagina == pg) {
                if (off < t.ini) t.ini = off;
                if (off + 1 > t.fim) t.fim = off + 1;
                return true;
            }
        b.trechos.push_back(Trecho{pg, p, off, off + 1});
        return true;
    };

    Montagem g(b, bcd_);
    Montador& m = g.m;
    uint32_t pc = b.pc;
    bool fim = false;
    while (!fim && b.instrucoes < kMaxInstrucoes) {
        uint8_t op = 0, o1 = 0, o2 = 0;
        const auto copia_trechos = b.trechos;
        if (!byte(pc, op)) break;
        const InfoOpcode& in = kTabela.op[op];
        const int n = tamanho(in.modo);
        if ((n >= 2 && !byte(pc + 1, o1)) || (n >= 3 && !byte(pc + 2, o2))) {
            b.trechos = copia_trechos;  // instrução pela metade numa página de chip: fica para o próximo
            break;
        }
        b.instrucoes++;
        b.bytes += n;
        const uint32_t prox = (pc + n) & 0xFFFF;
        const uint32_t w16 = o1 | (o2 << 8);
        m.ciclos(in.ciclos);

        // Endereço efetivo (valor da IR) e penalidade de página.
        uint32_t ea = 0, base = 0;
        uint32_t cruzou = UINT32_MAX;  // valor da IR (0/1) quando o modo é indexado
        switch (in.modo) {
            case Modo::Imp: case Modo::Acc: case Modo::Rel: break;
            case Modo::Imm: break;
            case Modo::Zp: ea = m.k(o1); break;
            case Modo::Zpx: ea = g.e8(m.somak(g.r(X), o1)); break;
            case Modo::Zpy: ea = g.e8(m.somak(g.r(Y), o1)); break;
            case Modo::Abs: ea = m.k(w16); break;
            case Modo::Absx: case Modo::Absy: {
                const uint32_t soma = m.somak(g.r(in.modo == Modo::Absx ? X : Y), w16);
                ea = g.e16(soma);
                cruzou = m.dif(m.ek(m.xouk(soma, w16), 0xFF00), m.k(0));
                break;
            }
            case Modo::Indx: {
                const uint32_t z = g.e8(m.somak(g.r(X), o1));
                ea = m.ou(m.ler8(z), m.shlk(m.ler8(g.e8(m.somak(z, 1))), 8));
                break;
            }
            case Modo::Indy: {
                base = m.ou(m.ler8(m.k(o1)), m.shlk(m.ler8(m.k((o1 + 1) & 0xFF)), 8));
                const uint32_t soma = m.soma(base, g.r(Y));
                ea = g.e16(soma);
                cruzou = m.dif(m.ek(m.xou(soma, base), 0xFF00), m.k(0));
                break;
            }
            case Modo::Ind: {
                const uint32_t hi_end = (w16 & 0xFF00) | ((w16 + 1) & 0xFF);
                ea = m.ou(m.ler8(m.k(w16)), m.shlk(m.ler8(m.k(hi_end)), 8));
                break;
            }
        }
        if (in.pagina && cruzou != UINT32_MAX) m.ciclos_v(cruzou);
        auto ler_m = [&]() { return in.modo == Modo::Imm ? m.k(o1) : m.ler8(ea); };
        auto desvio = [&](uint32_t cond) {
            const uint32_t alvo = (prox + (int8_t)o1) & 0xFFFF;
            const bool cruza = ((alvo ^ prox) & 0xFF00) != 0;
            m.ciclos_v(cruza ? m.shlk(cond, 1) : cond);
            m.sai_se(cond, alvo);
        };
        auto rmw = [&](Mn mn) -> uint32_t {  // devolve o valor novo (já escrito)
            const bool acc = in.modo == Modo::Acc;
            const uint32_t v = acc ? g.r(A) : m.ler8(ea);
            uint32_t res = 0;
            switch (mn) {
                case Mn::Asl: case Mn::Slo: g.w(C, m.shrk(v, 7)); res = g.e8(m.shlk(v, 1)); break;
                case Mn::Lsr: case Mn::Sre: g.w(C, m.ek(v, 1)); res = m.shrk(v, 1); break;
                case Mn::Rol: case Mn::Rla: res = g.e8(m.ou(m.shlk(v, 1), g.r(C))); g.w(C, m.shrk(v, 7)); break;
                case Mn::Ror: case Mn::Rra: res = m.ou(m.shrk(v, 1), m.shlk(g.r(C), 7)); g.w(C, m.ek(v, 1)); break;
                case Mn::Inc: case Mn::Isc: res = g.e8(m.somak(v, 1)); break;
                default: res = g.e8(m.sub(v, m.k(1))); break;
            }
            if (acc) g.w(A, res); else m.esc8(ea, res);
            return res;
        };

        switch (in.mn) {
            case Mn::Trava: m.sai_k(pc); fim = true; break;
            case Mn::Lda: { uint32_t v = ler_m(); g.w(A, v); g.nz(v); break; }
            case Mn::Ldx: { uint32_t v = ler_m(); g.w(X, v); g.nz(v); break; }
            case Mn::Ldy: { uint32_t v = ler_m(); g.w(Y, v); g.nz(v); break; }
            case Mn::Lax: case Mn::Atx: { uint32_t v = ler_m(); g.w(A, v); g.w(X, v); g.nz(v); break; }
            case Mn::Sta: m.esc8(ea, g.r(A)); break;
            case Mn::Stx: m.esc8(ea, g.r(X)); break;
            case Mn::Sty: m.esc8(ea, g.r(Y)); break;
            case Mn::Sax: m.esc8(ea, m.e(g.r(A), g.r(X))); break;
            case Mn::Ora: { uint32_t v = m.ou(g.r(A), ler_m()); g.w(A, v); g.nz(v); break; }
            case Mn::And: { uint32_t v = m.e(g.r(A), ler_m()); g.w(A, v); g.nz(v); break; }
            case Mn::Eor: { uint32_t v = m.xou(g.r(A), ler_m()); g.w(A, v); g.nz(v); break; }
            case Mn::Adc: g.adc(ler_m()); break;
            case Mn::Sbc: g.sbc(ler_m()); break;
            case Mn::Cmp: g.cmp(g.r(A), ler_m()); break;
            case Mn::Cpx: g.cmp(g.r(X), ler_m()); break;
            case Mn::Cpy: g.cmp(g.r(Y), ler_m()); break;
            case Mn::Bit: {
                const uint32_t v = ler_m();
                g.w(RN, v);
                g.w(V, m.ek(m.shrk(v, 6), 1));
                g.w(RZ, m.e(g.r(A), v));
                break;
            }
            case Mn::Nop: if (in.modo != Modo::Imp && in.modo != Modo::Imm) (void)m.ler8(ea); break;
            case Mn::Asl: case Mn::Lsr: case Mn::Rol: case Mn::Ror: case Mn::Inc: case Mn::Dec:
                g.nz(rmw(in.mn));
                break;
            case Mn::Slo: { uint32_t v = m.ou(g.r(A), rmw(in.mn)); g.w(A, v); g.nz(v); break; }
            case Mn::Rla: { uint32_t v = m.e(g.r(A), rmw(in.mn)); g.w(A, v); g.nz(v); break; }
            case Mn::Sre: { uint32_t v = m.xou(g.r(A), rmw(in.mn)); g.w(A, v); g.nz(v); break; }
            case Mn::Rra: g.adc(rmw(in.mn)); break;
            case Mn::Dcp: g.cmp(g.r(A), rmw(in.mn)); break;
            case Mn::Isc: g.sbc(rmw(in.mn)); break;
            case Mn::Anc: {
                const uint32_t v = m.e(g.r(A), ler_m());
                g.w(A, v);
                g.nz(v);
                g.w(C, m.shrk(v, 7));
                break;
            }
            case Mn::Alr: {
                const uint32_t t = m.e(g.r(A), ler_m());
                g.w(C, m.ek(t, 1));
                const uint32_t v = m.shrk(t, 1);
                g.w(A, v);
                g.nz(v);
                break;
            }
            case Mn::Arr: {
                const uint32_t t = m.e(g.r(A), ler_m());
                const uint32_t v = m.ou(m.shrk(t, 1), m.shlk(g.r(C), 7));
                g.w(A, v);
                g.nz(v);
                g.w(C, m.ek(m.shrk(v, 6), 1));
                g.w(V, m.ek(m.xou(m.shrk(v, 6), m.shrk(v, 5)), 1));
                break;
            }
            case Mn::Axs: {
                const uint32_t s = m.subf(8, m.e(g.r(A), g.r(X)), ler_m(), m.k(0));
                g.w(C, m.carry(s));
                g.w(X, s);
                g.nz(s);
                break;
            }
            case Mn::Sya: case Mn::Sxa: {
                const uint32_t reg = g.r(in.mn == Mn::Sya ? Y : X);
                const uint32_t idx = g.r(in.mn == Mn::Sya ? X : Y);
                const uint32_t v = m.ek(reg, ((w16 >> 8) + 1) & 0xFF);
                const uint32_t soma = m.somak(idx, w16);
                const uint32_t cr = m.dif(m.ek(m.xouk(soma, w16), 0xFF00), m.k(0));
                const uint32_t alvo = m.sel(cr, m.ou(m.ek(soma, 0xFF), m.shlk(v, 8)), g.e16(soma));
                m.esc8(alvo, v);
                break;
            }
            case Mn::Inx: { uint32_t v = g.e8(m.somak(g.r(X), 1)); g.w(X, v); g.nz(v); break; }
            case Mn::Iny: { uint32_t v = g.e8(m.somak(g.r(Y), 1)); g.w(Y, v); g.nz(v); break; }
            case Mn::Dex: { uint32_t v = g.e8(m.sub(g.r(X), m.k(1))); g.w(X, v); g.nz(v); break; }
            case Mn::Dey: { uint32_t v = g.e8(m.sub(g.r(Y), m.k(1))); g.w(Y, v); g.nz(v); break; }
            case Mn::Tax: { uint32_t v = g.r(A); g.w(X, v); g.nz(v); break; }
            case Mn::Tay: { uint32_t v = g.r(A); g.w(Y, v); g.nz(v); break; }
            case Mn::Txa: { uint32_t v = g.r(X); g.w(A, v); g.nz(v); break; }
            case Mn::Tya: { uint32_t v = g.r(Y); g.w(A, v); g.nz(v); break; }
            case Mn::Tsx: { uint32_t v = g.r(S); g.w(X, v); g.nz(v); break; }
            case Mn::Txs: g.w(S, g.r(X)); break;
            case Mn::Clc: g.w(C, m.k(0)); break;
            case Mn::Sec: g.w(C, m.k(1)); break;
            case Mn::Cli: g.w(I, m.k(0)); break;
            case Mn::Sei: g.w(I, m.k(1)); break;
            case Mn::Cld: g.w(D, m.k(0)); break;
            case Mn::Sed: g.w(D, m.k(1)); break;
            case Mn::Clv: g.w(V, m.k(0)); break;
            case Mn::Bcc: desvio(m.xouk(g.r(C), 1)); break;
            case Mn::Bcs: desvio(g.r(C)); break;
            case Mn::Bne: desvio(m.dif(g.e8(g.r(RZ)), m.k(0))); break;
            case Mn::Beq: desvio(m.igual(g.e8(g.r(RZ)), m.k(0))); break;
            case Mn::Bpl: desvio(m.xouk(m.shrk(m.ek(g.r(RN), 0x80), 7), 1)); break;
            case Mn::Bmi: desvio(m.shrk(m.ek(g.r(RN), 0x80), 7)); break;
            case Mn::Bvc: desvio(m.xouk(g.r(V), 1)); break;
            case Mn::Bvs: desvio(g.r(V)); break;
            case Mn::Jmp:
                if (in.modo == Modo::Abs) m.sai_k(w16); else m.sai(ea);
                fim = true;
                break;
            case Mn::Jsr: {
                const uint32_t ret = (pc + 2) & 0xFFFF;
                g.empilhar(m.k(ret >> 8));
                g.empilhar(m.k(ret & 0xFF));
                m.sai_k(w16);
                b.retorno = (ret + 1) & 0xFFFF;
                fim = true;
                break;
            }
            case Mn::Rts: {
                const uint32_t lo = g.desempilhar();
                const uint32_t hi = g.desempilhar();
                m.sai(g.e16(m.somak(m.ou(lo, m.shlk(hi, 8)), 1)));
                fim = true;
                break;
            }
            case Mn::Rti: {
                g.aplicar_p(g.desempilhar());
                const uint32_t lo = g.desempilhar();
                const uint32_t hi = g.desempilhar();
                m.sai(m.ou(lo, m.shlk(hi, 8)));
                fim = true;
                break;
            }
            case Mn::Brk: {
                const uint32_t ret = (pc + 2) & 0xFFFF;
                g.empilhar(m.k(ret >> 8));
                g.empilhar(m.k(ret & 0xFF));
                g.empilhar(g.montar_p(true));
                g.w(I, m.k(1));
                b.retorno = ret;
                m.sai(m.ou(m.ler8(m.k(0xFFFE)), m.shlk(m.ler8(m.k(0xFFFF)), 8)));
                fim = true;
                break;
            }
            case Mn::Pha: g.empilhar(g.r(A)); break;
            case Mn::Php: g.empilhar(g.montar_p(true)); break;
            case Mn::Pla: { uint32_t v = g.desempilhar(); g.w(A, v); g.nz(v); break; }
            case Mn::Plp: g.aplicar_p(g.desempilhar()); break;
        }
        if (!fim) m.fim_instrucao(prox);  // escrita em página com código: retraduz (D-75)
        pc = prox;
    }
    if (b.instrucoes == 0) return false;
    if (!fim) m.sai_k(pc);
    return true;
}

}  // namespace rhemu::cpu6502
