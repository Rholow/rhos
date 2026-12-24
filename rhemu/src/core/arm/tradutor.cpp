#include "tradutor.hpp"

namespace rhemu::arm {
using namespace rhemu::jit;

namespace {

constexpr uint32_t kNada = 0xFFFFFFFFu;

// Estado da tradução de uma instrução.
struct Gerar {
    Montador m;
    Variante var = Variante::V4T;
    bool t = false;       // Thumb
    uint32_t pc = 0;      // endereço da instrução
    uint32_t cv = kNada;  // condição (valor da IR) das escritas com Sel; kNada = incondicional
    uint32_t pc_saida = kNada;  // novo PC (valor da IR) quando a instrução escreve o r15
    bool saltou = false;        // o pc_saida é um desvio de verdade (paga a busca no destino)
    uint32_t buscas = 0;        // instruções cuja espera de busca ainda não foi somada
    bool fim = false;           // o bloco acaba depois desta instrução (saída para o próximo endereço)

    Bloco& bloco_ir;
    uint32_t prefixo_bl = 0;    // o LR deixado pela primeira metade do BL do Thumb, neste bloco

    explicit Gerar(Bloco& b) : m(b), bloco_ir(b) {}

    // Ciclos extras da instrução (condicionais quando a instrução é escrita com Sel).
    void cic(uint32_t n) {
        if (cv == kNada) m.ciclos(n);
        else m.ciclos_v(m.sel(cv, m.k(n), m.k(0)));
    }
    // Ciclo interno (deslocamento por registrador, multiplicação): com código no cartucho, a busca seguinte sai de
    // sequência, ou já está pronta no prefetch, como depois de um acesso à memória. Só nas instruções sem condição.
    void interno(uint32_t i) {
        if (var == Variante::V4T && regiao_rom(pc) && (t || (i >> 28) == 14)) m.ciclos_tab(EspRom16, m.k(0));
    }
    // A multiplicação dura de 1 a 4 ciclos, conforme os bytes com valor do segundo número (`fixo` = os outros).
    void cic_mul(uint32_t b, bool com_sinal, uint32_t fixo) {
        const uint32_t x = com_sinal ? m.xou(b, m.sark(b, 31)) : b;
        const uint32_t menos = m.soma(m.soma(m.menor_u(x, m.k(0x100)), m.menor_u(x, m.k(0x10000))), m.menor_u(x, m.k(0x1000000)));
        const uint32_t n = m.sub(m.k(4 + fixo), menos);
        m.ciclos_v(cv == kNada ? n : m.sel(cv, n, m.k(0)));
    }
    // Esperas da memória (S4b): a busca do código é somada junta, antes de cada acesso e de cada saída.
    void pagar_buscas() {
        if (buscas) m.ciclos_tab(t ? EspBusca16 : EspBusca32, m.k(pc), buscas);
        buscas = 0;
    }
    void espera_dado(uint32_t e, uint32_t larg) {
        if (var != Variante::V4T) return;  // só o GBA conta esperas
        pagar_buscas();
        const bool rom = regiao_rom(pc);
        m.ciclos_tab(larg == 32 ? (rom ? EspRom32 : EspDado32) : (rom ? EspRom16 : EspDado16), e);
    }
    void espera_bloco(uint32_t e, uint32_t n) {
        espera_dado(e, 32);
        if (var == Variante::V4T) m.ciclos_tab(EspSeq32, e, n - 1);
    }
    uint32_t le(uint32_t e, uint8_t larg) {
        espera_dado(e, larg);
        return m.emitir(Op::Ler, e, 0, 0, 0, larg);
    }
    void es(uint32_t e, uint32_t v, uint8_t larg) {
        espera_dado(e, larg);
        if (larg == 8) m.esc8(e, v);
        else if (larg == 16) m.esc16(e, v);
        else m.esc32(e, v);
    }
    uint32_t prox() const { return t ? (pc + 2) | 1u : pc + 4; }
    uint32_t R(uint32_t r) { return r == 15 ? m.k(pc + (t ? 4 : 8)) : m.ler((uint16_t)r); }
    uint32_t F(uint16_t f) { return m.ler(f); }
    // Escrita de registrador (com a condição, se houver). O r15 vira desvio.
    void W(uint32_t r, uint32_t v) {
        if (r == 15) {
            pc_saida = t ? m.ouk(v, 1) : m.ek(v, ~3u);
            saltou = true;
            cic(2);
            return;
        }
        if (cv != kNada) v = m.sel(cv, v, m.ler((uint16_t)r));
        m.esc((uint16_t)r, v);
    }
    void nz(uint32_t v) {
        W(FN, m.shrk(v, 31));
        W(FZ, m.igualk(v, 0));
    }
    uint32_t cond(uint32_t c) {
        auto n = [&] { return F(FN); };
        auto z = [&] { return F(FZ); };
        auto cc = [&] { return F(FC); };
        auto v = [&] { return F(FV); };
        auto inv = [&](uint32_t x) { return m.xouk(x, 1); };
        switch (c & 15) {
            case 0: return z();
            case 1: return inv(z());
            case 2: return cc();
            case 3: return inv(cc());
            case 4: return n();
            case 5: return inv(n());
            case 6: return v();
            case 7: return inv(v());
            case 8: return m.e(cc(), inv(z()));
            case 9: return m.ou(inv(cc()), z());
            case 10: return inv(m.xou(n(), v()));
            case 11: return m.xou(n(), v());
            case 12: return m.e(inv(z()), inv(m.xou(n(), v())));
            case 13: return m.ou(z(), m.xou(n(), v()));
            case 14: return m.k(1);
            default: return m.k(0);
        }
    }
    // Deslocamento por imediato; carry = valor do carry do deslocador.
    uint32_t desl_imm(uint32_t tipo, uint32_t v, uint32_t n, uint32_t& carry) {
        switch (tipo) {
            case 0:
                if (n == 0) { carry = F(FC); return v; }
                carry = m.ek(m.shrk(v, 32 - n), 1);
                return m.shlk(v, n);
            case 1:
                if (n == 0) { carry = m.shrk(v, 31); return m.k(0); }
                carry = m.ek(m.shrk(v, n - 1), 1);
                return m.shrk(v, n);
            case 2:
                if (n == 0) { carry = m.shrk(v, 31); return m.sark(v, 31); }
                carry = m.ek(m.shrk(v, n - 1), 1);
                return m.sark(v, n);
            default:
                if (n == 0) {
                    carry = m.ek(v, 1);
                    return m.ou(m.shlk(F(FC), 31), m.shrk(v, 1));
                }
                carry = m.ek(m.shrk(v, n - 1), 1);
                return m.ror(v, m.k(n));
        }
    }
    // Deslocamento pelo byte de baixo de um registrador (s já com & 0xFF).
    uint32_t desl_reg(uint32_t tipo, uint32_t v, uint32_t s, uint32_t& carry) {
        const uint32_t zero = m.igualk(s, 0), menor = m.menor_u(s, m.k(32)), e32 = m.igualk(s, 32);
        const uint32_t c0 = F(FC), k0 = m.k(0);
        switch (tipo) {
            case 0: {
                const uint32_t cm = m.ek(m.shr(v, m.sub(m.k(32), s)), 1);
                carry = m.sel(zero, c0, m.sel(menor, cm, m.sel(e32, m.ek(v, 1), k0)));
                return m.sel(menor, m.shl(v, s), k0);
            }
            case 1: {
                const uint32_t cm = m.ek(m.shr(v, m.subk(s, 1)), 1);
                carry = m.sel(zero, c0, m.sel(menor, cm, m.sel(e32, m.shrk(v, 31), k0)));
                return m.sel(menor, m.shr(v, s), k0);
            }
            case 2: {
                const uint32_t cm = m.ek(m.shr(v, m.subk(s, 1)), 1);
                carry = m.sel(zero, c0, m.sel(menor, cm, m.shrk(v, 31)));
                return m.sel(menor, m.sar(v, s), m.sark(v, 31));
            }
            default: {
                const uint32_t r = m.ror(v, s);
                carry = m.sel(zero, c0, m.shrk(r, 31));
                return r;
            }
        }
    }
    // Contas com flags. `cin` = valor da IR (0/1).
    uint32_t soma(uint32_t a, uint32_t x, uint32_t cin, bool s) {
        const uint32_t r = m.somaf(32, a, x, cin);
        if (s) {
            nz(r);
            W(FC, m.carry(r));
            W(FV, m.overflow(r));
        }
        return r;
    }
    uint32_t subtrai(uint32_t a, uint32_t x, uint32_t emprestimo, bool s) {  // a - x - emprestimo
        const uint32_t r = m.subf(32, a, x, emprestimo);
        if (s) {
            nz(r);
            W(FC, m.carry(r));
            W(FV, m.overflow(r));
        }
        return r;
    }
    uint32_t nao_c() { return m.xouk(F(FC), 1); }
    // O bit 0 do endereço diz o estado: BX, e as cargas no r15 do ARMv5 em diante.
    void trocar(uint32_t x) {
        const uint32_t tb = m.ek(x, 1);
        m.esc(CTRL, m.ou(m.ek(m.ler(CTRL), ~(uint32_t)T_BIT), m.shlk(tb, 5)));
        cic(2);
        saltou = true;
        pc_saida = m.sel(tb, m.ouk(x, 1), m.ek(x, ~3u));
    }
    void trocar_k(uint32_t alvo, bool para_t) {
        const uint32_t c = m.ler(CTRL);
        m.esc(CTRL, para_t ? m.ouk(c, T_BIT) : m.ek(c, ~(uint32_t)T_BIT));
        cic(2);
        saltou = true;
        pc_saida = m.k(para_t ? alvo | 1 : alvo & ~3u);
    }
    void Wcarga(uint32_t r, uint32_t v) {
        if (r == 15 && var != Variante::V4T) trocar(v);
        else W(r, v);
    }
    // Memória. O ARM7 gira o dado desalinhado, o ARMv5 só gira a palavra e o ARMv6 lê de onde for.
    bool v6() const { return var == Variante::V6K; }
    uint32_t ld32(uint32_t e) { if (v6()) return le(e, 32); return m.ror(le(m.ek(e, ~3u), 32), m.shlk(m.ek(e, 3), 3)); }
    uint32_t ldh(uint32_t e) { if (var != Variante::V4T) return le(v6() ? e : m.ek(e, ~1u), 16); return m.ror(le(m.ek(e, ~1u), 16), m.shlk(m.ek(e, 1), 3)); }
    uint32_t ldsh(uint32_t e) {
        if (var != Variante::V4T) return m.ext16(le(v6() ? e : m.ek(e, ~1u), 16));
        const uint32_t h = le(m.ek(e, ~1u), 16);
        return m.sel(m.ek(e, 1), m.ext8(m.shrk(h, 8)), m.ext16(h));
    }
    uint32_t ldsb(uint32_t e) { return m.ext8(le(e, 8)); }
    void st32(uint32_t e, uint32_t v) { es(v6() ? e : m.ek(e, ~3u), v, 32); }
    void st16(uint32_t e, uint32_t v) { es(v6() ? e : m.ek(e, ~1u), m.ek(v, 0xFFFF), 16); }
    void st8(uint32_t e, uint32_t v) { es(e, m.ek(v, 0xFF), 8); }
    void excecao(uint32_t tipo) {
        cic(2);
        saltou = true;
        pc_saida = m.ajuda(AjExcecao, m.k(tipo), m.k(pc + (t ? 2 : 4)));
    }

    void dados(uint32_t i);
    void simples(uint32_t i);
    void meia(uint32_t i);
    void bloco(uint32_t i);
    void arm(uint32_t i, ClasseArm cl);
    void thumb(uint32_t i, ClasseThumb cl);
    void nova(uint32_t i, Nova n);
    void vfp_conta(uint32_t i);
    void nova_thumb(uint32_t i, NovaT n);
    void flags_de(uint32_t v) {  // N, Z, C e V dos 4 bits de cima
        m.esc(FN, m.shrk(v, 31)), m.esc(FZ, m.ek(m.shrk(v, 30), 1)), m.esc(FC, m.ek(m.shrk(v, 29), 1)), m.esc(FV, m.ek(m.shrk(v, 28), 1));
    }
};

void Gerar::dados(uint32_t i) {
    const uint32_t op = (i >> 21) & 15, rn = (i >> 16) & 15, rd = (i >> 12) & 15;
    const bool s = i & (1u << 20);
    uint32_t op2, carry, a;
    if (i & (1u << 25)) {
        const uint32_t rot = ((i >> 8) & 15) * 2;
        const uint32_t imm = rot ? ((i & 0xFF) >> rot) | ((i & 0xFF) << (32 - rot)) : (i & 0xFF);
        op2 = m.k(imm);
        carry = rot ? m.k(imm >> 31) : F(FC);
        a = R(rn);
    } else if (i & 0x10) {
        cic(1);
        interno(i);
        const uint32_t rm = i & 15, rs = (i >> 8) & 15;
        const uint32_t vm = rm == 15 ? m.k(pc + 12) : m.ler((uint16_t)rm);
        const uint32_t vs = rs == 15 ? m.k(pc + 12) : m.ler((uint16_t)rs);
        op2 = desl_reg((i >> 5) & 3, vm, m.ek(vs, 0xFF), carry);
        a = rn == 15 ? m.k(pc + 12) : m.ler((uint16_t)rn);
    } else {
        op2 = desl_imm((i >> 5) & 3, R(i & 15), (i >> 7) & 31, carry);
        a = R(rn);
    }
    const bool compara = op >= 8 && op <= 11;
    const bool fs = s && (rd != 15 || compara);  // com rd = 15 o S restaura o CPSR (menos TST..CMN)
    auto logico = [&](uint32_t r) {
        if (fs) {
            nz(r);
            W(FC, carry);
        }
        return r;
    };
    const uint32_t k0 = m.k(0);
    uint32_t v = 0;
    switch (op) {
        case 0: v = logico(m.e(a, op2)); break;
        case 1: v = logico(m.xou(a, op2)); break;
        case 2: v = subtrai(a, op2, k0, fs); break;
        case 3: v = subtrai(op2, a, k0, fs); break;
        case 4: v = soma(a, op2, k0, fs); break;
        case 5: v = soma(a, op2, F(FC), fs); break;
        case 6: v = subtrai(a, op2, nao_c(), fs); break;
        case 7: v = subtrai(op2, a, nao_c(), fs); break;
        case 8: logico(m.e(a, op2)); break;
        case 9: logico(m.xou(a, op2)); break;
        case 10: subtrai(a, op2, k0, fs); break;
        case 11: soma(a, op2, k0, fs); break;
        case 12: v = logico(m.ou(a, op2)); break;
        case 13: v = logico(op2); break;
        case 14: v = logico(m.e(a, m.nao(op2))); break;
        default: v = logico(m.nao(op2)); break;
    }
    if (compara) {
        if (rd == 15) {  // TST..CMN com rd = 15 (do ARMv2): CPSR = SPSR, sem esvaziar o pipeline
            const uint32_t tb = m.ajuda(AjRestaurar, k0, k0);
            pc_saida = m.ou(m.k(pc + 4), tb);
        }
        return;
    }
    if (rd == 15 && s) {
        const uint32_t tb = m.ajuda(AjRestaurar, k0, k0);
        cic(2);
        saltou = true;
        pc_saida = m.sel(tb, m.ouk(v, 1), m.ek(v, ~3u));
        return;
    }
    W(rd, v);
}

void Gerar::simples(uint32_t i) {
    const bool p = i & (1u << 24), u = i & (1u << 23), bb = i & (1u << 22), w = i & (1u << 21), l = i & (1u << 20);
    const uint32_t rn = (i >> 16) & 15, rd = (i >> 12) & 15;
    uint32_t off;
    if (i & (1u << 25)) {
        uint32_t carry;
        off = desl_imm((i >> 5) & 3, R(i & 15), (i >> 7) & 31, carry);
    } else {
        off = m.k(i & 0xFFF);
    }
    const uint32_t base = R(rn);
    const uint32_t novo = u ? m.soma(base, off) : m.sub(base, off);
    const uint32_t end = p ? novo : base;
    if (l) {
        cic(2);
        const uint32_t v = bb ? le(end, 8) : ld32(end);
        if (!p || w) W(rn, novo);
        Wcarga(rd, v);
    } else {
        cic(1);
        const uint32_t v = rd == 15 ? m.k(pc + 12) : m.ler((uint16_t)rd);
        if (bb) st8(end, v);
        else st32(end, v);
        if (!p || w) W(rn, novo);
    }
}

void Gerar::meia(uint32_t i) {
    const bool p = i & (1u << 24), u = i & (1u << 23), imm = i & (1u << 22), w = i & (1u << 21), l = i & (1u << 20);
    const uint32_t rn = (i >> 16) & 15, rd = (i >> 12) & 15, sh = (i >> 5) & 3;
    const uint32_t off = imm ? m.k(((i >> 4) & 0xF0) | (i & 15)) : R(i & 15);
    const uint32_t base = R(rn);
    const uint32_t novo = u ? m.soma(base, off) : m.sub(base, off);
    const uint32_t end = p ? novo : base;
    if (l) {
        cic(2);
        const uint32_t v = sh == 1 ? ldh(end) : sh == 2 ? ldsb(end) : ldsh(end);
        if (!p || w) W(rn, novo);
        W(rd, v);
    } else if (sh == 1) {
        cic(1);
        st16(end, rd == 15 ? m.k(pc + 12) : m.ler((uint16_t)rd));
        if (!p || w) W(rn, novo);
    }
}

void Gerar::bloco(uint32_t i) {
    const bool p = i & (1u << 24), u = i & (1u << 23), s = i & (1u << 22), w = i & (1u << 21), l = i & (1u << 20);
    const uint32_t rn = (i >> 16) & 15;
    uint32_t lista = i & 0xFFFF, n = 0;
    for (uint32_t r = 0; r < 16; r++) n += (lista >> r) & 1;
    uint32_t tam = n * 4;
    if (lista == 0) {
        lista = 1u << 15;
        n = 1;
        tam = 0x40;
    }
    const uint32_t base = R(rn);
    const uint32_t ini = u ? (p ? 4u : 0u) : (p ? 0u - tam : 4u - tam);
    const uint32_t alinhado = m.ek(base, ~3u);
    const uint32_t novo = u ? m.somak(base, tam) : m.subk(base, tam);
    const bool usuario = s && (!l || !(lista & 0x8000));
    // ARMv5: a lista vazia só anda a base; o STM guarda sempre a base de antes; no LDM a base nova vale quando ela é a única
    // da lista ou não é a última.
    const bool v5 = var == Variante::V5TE;
    if (v5 && !(i & 0xFFFF)) {
        cic(1);
        if (w) W(rn, novo);
        return;
    }
    const bool fica_nova = v5 && w && !usuario && (lista >> rn & 1) && (lista == 1u << rn || lista >> rn > 1);
    uint32_t off = ini;
    const uint32_t k0 = m.k(0);
    if (l) {
        cic(n + 1);
        espera_bloco(m.somak(alinhado, ini), n);
        if (w) W(rn, novo);
        for (uint32_t r = 0; r < 16; r++) {
            if (!((lista >> r) & 1)) continue;
            const uint32_t v = m.ler32(m.somak(alinhado, off));
            off += 4;
            if (r == 15 && !s && var != Variante::V4T) {
                trocar(v);
            } else if (r == 15) {
                cic(2);
                saltou = true;
                if (s) {
                    const uint32_t tb = m.ajuda(AjRestaurar, k0, k0);
                    pc_saida = m.sel(tb, m.ouk(v, 1), m.ek(v, ~3u));
                } else {
                    pc_saida = m.ek(v, ~3u);
                }
            } else if (usuario) {
                m.ajuda(AjEscUsr, m.k(r), v);
            } else if (!(r == rn && fica_nova)) {
                W(r, v);
            }
        }
    } else {
        cic(n);
        espera_bloco(m.somak(alinhado, ini), n);
        bool primeiro = true;
        for (uint32_t r = 0; r < 16; r++) {
            if (!((lista >> r) & 1)) continue;
            uint32_t v;
            if (r == 15) v = m.k(pc + 12);
            else if (r == rn && w && !primeiro && !v5) v = novo;
            else v = usuario ? m.ajuda(AjLerUsr, m.k(r), k0) : m.ler((uint16_t)r);
            m.esc32(m.somak(alinhado, off), v);
            off += 4;
            primeiro = false;
        }
        if (w) W(rn, novo);
    }
}

void Gerar::arm(uint32_t i, ClasseArm cl) {
    const uint32_t k0 = m.k(0);
    switch (cl) {
        case ClasseArm::Bx: {
            const uint32_t x = R(i & 15);
            const uint32_t tb = m.ek(x, 1);
            m.esc(CTRL, m.ou(m.ek(m.ler(CTRL), ~(uint32_t)T_BIT), m.shlk(tb, 5)));
            cic(2);
            saltou = true;
            pc_saida = m.sel(tb, m.ouk(x, 1), m.ek(x, ~3u));
            break;
        }
        case ClasseArm::Mul: {
            const uint32_t rd = (i >> 16) & 15, rn = (i >> 12) & 15, rs = (i >> 8) & 15, rm = i & 15;
            const uint32_t b = m.ler((uint16_t)rs);
            uint32_t v = m.mul(m.ler((uint16_t)rm), b);
            cic_mul(b, true, i >> 21 & 1);
            interno(i);
            if (i & (1u << 21)) v = m.soma(v, m.ler((uint16_t)rn));
            if (i & (1u << 20)) nz(v);
            W(rd, v);
            break;
        }
        case ClasseArm::MulLongo: {
            const uint32_t hi = (i >> 16) & 15, lo = (i >> 12) & 15, rs = (i >> 8) & 15, rm = i & 15;
            const uint32_t a = m.ler((uint16_t)rm), b = m.ler((uint16_t)rs);
            uint32_t vlo = m.mul(a, b);
            uint32_t vhi = m.emitir((i & (1u << 22)) ? Op::MulAltoS : Op::MulAltoU, a, b);
            cic_mul(b, i >> 22 & 1, 1 + (i >> 21 & 1));
            interno(i);
            if (i & (1u << 21)) {
                const uint32_t l2 = m.soma(vlo, m.ler((uint16_t)lo));
                const uint32_t vai = m.menor_u(l2, vlo);
                vhi = m.soma(m.soma(vhi, m.ler((uint16_t)hi)), vai);
                vlo = l2;
            }
            if (i & (1u << 20)) {
                W(FN, m.shrk(vhi, 31));
                W(FZ, m.igualk(m.ou(vhi, vlo), 0));
            }
            W(lo, vlo);
            W(hi, vhi);
            break;
        }
        case ClasseArm::Swp: {
            const uint32_t rn = (i >> 16) & 15, rd = (i >> 12) & 15, rm = i & 15;
            cic(3);
            const uint32_t e = m.ler((uint16_t)rn);
            if (i & (1u << 22)) {
                const uint32_t v = le(e, 8);
                st8(e, m.ler((uint16_t)rm));
                W(rd, v);
            } else {
                const uint32_t v = ld32(e);
                st32(e, m.ler((uint16_t)rm));
                W(rd, v);
            }
            break;
        }
        case ClasseArm::Meia: meia(i); break;
        case ClasseArm::Mrs: {
            uint32_t v;
            if (i & (1u << 22)) {
                v = m.ajuda(AjLerSpsr, k0, k0);
            } else {
                v = m.ek(m.ler(CTRL), 0x0FFFFFFFu);
                v = m.ou(v, m.shlk(F(FN), 31));
                v = m.ou(v, m.shlk(F(FZ), 30));
                v = m.ou(v, m.shlk(F(FC), 29));
                v = m.ou(v, m.shlk(F(FV), 28));
            }
            W((i >> 12) & 15, v);
            break;
        }
        case ClasseArm::Msr: {
            uint32_t v;
            if (i & (1u << 25)) {
                const uint32_t rot = ((i >> 8) & 15) * 2, imm = i & 0xFF;
                v = m.k(rot ? (imm >> rot) | (imm << (32 - rot)) : imm);
            } else {
                v = R(i & 15);
            }
            uint32_t mk = 0;
            if (i & (1u << 16)) mk |= 0x000000FFu;
            if (i & (1u << 17)) mk |= 0x0000FF00u;
            if (i & (1u << 18)) mk |= 0x00FF0000u;
            if (i & (1u << 19)) mk |= 0xFF000000u;
            if (i & (1u << 22)) {
                m.ajuda(AjEscSpsr, v, m.k(mk));
            } else if ((mk & 0x00FFFFFFu) == 0) {  // só as flags: direto na IR
                if (mk) {
                    W(FN, m.shrk(v, 31));
                    W(FZ, m.ek(m.shrk(v, 30), 1));
                    W(FC, m.ek(m.shrk(v, 29), 1));
                    W(FV, m.ek(m.shrk(v, 28), 1));
                    if (var != Variante::V4T) m.esc(CTRL, m.ou(m.ek(m.ler(CTRL), ~Q_BIT), m.ek(v, Q_BIT)));
                }
            } else {
                m.ajuda(AjEscCpsr, v, m.k(mk));
                fim = true;  // o modo pode ter mudado
            }
            break;
        }
        case ClasseArm::Dados: dados(i); break;
        case ClasseArm::Simples: simples(i); break;
        case ClasseArm::Bloco: bloco(i); break;
        case ClasseArm::Desvio: {
            const uint32_t off = (uint32_t)(((int32_t)(i << 8)) >> 6);
            if (i & (1u << 24)) W(14, m.k(pc + 4)), bloco_ir.retorno = pc + 4;
            cic(2);
            saltou = true;
            pc_saida = m.k((pc + 8 + off) & ~3u);
            break;
        }
        case ClasseArm::Swi: bloco_ir.retorno = pc + 4, excecao(ExcSwi); break;
        default: excecao(ExcUnd); break;
    }
}

void Gerar::thumb(uint32_t i, ClasseThumb cl) {
    auto L = [&](uint32_t r) { return m.ler((uint16_t)r); };
    const uint32_t k0 = m.k(0);
    switch (cl) {
        case ClasseThumb::Desloc: {
            uint32_t carry;
            const uint32_t v = desl_imm((i >> 11) & 3, L((i >> 3) & 7), (i >> 6) & 31, carry);
            W(i & 7, v);
            nz(v);
            W(FC, carry);
            break;
        }
        case ClasseThumb::SomaSub: {
            const uint32_t x = (i & 0x400) ? m.k((i >> 6) & 7) : L((i >> 6) & 7);
            const uint32_t a = L((i >> 3) & 7);
            W(i & 7, (i & 0x200) ? subtrai(a, x, k0, true) : soma(a, x, k0, true));
            break;
        }
        case ClasseThumb::Imediato: {
            const uint32_t rd = (i >> 8) & 7, x = m.k(i & 0xFF);
            switch ((i >> 11) & 3) {
                case 0: W(rd, x); nz(x); break;
                case 1: subtrai(L(rd), x, k0, true); break;
                case 2: W(rd, soma(L(rd), x, k0, true)); break;
                default: W(rd, subtrai(L(rd), x, k0, true)); break;
            }
            break;
        }
        case ClasseThumb::Alu: {
            const uint32_t rd = i & 7, op = (i >> 6) & 15;
            const uint32_t a = L(rd), x = L((i >> 3) & 7);
            uint32_t carry, v;
            switch (op) {
                case 0: v = m.e(a, x); W(rd, v); nz(v); break;
                case 1: v = m.xou(a, x); W(rd, v); nz(v); break;
                case 2: case 3: case 4: case 7: {
                    static const uint32_t tipo[] = {0, 0, 0, 1, 2, 0, 0, 3};
                    cic(1);
                    interno(i);
                    v = desl_reg(tipo[op], a, m.ek(x, 0xFF), carry);
                    W(rd, v);
                    nz(v);
                    W(FC, carry);
                    break;
                }
                case 5: W(rd, soma(a, x, F(FC), true)); break;
                case 6: W(rd, subtrai(a, x, nao_c(), true)); break;
                case 8: nz(m.e(a, x)); break;
                case 9: W(rd, subtrai(k0, x, k0, true)); break;
                case 10: subtrai(a, x, k0, true); break;
                case 11: soma(a, x, k0, true); break;
                case 12: v = m.ou(a, x); W(rd, v); nz(v); break;
                case 13: v = m.mul(a, x); cic_mul(a, true, 0); interno(i); W(rd, v); nz(v); break;
                case 14: v = m.e(a, m.nao(x)); W(rd, v); nz(v); break;
                default: v = m.nao(x); W(rd, v); nz(v); break;
            }
            break;
        }
        case ClasseThumb::Alto: {
            const uint32_t rd = (i & 7) | ((i >> 4) & 8), rs = (i >> 3) & 15;
            const uint32_t x = R(rs);
            switch ((i >> 8) & 3) {
                case 0: W(rd, m.soma(R(rd), x)); break;
                case 1: subtrai(R(rd), x, k0, true); break;
                case 2: W(rd, x); break;
                default: {
                    const uint32_t tb = m.ek(x, 1);
                    m.esc(CTRL, m.ou(m.ek(m.ler(CTRL), ~(uint32_t)T_BIT), m.shlk(tb, 5)));
                    cic(2);
                    saltou = true;
                    pc_saida = m.sel(tb, m.ouk(x, 1), m.ek(x, ~3u));
                    break;
                }
            }
            break;
        }
        case ClasseThumb::LerPc:
            cic(2);
            W((i >> 8) & 7, le(m.k(((pc + 4) & ~3u) + (i & 0xFF) * 4), 32));
            break;
        case ClasseThumb::RegOff: {
            const uint32_t rd = i & 7, e = m.soma(L((i >> 3) & 7), L((i >> 6) & 7));
            switch ((i >> 10) & 3) {
                case 0: cic(1); st32(e, L(rd)); break;
                case 1: cic(1); st8(e, L(rd)); break;
                case 2: cic(2); W(rd, ld32(e)); break;
                default: cic(2); W(rd, le(e, 8)); break;
            }
            break;
        }
        case ClasseThumb::RegOffMeia: {
            const uint32_t rd = i & 7, e = m.soma(L((i >> 3) & 7), L((i >> 6) & 7));
            switch ((i >> 10) & 3) {
                case 0: cic(1); st16(e, L(rd)); break;
                case 1: cic(2); W(rd, ldsb(e)); break;
                case 2: cic(2); W(rd, ldh(e)); break;
                default: cic(2); W(rd, ldsh(e)); break;
            }
            break;
        }
        case ClasseThumb::ImmOff: {
            const uint32_t rd = i & 7, off = (i >> 6) & 31;
            const bool byte = i & 0x1000;
            const uint32_t e = m.somak(L((i >> 3) & 7), byte ? off : off * 4);
            if (i & 0x800) {
                cic(2);
                W(rd, byte ? le(e, 8) : ld32(e));
            } else {
                cic(1);
                if (byte) st8(e, L(rd));
                else st32(e, L(rd));
            }
            break;
        }
        case ClasseThumb::ImmOffMeia: {
            const uint32_t rd = i & 7, e = m.somak(L((i >> 3) & 7), ((i >> 6) & 31) * 2);
            if (i & 0x800) {
                cic(2);
                W(rd, ldh(e));
            } else {
                cic(1);
                st16(e, L(rd));
            }
            break;
        }
        case ClasseThumb::Sp: {
            const uint32_t rd = (i >> 8) & 7, e = m.somak(L(13), (i & 0xFF) * 4);
            if (i & 0x800) {
                cic(2);
                W(rd, ld32(e));
            } else {
                cic(1);
                st32(e, L(rd));
            }
            break;
        }
        case ClasseThumb::Endereco:
            W((i >> 8) & 7, (i & 0x800) ? m.somak(L(13), (i & 0xFF) * 4) : m.k(((pc + 4) & ~3u) + (i & 0xFF) * 4));
            break;
        case ClasseThumb::SomaSp: {
            const uint32_t x = (i & 0x7F) * 4;
            W(13, (i & 0x80) ? m.subk(L(13), x) : m.somak(L(13), x));
            break;
        }
        case ClasseThumb::PushPop: {
            const bool l = i & 0x800, extra = i & 0x100;
            const uint32_t lista = i & 0xFF;
            uint32_t n = 0;
            for (uint32_t r = 0; r < 8; r++) n += (lista >> r) & 1;
            if (extra) n++;
            const uint32_t sp = L(13);
            if (n == 0) {
                if (l) {
                    cic(2);
                    const uint32_t v = le(m.ek(sp, ~3u), 32);
                    W(13, m.somak(sp, 0x40));
                    W(15, v);
                } else {
                    cic(1);
                    const uint32_t e = m.subk(sp, 0x40);
                    W(13, e);
                    es(m.ek(e, ~3u), m.k(pc + 6), 32);
                }
                break;
            }
            if (l) {
                cic(n + 1);
                const uint32_t al = m.ek(sp, ~3u);
                espera_bloco(al, n);
                uint32_t off = 0;
                for (uint32_t r = 0; r < 8; r++)
                    if ((lista >> r) & 1) {
                        W(r, m.ler32(m.somak(al, off)));
                        off += 4;
                    }
                uint32_t alvo = 0;
                if (extra) {
                    alvo = m.ler32(m.somak(al, off));
                    off += 4;
                }
                W(13, m.somak(sp, off));
                if (extra) Wcarga(15, alvo);
            } else {
                cic(n);
                const uint32_t e = m.subk(sp, n * 4);
                W(13, e);
                const uint32_t al = m.ek(e, ~3u);
                espera_bloco(al, n);
                uint32_t off = 0;
                for (uint32_t r = 0; r < 8; r++)
                    if ((lista >> r) & 1) {
                        m.esc32(m.somak(al, off), L(r));
                        off += 4;
                    }
                if (extra) m.esc32(m.somak(al, off), L(14));
            }
            break;
        }
        case ClasseThumb::Multiplo: {
            const uint32_t rb = (i >> 8) & 7, lista = i & 0xFF;
            uint32_t n = 0;
            for (uint32_t r = 0; r < 8; r++) n += (lista >> r) & 1;
            const uint32_t base = L(rb), al = m.ek(base, ~3u);
            const bool v5 = var == Variante::V5TE;
            if (n == 0) {
                if (v5) {
                    cic(1);
                    W(rb, m.somak(base, 0x40));
                } else if (i & 0x800) {
                    cic(2);
                    W(rb, m.somak(base, 0x40));
                    W(15, le(al, 32));
                } else {
                    cic(1);
                    es(al, m.k(pc + 6), 32);
                    W(rb, m.somak(base, 0x40));
                }
                break;
            }
            const uint32_t novo = m.somak(base, n * 4);
            uint32_t off = 0;
            if (i & 0x800) {
                cic(n + 1);
                espera_bloco(al, n);
                W(rb, novo);
                for (uint32_t r = 0; r < 8; r++)
                    if ((lista >> r) & 1) {
                        W(r, m.ler32(m.somak(al, off)));
                        off += 4;
                    }
            } else {
                cic(n);
                espera_bloco(al, n);
                bool primeiro = true;
                for (uint32_t r = 0; r < 8; r++)
                    if ((lista >> r) & 1) {
                        m.esc32(m.somak(al, off), r == rb && !primeiro && !v5 ? novo : L(r));
                        off += 4;
                        primeiro = false;
                    }
                W(rb, novo);
            }
            break;
        }
        case ClasseThumb::Swi: bloco_ir.retorno = (pc + 2) | 1, excecao(ExcSwi); break;
        case ClasseThumb::Desvio:
            cic(2);
            saltou = true;
            pc_saida = m.k(((pc + 4 + (uint32_t)(((int32_t)(i << 21)) >> 20)) & ~1u) | 1u);
            break;
        case ClasseThumb::BlPrefixo:
            prefixo_bl = pc + 4 + (uint32_t)(((int32_t)(i << 21)) >> 9);
            W(14, m.k(prefixo_bl));
            break;
        case ClasseThumb::BlSufixo: {
            const uint32_t alvo = m.somak(L(14), (i & 0x7FF) * 2);
            W(14, m.k((pc + 2) | 1));
            W(15, alvo);
            bloco_ir.retorno = (pc + 2) | 1;
            if (prefixo_bl) bloco_ir.talvez[0] = (prefixo_bl + (i & 0x7FF) * 2) | 1;
            break;
        }
        default: excecao(ExcUnd); break;  // DesvioCond é tratado fora
    }
}

void Gerar::vfp_conta(uint32_t i) {
    const bool dup = i >> 8 & 1;
    const uint32_t op = (i >> 20 & 8) | (i >> 19 & 6) | (i >> 6 & 1), f = (i >> 15 & 30) | (i >> 7 & 1);
    const auto L = [&](uint32_t r) { return m.ler((uint16_t)r); };
    const auto E = [&](uint32_t r, uint32_t v) { m.esc((uint16_t)r, v); };
    if (op == 8 || (op > 8 && f == 3)) cic(14);
    if (dup) {
        const uint32_t D = vd(i, 12), M = vd(i, 0);
        if (op > 8 && f < 3) {  // cópia, módulo e sinal
            const uint32_t b = L(M), a = L(M + 1);
            E(D, b), E(D + 1, f == 0 ? a : f == 1 ? m.fabs(a) : m.fneg(a));
        } else m.ajuda(AjVfp, m.k(i), m.k(0));
        return;
    }
    const uint32_t D = vs(i, 12, 22), N = vs(i, 16, 7), M = vs(i, 0, 5);
    if (op < 9) {
        const auto p = [&] { return m.fmul(L(N), L(M)); };
        switch (op) {
            case 0: { const uint32_t x = p(); E(D, m.fsoma(L(D), x)); break; }
            case 1: { const uint32_t x = p(); E(D, m.fsub(L(D), x)); break; }
            case 2: { const uint32_t x = p(); E(D, m.fsub(x, L(D))); break; }
            case 3: { const uint32_t x = p(); E(D, m.fsub(m.fneg(L(D)), x)); break; }
            case 4: E(D, p()); break;
            case 5: E(D, m.fneg(p())); break;
            case 6: E(D, m.fsoma(L(N), L(M))); break;
            case 7: E(D, m.fsub(L(N), L(M))); break;
            default: E(D, m.fdiv(L(N), L(M)));
        }
        return;
    }
    switch (f) {
        case 0: E(D, L(M)); break;
        case 1: E(D, m.fabs(L(M))); break;
        case 2: E(D, m.fneg(L(M))); break;
        case 3: E(D, m.fraiz(L(M))); break;
        case 8: case 9: case 10: case 11: {
            const uint32_t a = L(D), b = f >= 10 ? m.k(0) : L(M);
            const uint32_t menor = m.fmenor(a, b), igual = m.figual(a, b), ord = m.ou(m.fmenorig(a, b), m.fmenorig(b, a));
            const uint32_t nz1 = m.ou(m.shlk(menor, 31), m.shlk(igual, 30)), cv1 = m.ou(m.shlk(m.xouk(menor, 1), 29), m.shlk(m.xouk(ord, 1), 28));
            E(FPSCR, m.ou(m.ek(L(FPSCR), 0x0FFFFFFF), m.ou(nz1, cv1)));
            break;
        }
        case 17: E(D, m.fdeint(L(M))); break;
        case 26: case 27: { const uint32_t x = L(M); E(D, m.sel(m.figual(x, x), m.fparaint(x, f & 1 ? 1 : 4), m.k(0))); break; }
        default: m.ajuda(AjVfp, m.k(i), m.k(0));
    }
}

void Gerar::nova(uint32_t i, Nova n) {
    const uint32_t rn = i >> 16 & 15, rd = i >> 12 & 15, rs = i >> 8 & 15, rm = i & 15;
    const auto L = [&](uint32_t r) { return m.ler((uint16_t)r); };
    const auto E = [&](uint32_t r, uint32_t v) { m.esc((uint16_t)r, v); };
    const auto rodar = [&](uint32_t v) { const uint32_t k = 8 * (i >> 10 & 3); return k ? m.ror(v, m.k(k)) : v; };
    switch (n) {
        case Nova::BlxImm: E(14, m.k(pc + 4)), trocar_k(pc + 8 + (uint32_t)((int32_t)(i << 8) >> 6) + (i >> 23 & 2), true); break;
        case Nova::BlxReg: { const uint32_t v = L(rm); E(14, m.k(pc + 4)), trocar(v); break; }
        case Nova::Midia: cic(1), m.ajuda(AjMidia, m.k(i), m.k(0)); break;
        case Nova::SmMul: cic(1), E(rn, m.emitir(Op::MulAltoS, L(rm), L(rs))); break;
        case Nova::MulMeia: {
            cic(1);
            const auto met = [&](uint32_t r, bool alta) { return alta ? m.sark(L(r), 16) : m.ext16(L(r)); };
            const uint32_t p = m.mul(met(rm, i >> 5 & 1), met(rs, i >> 6 & 1));
            if (i >> 21 & 1) { E(rn, p); break; }
            const uint32_t v = m.somaf(32, p, L(rd), m.k(0));
            E(CTRL, m.ou(L(CTRL), m.shlk(m.overflow(v), 27))), E(rn, v);
            break;
        }
        case Nova::Estende: {
            const uint32_t v = rodar(L(rm)), k = i >> 20 & 7;
            uint32_t x;
            if (k == 0 || k == 4) {
                const uint32_t alta = m.shrk(v, 16);
                uint32_t l = k ? m.ek(v, 255) : m.ext8(v), h = k ? m.ek(alta, 255) : m.ext8(alta);
                if (rn != 15) l = m.soma(l, L(rn)), h = m.soma(h, m.shrk(L(rn), 16));
                E(rd, m.ou(m.ek(l, 0xFFFF), m.shlk(h, 16)));
                break;
            }
            x = k == 2 ? m.ext8(v) : k == 3 ? m.ext16(v) : m.ek(v, k == 6 ? 255 : 0xFFFF);
            E(rd, rn == 15 ? x : m.soma(L(rn), x));
            break;
        }
        case Nova::Rev: case Nova::Rev16: {
            const uint32_t v = L(rm), x = m.ou(m.ek(m.shrk(v, 8), 0x00FF00FF), m.shlk(m.ek(v, 0x00FF00FF), 8));
            E(rd, n == Nova::Rev ? m.ror(x, m.k(16)) : x);
            break;
        }
        case Nova::Revsh: { const uint32_t v = L(rm); E(rd, m.ou(m.shlk(m.ext8(v), 8), m.ek(m.shrk(v, 8), 255))); break; }
        case Nova::LdrD: case Nova::StrD: {
            const bool p = i >> 24 & 1, u = i >> 23 & 1, w = i >> 21 & 1;
            const uint32_t off = i >> 22 & 1 ? m.k((i >> 4 & 0xF0) | rm) : L(rm), base = R(rn), novo = u ? m.soma(base, off) : m.sub(base, off);
            const uint32_t e = m.ek(p ? novo : base, ~3u);
            if (n == Nova::LdrD) {
                cic(3);
                const uint32_t a = m.ler32(e), z = m.ler32(m.somak(e, 4));
                if (!p || w) W(rn, novo);
                E(rd & 14, a), W(rd | 1, z);
            } else {
                cic(2);
                m.esc32(e, L(rd & 14)), m.esc32(m.somak(e, 4), R(rd | 1));
                if (!p || w) W(rn, novo);
            }
            break;
        }
        case Nova::Cps:
            if (i >> 19 & 1) m.ajuda(AjEscCpsr, m.k(i >> 18 & 1 ? 0x1C0 : 0), m.k(i & 0x1C0));
            if (i >> 17 & 1) m.ajuda(AjEscCpsr, m.k(i & 31), m.k(31));
            fim = true;
            break;
        case Nova::Cop:
            if (i >> 20 & 1) {
                const uint32_t v = m.ajuda(AjCopLer, m.k(i), m.k(0));
                if (rd == 15) flags_de(v);
                else E(rd, v);
            } else {
                m.ajuda(AjCopEsc, m.k(i), R(rd));
                fim = true;  // cache, espera de interrupção, vetores
            }
            break;
        case Nova::Swi: E(SVC_NUM, m.k((i & 0xFFFFFF) + 1)), fim = true; break;
        case Nova::VfpConta: vfp_conta(i); break;
        case Nova::VfpMemUm: case Nova::VfpMemVarios: {
            const bool u = i >> 23 & 1, l = i >> 20 & 1, um = n == Nova::VfpMemUm;
            const uint32_t k = i & 255, q = um ? (i >> 8 & 1) + 1 : i >> 8 & 1 ? k & ~1u : k;
            const uint32_t base = um ? m.ek(R(rn), ~3u) : L(rn), s = i >> 8 & 1 ? vd(i, 12) : vs(i, 12, 22);
            const uint32_t novo = u ? m.somak(base, 4 * k) : m.subk(base, 4 * k), e = um || !u ? novo : base;
            cic(q + (uint32_t)l);
            for (uint32_t z = 0; z < q; z++) {
                const uint32_t reg = S0 + ((s - S0 + z) & 31);
                if (l) E(reg, m.ler32(m.somak(e, 4 * z)));
                else m.esc32(m.somak(e, 4 * z), L(reg));
            }
            if (!um && (i >> 21 & 1)) E(rn, novo);
            break;
        }
        case Nova::VfpDois: {
            const uint32_t s = i >> 8 & 1 ? vd(i, 0) : vs(i, 0, 5);
            if (i >> 20 & 1) E(rd, L(s)), E(rn, L(s + 1));
            else E(s, L(rd)), E(s + 1, L(rn));
            break;
        }
        case Nova::VfpReg: {
            const uint32_t f = i >> 21 & 7;
            const bool l = i >> 20 & 1;
            if (f == 7) {
                if (l && rd == 15) flags_de(L(FPSCR));
                else if (l) E(rd, rn == 1 ? L(FPSCR) : m.k(rn == 0 ? 0x410120B4 : rn == 8 ? 0x40000000 : 0));
                else if (rn == 1) {
                    const uint32_t v = L(rd), rm2 = m.ek(m.shrk(v, 22), 3);
                    m.ajuda(AjFpscr, v, m.k(0));
                    // 0 perto, 1 +inf, 2 -inf, 3 zero -> 0, 2, 3, 1
                    m.fmodo(m.ou(m.ek(m.shr(m.k(0x78), m.shlk(rm2, 1)), 3), m.ek(m.shrk(v, 22), 4)));
                }
                break;
            }
            const uint32_t s = i >> 8 & 1 ? vd(i, 16) + (f & 1) : vs(i, 16, 7);
            if (l) E(rd, L(s));
            else E(s, L(rd));
            break;
        }
        case Nova::Indefinida: excecao(ExcUnd); break;
        default: break;
    }
}

void Gerar::nova_thumb(uint32_t i, NovaT n) {
    const auto L = [&](uint32_t r) { return m.ler((uint16_t)r); };
    const uint32_t rd = i & 7, rm = i >> 3 & 7;
    switch (n) {
        case NovaT::BlxSufixo: { const uint32_t a = m.ek(m.somak(L(14), (i & 0x7FE) * 2), ~3u); W(14, m.k((pc + 2) | 1)), trocar(a); break; }
        case NovaT::BlxReg: { const uint32_t a = R(i >> 3 & 15); W(14, m.k((pc + 2) | 1)), trocar(a); break; }
        case NovaT::Estende: { const uint32_t v = L(rm), k = i >> 6 & 3; W(rd, k == 0 ? m.ext16(v) : k == 1 ? m.ext8(v) : m.ek(v, k == 2 ? 0xFFFF : 255)); break; }
        case NovaT::Rev: nova(0x06BF0F30 | rd << 12 | rm, Nova::Rev); break;
        case NovaT::Rev16: nova(0x06BF0FB0 | rd << 12 | rm, Nova::Rev16); break;
        case NovaT::Revsh: nova(0x06FF0FB0 | rd << 12 | rm, Nova::Revsh); break;
        case NovaT::Cps: m.ajuda(AjEscCpsr, m.k(i & 16 ? 0x1C0 : 0), m.k((i & 7) << 6)), fim = true; break;
        case NovaT::Swi: m.esc(SVC_NUM, m.k((i & 255) + 1)), fim = true; break;
        default: break;
    }
}

// Instruções que, condicionais, viram escritas com Sel (sem saída do bloco).
bool cabe_em_sel(uint32_t i, ClasseArm cl) {
    switch (cl) {
        case ClasseArm::Dados: return ((i >> 12) & 15) != 15;
        case ClasseArm::Mul: return ((i >> 16) & 15) != 15;
        case ClasseArm::MulLongo: return ((i >> 16) & 15) != 15 && ((i >> 12) & 15) != 15;
        case ClasseArm::Mrs: return ((i >> 12) & 15) != 15;
        default: return false;
    }
}

}  // namespace

bool Tradutor::traduzir(uint32_t pc0, const Mapa& mapa, Bloco& b) {
    b = Bloco{};
    b.pc = pc0;
    const bool t = pc0 & 1;
    const uint32_t tam = t ? 2 : 4;
    const uint32_t bits = mapa.bits_pagina, mask_pag = (1u << bits) - 1, mask_end = mapa.mascara_end();
    if ((pc0 & ~1u) & (tam - 1)) return false;  // ARM desalinhado: só o interpretador

    auto buscar = [&](uint32_t end, uint32_t& inst) -> bool {
        const uint32_t fis = end & mask_end, pg = fis >> bits;
        const uint8_t* p = mapa.de_codigo()[pg];
        if (!p) return false;
        const uint32_t off = fis & mask_pag;
        if (off + tam > (1u << bits)) return false;
        inst = (uint32_t)p[off] | (uint32_t)p[off + 1] << 8;
        if (tam == 4) inst |= (uint32_t)p[off + 2] << 16 | (uint32_t)p[off + 3] << 24;
        for (auto& tr : b.trechos)
            if (tr.pagina == pg) {
                if (off < tr.ini) tr.ini = off;
                if (off + tam > tr.fim) tr.fim = off + tam;
                return true;
            }
        b.trechos.push_back(Trecho{pg, p, off, off + tam});
        return true;
    };

    auto palavra = [&](uint32_t e, uint32_t& v) {  // só na BIOS, que não muda
        const uint8_t* p = mapa.codigo.empty() ? nullptr : mapa.codigo[e >> bits];
        if (p) v = ler_direto(p + (e & mask_pag), 4, 0);
        return p != nullptr;
    };
    Gerar g(b);
    Montador& m = g.m;
    g.t = t, g.var = variante;
    const bool v4 = variante == Variante::V4T;
    const bool lenta = v4 && !regiao_rapida(pc0);  // a busca do código tem espera
    // Desvio condicional: com espera no destino, o caminho tomado sai por último para pagar ela.
    auto desviar_se = [&](uint32_t cv, uint32_t alvo, uint32_t prox) {
        g.pagar_buscas();
        if (!v4 || regiao_rapida(alvo)) {
            m.ciclos_v(m.shlk(cv, 1));
            m.sai_se(cv, alvo);
            m.sai_k(prox);
        } else {
            m.sai_se(m.xouk(cv, 1), prox);
            m.ciclos(2);
            m.ciclos_tab(t ? EspSalto16 : EspSalto32, m.k(alvo));
            m.sai_k(alvo);
        }
    };
    uint32_t end = pc0 & ~1u;
    while (true) {
        if (b.instrucoes >= max_instrucoes) break;
        uint32_t i = 0;
        if (!buscar(end, i)) break;
        Nova nv = t ? Nova::Nenhuma : decodificar(i, variante);
        if (nv == Nova::SoRef) break;  // LDREX, STREX, SRS, RFE: a referência faz
        b.instrucoes++;
        b.bytes += tam;
        g.pc = end;
        g.cv = kNada;
        g.pc_saida = kNada;
        g.saltou = false;
        g.fim = false;
        m.ciclos(1);
        if (lenta) g.buscas++;
        const uint32_t prox = g.prox();
        if (!t) {
            const uint32_t c = i >> 28;
            const ClasseArm cl = classificar_arm(i);
            if (nv != Nova::Nenhuma) {
                if (c < 14) m.sai_se(g.cond(c ^ 1), prox);
                g.nova(i, nv);
            } else if (c == 15) {  // NV: nunca executa
                end += 4;
                continue;
            }
            if (nv == Nova::Nenhuma && c != 14) {
                if (cl == ClasseArm::Desvio) {  // desvio condicional: termina o bloco
                    const uint32_t cv = g.cond(c);
                    if (i & (1u << 24)) {
                        g.cv = cv;
                        g.W(14, m.k(end + 4));
                        g.cv = kNada;
                    }
                    const uint32_t off = (uint32_t)(((int32_t)(i << 8)) >> 6);
                    desviar_se(cv, (end + 8 + off) & ~3u, prox);
                    return true;
                }
                if (cabe_em_sel(i, cl)) {
                    g.cv = g.cond(c);
                } else {
                    g.pagar_buscas();
                    m.sai_se(g.cond(c ^ 1), prox);
                }
            }
            if (nv == Nova::Nenhuma) g.arm(i, cl);
        } else if (const NovaT nt = decodificar_thumb(i, variante); nt != NovaT::Nenhuma) {
            g.nova_thumb(i, nt);
        } else {
            const ClasseThumb cl = classificar_thumb(i);
            if (cl == ClasseThumb::DesvioCond) {
                const uint32_t cv = g.cond((i >> 8) & 15);
                desviar_se(cv, ((end + 4 + (uint32_t)((int32_t)(int8_t)(i & 0xFF) * 2)) & ~1u) | 1u, prox);
                return true;
            }
            g.thumb(i, cl);
        }
        if (g.pc_saida != kNada) {
            g.pagar_buscas();
            if (g.saltou && v4) {
                m.ciclos_tab(t ? EspSalto16 : EspSalto32, g.pc_saida);
                uint32_t aberta = 0;
                if (end < kFimBios) {
                    const uint32_t dentro = m.menor_u(g.pc_saida, m.k(kFimBios));
                    m.esc(EM_BIOS, dentro);
                    if (palavra((end & ~3u) + 8, aberta)) m.esc(BIOS_ABERTA, m.sel(dentro, m.ler(BIOS_ABERTA), m.k(aberta)));
                }
            }
            m.sai(g.pc_saida);
            return true;
        }
        if (!g.fim) m.fim_instrucao(prox);  // escrita em página com código: retraduz (D-75)
        end += tam;
        if (g.fim) break;
    }
    if (b.instrucoes == 0) return false;
    g.pagar_buscas();
    m.sai_k(end | (t ? 1u : 0u));
    return true;
}

}  // namespace rhemu::arm
