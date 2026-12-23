#include "interpretador.hpp"

#include <cstdio>

namespace rhemu::arm {
using jit::Barramento;
using jit::Contexto;

namespace {

uint32_t ror(uint32_t v, uint32_t n) {
    n &= 31;
    return n ? (v >> n) | (v << (32 - n)) : v;
}

// Ciclos a mais da multiplicação: um por byte com valor do segundo número (os de cima iguais ao sinal não contam).
uint32_t ciclos_mul(uint32_t b, bool com_sinal) {
    if (com_sinal && (b >> 31)) b = ~b;
    return b < 0x100 ? 1 : b < 0x10000 ? 2 : b < 0x1000000 ? 3 : 4;
}

// Uma instrução, escrita de forma direta (independente do tradutor: é a referência do modo de comparação).
struct Cpu {
    Contexto& c;
    Barramento& b;
    bool t;           // estado Thumb
    uint32_t pc;      // endereço da instrução
    uint32_t prox;    // próximo endereço
    uint32_t& ciclos;  // contados antes do acesso, como no tradutor: o chip vê a mesma hora
    bool saltou = false;

    Cpu(Contexto& cc, Barramento& bb) : c(cc), b(bb), ciclos(cc.ciclos) {
        t = c.regs[CTRL] & T_BIT;
        pc = c.pc & ~1u;
        prox = pc + (t ? 2 : 4);
        ciclos++;
        espera(t ? EspBusca16 : EspBusca32, pc);
    }
    void espera(int linha, uint32_t end) { ciclos += (uint32_t)c.espera[linha][(end >> 24) & 15]; }
    void interno(uint32_t i) {  // a busca depois de um ciclo interno (veja o tradutor)
        if (regiao_rom(pc) && (t || (i >> 28) == 14)) espera(EspRom16, 0);
    }
    uint32_t ler(uint32_t e, uint32_t larg) {
        espera(larg == 32 ? (regiao_rom(pc) ? EspRom32 : EspDado32) : (regiao_rom(pc) ? EspRom16 : EspDado16), e);
        return b.ler(e, larg);
    }
    void esc(uint32_t e, uint32_t v, uint32_t larg) {
        espera(larg == 32 ? (regiao_rom(pc) ? EspRom32 : EspDado32) : (regiao_rom(pc) ? EspRom16 : EspDado16), e);
        b.esc(e, v, larg);
    }
    // LDM/STM: a espera é toda contada antes, pela região do começo.
    void espera_bloco(uint32_t e, uint32_t n) {
        espera(regiao_rom(pc) ? EspRom32 : EspDado32, e);
        ciclos += (n - 1) * (uint32_t)c.espera[EspSeq32][(e >> 24) & 15];
    }
    uint32_t& N() { return c.regs[FN]; }
    uint32_t& Z() { return c.regs[FZ]; }
    uint32_t& C() { return c.regs[FC]; }
    uint32_t& V() { return c.regs[FV]; }
    void nz(uint32_t v) {
        N() = v >> 31;
        Z() = v == 0;
    }
    // r15 lido = endereço + 8 (ARM) ou + 4 (Thumb)
    uint32_t R(uint32_t r) const { return r == 15 ? pc + (t ? 4 : 8) : c.regs[r]; }
    void desviar(uint32_t alvo) {  // muda o PC sem mudar o estado
        const bool t0 = c.pc & 1;
        prox = alvo & (t ? ~1u : ~3u);
        ciclos += 2;
        espera(t0 ? EspSalto16 : EspSalto32, prox);
        saltou = true;
    }
    void W(uint32_t r, uint32_t v) {
        if (r == 15) desviar(v);
        else c.regs[r] = v;
    }
    // Memória
    uint32_t ld32(uint32_t e) { return ror(ler(e & ~3u, 32), 8 * (e & 3)); }
    uint32_t ldh(uint32_t e) { return ror(ler(e & ~1u, 16), 8 * (e & 1)); }
    // LDRSH desalinhado = o byte de cima da meia palavra, com sinal (o barramento lê a meia palavra).
    uint32_t ldsh(uint32_t e) {
        const uint32_t h = ler(e & ~1u, 16);
        return (e & 1) ? (uint32_t)(int32_t)(int8_t)(h >> 8) : (uint32_t)(int32_t)(int16_t)h;
    }
    uint32_t ldsb(uint32_t e) { return (uint32_t)(int32_t)(int8_t)ler(e, 8); }
    void st32(uint32_t e, uint32_t v) { esc(e & ~3u, v, 32); }
    void st16(uint32_t e, uint32_t v) { esc(e & ~1u, v & 0xFFFF, 16); }
    void st8(uint32_t e, uint32_t v) { esc(e, v & 0xFF, 8); }

    // Deslocamentos (com o carry do deslocador)
    uint32_t desl_imm(uint32_t tipo, uint32_t v, uint32_t n, uint32_t& carry) {
        switch (tipo) {
            case 0:
                if (n == 0) { carry = C(); return v; }
                carry = (v >> (32 - n)) & 1;
                return v << n;
            case 1:
                if (n == 0) { carry = v >> 31; return 0; }
                carry = (v >> (n - 1)) & 1;
                return v >> n;
            case 2:
                if (n == 0) { carry = v >> 31; return (uint32_t)((int32_t)v >> 31); }
                carry = (v >> (n - 1)) & 1;
                return (uint32_t)((int32_t)v >> n);
            default:
                if (n == 0) {  // RRX
                    carry = v & 1;
                    return (C() << 31) | (v >> 1);
                }
                carry = (v >> (n - 1)) & 1;
                return ror(v, n);
        }
    }
    uint32_t desl_reg(uint32_t tipo, uint32_t v, uint32_t s, uint32_t& carry) {
        s &= 0xFF;
        if (s == 0) { carry = C(); return v; }
        switch (tipo) {
            case 0:
                if (s < 32) { carry = (v >> (32 - s)) & 1; return v << s; }
                carry = s == 32 ? (v & 1) : 0;
                return 0;
            case 1:
                if (s < 32) { carry = (v >> (s - 1)) & 1; return v >> s; }
                carry = s == 32 ? (v >> 31) : 0;
                return 0;
            case 2:
                if (s < 32) { carry = (v >> (s - 1)) & 1; return (uint32_t)((int32_t)v >> s); }
                carry = v >> 31;
                return (uint32_t)((int32_t)v >> 31);
            default: {
                const uint32_t r = ror(v, s & 31);
                carry = r >> 31;
                return r;
            }
        }
    }
    uint32_t soma(uint32_t a, uint32_t x, uint32_t cin, bool s) {
        const uint64_t r = (uint64_t)a + x + cin;
        const uint32_t v = (uint32_t)r;
        if (s) {
            nz(v);
            C() = (uint32_t)(r >> 32);
            V() = ((~(a ^ x) & (a ^ v)) >> 31) & 1;
        }
        return v;
    }
    uint32_t subtrai(uint32_t a, uint32_t x, uint32_t cin, bool s) {  // a - x - (1 - cin)
        return soma(a, ~x, cin, s);
    }
    void excecao_em(uint32_t tipo) {
        prox = arm::excecao(c, tipo, pc + (t ? 2 : 4));
        t = false;
        saltou = true;
        ciclos += 2;
    }

    void arm(uint32_t i);
    void dados(uint32_t i);
    void simples(uint32_t i);
    void meia(uint32_t i);
    void bloco(uint32_t i);
    void thumb(uint32_t i);
};

void Cpu::dados(uint32_t i) {
    const uint32_t op = (i >> 21) & 15, rn = (i >> 16) & 15, rd = (i >> 12) & 15;
    const bool s = i & (1u << 20);
    uint32_t op2, carry, a;
    if (i & (1u << 25)) {
        const uint32_t rot = ((i >> 8) & 15) * 2;
        op2 = ror(i & 0xFF, rot);
        carry = rot ? op2 >> 31 : C();
        a = R(rn);
    } else if (i & 0x10) {  // deslocamento por registrador: r15 lido = endereço + 12
        ciclos++;
        interno(i);
        const uint32_t rm = i & 15;
        const uint32_t vm = rm == 15 ? pc + 12 : c.regs[rm];
        const uint32_t rs = (i >> 8) & 15;
        op2 = desl_reg((i >> 5) & 3, vm, rs == 15 ? pc + 12 : c.regs[rs], carry);
        a = rn == 15 ? pc + 12 : c.regs[rn];
    } else {
        op2 = desl_imm((i >> 5) & 3, R(i & 15), (i >> 7) & 31, carry);
        a = R(rn);
    }
    const bool compara = op >= 8 && op <= 11;
    const bool fs = s && (rd != 15 || compara);  // com rd = 15 o S restaura o CPSR (menos TST..CMN)
    uint32_t v = 0;
    auto logico = [&](uint32_t r) {
        if (fs) {
            nz(r);
            C() = carry;
        }
        return r;
    };
    switch (op) {
        case 0: v = logico(a & op2); break;
        case 1: v = logico(a ^ op2); break;
        case 2: v = subtrai(a, op2, 1, fs); break;
        case 3: v = subtrai(op2, a, 1, fs); break;
        case 4: v = soma(a, op2, 0, fs); break;
        case 5: v = soma(a, op2, C(), fs); break;
        case 6: v = subtrai(a, op2, C(), fs); break;
        case 7: v = subtrai(op2, a, C(), fs); break;
        case 8: logico(a & op2); break;
        case 9: logico(a ^ op2); break;
        case 10: subtrai(a, op2, 1, fs); break;
        case 11: soma(a, op2, 0, fs); break;
        case 12: v = logico(a | op2); break;
        case 13: v = logico(op2); break;
        case 14: v = logico(a & ~op2); break;
        default: v = logico(~op2); break;
    }
    if (compara) {
        if (rd == 15) t = restaurar(c);  // TST..CMN com rd = 15 (do ARMv2): CPSR = SPSR, sem esvaziar o pipeline
        return;
    }
    if (rd == 15) {
        if (s) t = restaurar(c);
        desviar(v);
        return;
    }
    c.regs[rd] = v;
}

void Cpu::simples(uint32_t i) {
    const bool p = i & (1u << 24), u = i & (1u << 23), bb = i & (1u << 22), w = i & (1u << 21), l = i & (1u << 20);
    const uint32_t rn = (i >> 16) & 15, rd = (i >> 12) & 15;
    uint32_t off;
    if (i & (1u << 25)) {
        uint32_t carry;
        off = desl_imm((i >> 5) & 3, R(i & 15), (i >> 7) & 31, carry);
    } else {
        off = i & 0xFFF;
    }
    const uint32_t base = R(rn);
    const uint32_t novo = u ? base + off : base - off;
    const uint32_t end = p ? novo : base;
    if (l) {
        ciclos += 2;
        const uint32_t v = bb ? ler(end, 8) : ld32(end);
        if (!p || w) W(rn, novo);
        W(rd, v);
    } else {
        ciclos += 1;
        const uint32_t v = rd == 15 ? pc + 12 : c.regs[rd];
        if (bb) st8(end, v);
        else st32(end, v);
        if (!p || w) W(rn, novo);
    }
}

void Cpu::meia(uint32_t i) {
    const bool p = i & (1u << 24), u = i & (1u << 23), imm = i & (1u << 22), w = i & (1u << 21), l = i & (1u << 20);
    const uint32_t rn = (i >> 16) & 15, rd = (i >> 12) & 15, sh = (i >> 5) & 3;
    const uint32_t off = imm ? (((i >> 4) & 0xF0) | (i & 15)) : R(i & 15);
    const uint32_t base = R(rn);
    const uint32_t novo = u ? base + off : base - off;
    const uint32_t end = p ? novo : base;
    if (l) {
        ciclos += 2;
        const uint32_t v = sh == 1 ? ldh(end) : sh == 2 ? ldsb(end) : ldsh(end);
        if (!p || w) W(rn, novo);
        W(rd, v);
    } else if (sh == 1) {
        ciclos += 1;
        st16(end, rd == 15 ? pc + 12 : c.regs[rd]);
        if (!p || w) W(rn, novo);
    }
    // STR com SH = 2/3 (LDRD/STRD do ARMv5): não faz nada no ARM7 (D-72)
}

void Cpu::bloco(uint32_t i) {
    const bool p = i & (1u << 24), u = i & (1u << 23), s = i & (1u << 22), w = i & (1u << 21), l = i & (1u << 20);
    const uint32_t rn = (i >> 16) & 15;
    uint32_t lista = i & 0xFFFF;
    uint32_t n = 0;
    for (uint32_t r = 0; r < 16; r++) n += (lista >> r) & 1;
    uint32_t tam = n * 4;
    if (lista == 0) {  // lista vazia: o ARM7 transfere o r15 e anda 0x40
        lista = 1u << 15;
        n = 1;
        tam = 0x40;
    }
    const uint32_t base = R(rn);
    uint32_t end = u ? (p ? base + 4 : base) : (p ? base - tam : base - tam + 4);
    const uint32_t novo = u ? base + tam : base - tam;
    const bool usuario = s && (!l || !(lista & 0x8000));
    if (l) {
        ciclos += n + 1;
        espera_bloco(end, n);
        if (w) c.regs[rn] = novo;
        for (uint32_t r = 0; r < 16; r++) {
            if (!((lista >> r) & 1)) continue;
            const uint32_t v = b.ler(end & ~3u, 32);
            end += 4;
            if (r == 15) {
                if (s) t = restaurar(c);
                desviar(v);
            } else if (usuario) {
                esc_usr(c, r, v);
            } else {
                c.regs[r] = v;
            }
        }
    } else {
        ciclos += n;
        espera_bloco(end, n);
        bool primeiro = true;
        for (uint32_t r = 0; r < 16; r++) {
            if (!((lista >> r) & 1)) continue;
            uint32_t v;
            if (r == 15) v = pc + 12;
            else if (r == rn && w && !primeiro) v = novo;
            else v = usuario ? ler_usr(c, r) : c.regs[r];
            b.esc(end & ~3u, v, 32);
            end += 4;
            primeiro = false;
        }
        if (w) c.regs[rn] = novo;
    }
}

void Cpu::arm(uint32_t i) {
    if (!condicao(c, i >> 28)) return;
    switch (classificar_arm(i)) {
        case ClasseArm::Bx: {
            const uint32_t alvo = R(i & 15);
            t = alvo & 1;
            c.regs[CTRL] = (c.regs[CTRL] & ~(uint32_t)T_BIT) | (t ? T_BIT : 0);
            desviar(alvo);
            break;
        }
        case ClasseArm::Mul: {
            const uint32_t rd = (i >> 16) & 15, rn = (i >> 12) & 15, rs = (i >> 8) & 15, rm = i & 15;
            uint32_t v = c.regs[rm] * c.regs[rs];
            ciclos += ciclos_mul(c.regs[rs], true) + (i >> 21 & 1);
            interno(i);
            if (i & (1u << 21)) v += c.regs[rn];
            if (i & (1u << 20)) nz(v);
            W(rd, v);
            break;
        }
        case ClasseArm::MulLongo: {
            const uint32_t hi = (i >> 16) & 15, lo = (i >> 12) & 15, rs = (i >> 8) & 15, rm = i & 15;
            uint64_t v = (i & (1u << 22)) ? (uint64_t)((int64_t)(int32_t)c.regs[rm] * (int32_t)c.regs[rs])
                                          : (uint64_t)c.regs[rm] * c.regs[rs];
            ciclos += ciclos_mul(c.regs[rs], i >> 22 & 1) + 1 + (i >> 21 & 1);
            interno(i);
            if (i & (1u << 21)) v += ((uint64_t)c.regs[hi] << 32) | c.regs[lo];
            if (i & (1u << 20)) {
                N() = (uint32_t)(v >> 63);
                Z() = v == 0;
            }
            W(lo, (uint32_t)v);
            W(hi, (uint32_t)(v >> 32));
            break;
        }
        case ClasseArm::Swp: {
            const uint32_t rn = (i >> 16) & 15, rd = (i >> 12) & 15, rm = i & 15;
            ciclos += 3;
            const uint32_t e = c.regs[rn];
            if (i & (1u << 22)) {
                const uint32_t v = ler(e, 8);
                st8(e, c.regs[rm]);
                W(rd, v);
            } else {
                const uint32_t v = ld32(e);
                st32(e, c.regs[rm]);
                W(rd, v);
            }
            break;
        }
        case ClasseArm::Meia: meia(i); break;
        case ClasseArm::Mrs: W((i >> 12) & 15, (i & (1u << 22)) ? ler_spsr(c) : ler_cpsr(c)); break;
        case ClasseArm::Msr: {
            const uint32_t v = (i & (1u << 25)) ? ror(i & 0xFF, ((i >> 8) & 15) * 2) : R(i & 15);
            uint32_t m = 0;
            if (i & (1u << 16)) m |= 0x000000FFu;
            if (i & (1u << 17)) m |= 0x0000FF00u;
            if (i & (1u << 18)) m |= 0x00FF0000u;
            if (i & (1u << 19)) m |= 0xFF000000u;
            if (i & (1u << 22)) esc_spsr(c, v, m);
            else esc_cpsr(c, v, m);
            break;
        }
        case ClasseArm::Dados: dados(i); break;
        case ClasseArm::Simples: simples(i); break;
        case ClasseArm::Bloco: bloco(i); break;
        case ClasseArm::Desvio: {
            const uint32_t off = (uint32_t)(((int32_t)(i << 8)) >> 6);
            if (i & (1u << 24)) c.regs[14] = pc + 4;
            desviar(pc + 8 + off);
            break;
        }
        case ClasseArm::Swi: excecao_em(ExcSwi); break;
        default: excecao_em(ExcUnd); break;
    }
}

void Cpu::thumb(uint32_t i) {
    switch (classificar_thumb(i)) {
        case ClasseThumb::Desloc: {
            const uint32_t rd = i & 7, rs = (i >> 3) & 7, n = (i >> 6) & 31, tipo = (i >> 11) & 3;
            uint32_t carry;
            const uint32_t v = desl_imm(tipo, c.regs[rs], n, carry);
            c.regs[rd] = v;
            nz(v);
            C() = carry;
            break;
        }
        case ClasseThumb::SomaSub: {
            const uint32_t rd = i & 7, rs = (i >> 3) & 7, x = (i & 0x400) ? (i >> 6) & 7 : c.regs[(i >> 6) & 7];
            c.regs[rd] = (i & 0x200) ? subtrai(c.regs[rs], x, 1, true) : soma(c.regs[rs], x, 0, true);
            break;
        }
        case ClasseThumb::Imediato: {
            const uint32_t rd = (i >> 8) & 7, x = i & 0xFF;
            switch ((i >> 11) & 3) {
                case 0: c.regs[rd] = x; nz(x); break;
                case 1: subtrai(c.regs[rd], x, 1, true); break;
                case 2: c.regs[rd] = soma(c.regs[rd], x, 0, true); break;
                default: c.regs[rd] = subtrai(c.regs[rd], x, 1, true); break;
            }
            break;
        }
        case ClasseThumb::Alu: {
            const uint32_t rd = i & 7, rs = (i >> 3) & 7, op = (i >> 6) & 15;
            const uint32_t a = c.regs[rd], x = c.regs[rs];
            uint32_t carry, v;
            switch (op) {
                case 0: v = a & x; c.regs[rd] = v; nz(v); break;
                case 1: v = a ^ x; c.regs[rd] = v; nz(v); break;
                case 2: case 3: case 4: case 7: {
                    static const uint32_t tipo[] = {0, 0, 0, 1, 2, 0, 0, 3};
                    ciclos++;
                    interno(i);
                    v = desl_reg(tipo[op], a, x, carry);
                    c.regs[rd] = v;
                    nz(v);
                    C() = carry;
                    break;
                }
                case 5: c.regs[rd] = soma(a, x, C(), true); break;
                case 6: c.regs[rd] = subtrai(a, x, C(), true); break;
                case 8: nz(a & x); break;
                case 9: c.regs[rd] = subtrai(0, x, 1, true); break;
                case 10: subtrai(a, x, 1, true); break;
                case 11: soma(a, x, 0, true); break;
                case 12: v = a | x; c.regs[rd] = v; nz(v); break;
                case 13: v = a * x; ciclos += ciclos_mul(a, true); interno(i); c.regs[rd] = v; nz(v); break;
                case 14: v = a & ~x; c.regs[rd] = v; nz(v); break;
                default: v = ~x; c.regs[rd] = v; nz(v); break;
            }
            break;
        }
        case ClasseThumb::Alto: {
            const uint32_t rd = (i & 7) | ((i >> 4) & 8), rs = ((i >> 3) & 15);
            const uint32_t x = R(rs);
            switch ((i >> 8) & 3) {
                case 0: W(rd, R(rd) + x); break;
                case 1: subtrai(R(rd), x, 1, true); break;
                case 2: W(rd, x); break;
                default:
                    t = x & 1;
                    c.regs[CTRL] = (c.regs[CTRL] & ~(uint32_t)T_BIT) | (t ? T_BIT : 0);
                    desviar(x);
                    break;
            }
            break;
        }
        case ClasseThumb::LerPc:
            ciclos += 2;
            c.regs[(i >> 8) & 7] = ler(((pc + 4) & ~3u) + (i & 0xFF) * 4, 32);
            break;
        case ClasseThumb::RegOff: {
            const uint32_t rd = i & 7, e = c.regs[(i >> 3) & 7] + c.regs[(i >> 6) & 7];
            switch ((i >> 10) & 3) {
                case 0: ciclos++; st32(e, c.regs[rd]); break;
                case 1: ciclos++; st8(e, c.regs[rd]); break;
                case 2: ciclos += 2; c.regs[rd] = ld32(e); break;
                default: ciclos += 2; c.regs[rd] = ler(e, 8); break;
            }
            break;
        }
        case ClasseThumb::RegOffMeia: {
            const uint32_t rd = i & 7, e = c.regs[(i >> 3) & 7] + c.regs[(i >> 6) & 7];
            switch ((i >> 10) & 3) {
                case 0: ciclos++; st16(e, c.regs[rd]); break;
                case 1: ciclos += 2; c.regs[rd] = ldsb(e); break;
                case 2: ciclos += 2; c.regs[rd] = ldh(e); break;
                default: ciclos += 2; c.regs[rd] = ldsh(e); break;
            }
            break;
        }
        case ClasseThumb::ImmOff: {
            const uint32_t rd = i & 7, rb = (i >> 3) & 7, off = (i >> 6) & 31;
            const bool byte = i & 0x1000, l = i & 0x800;
            const uint32_t e = c.regs[rb] + (byte ? off : off * 4);
            if (l) {
                ciclos += 2;
                c.regs[rd] = byte ? ler(e, 8) : ld32(e);
            } else {
                ciclos++;
                if (byte) st8(e, c.regs[rd]);
                else st32(e, c.regs[rd]);
            }
            break;
        }
        case ClasseThumb::ImmOffMeia: {
            const uint32_t rd = i & 7, e = c.regs[(i >> 3) & 7] + ((i >> 6) & 31) * 2;
            if (i & 0x800) {
                ciclos += 2;
                c.regs[rd] = ldh(e);
            } else {
                ciclos++;
                st16(e, c.regs[rd]);
            }
            break;
        }
        case ClasseThumb::Sp: {
            const uint32_t rd = (i >> 8) & 7, e = c.regs[13] + (i & 0xFF) * 4;
            if (i & 0x800) {
                ciclos += 2;
                c.regs[rd] = ld32(e);
            } else {
                ciclos++;
                st32(e, c.regs[rd]);
            }
            break;
        }
        case ClasseThumb::Endereco:
            c.regs[(i >> 8) & 7] = ((i & 0x800) ? c.regs[13] : ((pc + 4) & ~3u)) + (i & 0xFF) * 4;
            break;
        case ClasseThumb::SomaSp: {
            const uint32_t x = (i & 0x7F) * 4;
            c.regs[13] = (i & 0x80) ? c.regs[13] - x : c.regs[13] + x;
            break;
        }
        case ClasseThumb::PushPop: {
            const bool l = i & 0x800, extra = i & 0x100;
            uint32_t lista = i & 0xFF, n = 0;
            for (uint32_t r = 0; r < 8; r++) n += (lista >> r) & 1;
            if (extra) n++;
            if (n == 0) {  // lista vazia: o r15, andando 0x40
                if (l) {
                    ciclos += 2;
                    const uint32_t v = ler(c.regs[13] & ~3u, 32);
                    c.regs[13] += 0x40;
                    desviar(v);
                } else {
                    ciclos += 1;
                    c.regs[13] -= 0x40;
                    esc(c.regs[13] & ~3u, pc + 6, 32);
                }
                break;
            }
            if (l) {
                ciclos += n + 1;
                uint32_t e = c.regs[13];
                espera_bloco(e, n);
                for (uint32_t r = 0; r < 8; r++)
                    if ((lista >> r) & 1) {
                        c.regs[r] = b.ler(e & ~3u, 32);
                        e += 4;
                    }
                uint32_t alvo = 0;
                if (extra) {
                    alvo = b.ler(e & ~3u, 32);
                    e += 4;
                }
                c.regs[13] = e;
                if (extra) desviar(alvo);
            } else {
                ciclos += n;
                uint32_t e = c.regs[13] - n * 4;
                espera_bloco(e, n);
                c.regs[13] = e;
                for (uint32_t r = 0; r < 8; r++)
                    if ((lista >> r) & 1) {
                        b.esc(e & ~3u, c.regs[r], 32);
                        e += 4;
                    }
                if (extra) b.esc(e & ~3u, c.regs[14], 32);
            }
            break;
        }
        case ClasseThumb::Multiplo: {
            const uint32_t rb = (i >> 8) & 7, lista = i & 0xFF;
            uint32_t n = 0;
            for (uint32_t r = 0; r < 8; r++) n += (lista >> r) & 1;
            const uint32_t base = c.regs[rb];
            if (n == 0) {
                if (i & 0x800) {
                    ciclos += 2;
                    c.regs[rb] = base + 0x40;
                    desviar(ler(base & ~3u, 32));
                } else {
                    ciclos += 1;
                    esc(base & ~3u, pc + 6, 32);
                    c.regs[rb] = base + 0x40;
                }
                break;
            }
            const uint32_t novo = base + n * 4;
            uint32_t e = base;
            if (i & 0x800) {
                ciclos += n + 1;
                espera_bloco(e, n);
                c.regs[rb] = novo;
                for (uint32_t r = 0; r < 8; r++)
                    if ((lista >> r) & 1) {
                        c.regs[r] = b.ler(e & ~3u, 32);
                        e += 4;
                    }
            } else {
                ciclos += n;
                espera_bloco(e, n);
                bool primeiro = true;
                for (uint32_t r = 0; r < 8; r++)
                    if ((lista >> r) & 1) {
                        b.esc(e & ~3u, r == rb && !primeiro ? novo : c.regs[r], 32);
                        e += 4;
                        primeiro = false;
                    }
                c.regs[rb] = novo;
            }
            break;
        }
        case ClasseThumb::DesvioCond:
            if (condicao(c, (i >> 8) & 15)) desviar(pc + 4 + (uint32_t)((int32_t)(int8_t)(i & 0xFF) * 2));
            break;
        case ClasseThumb::Swi: excecao_em(ExcSwi); break;
        case ClasseThumb::Desvio: desviar(pc + 4 + (uint32_t)(((int32_t)(i << 21)) >> 20)); break;
        case ClasseThumb::BlPrefixo: c.regs[14] = pc + 4 + (uint32_t)(((int32_t)(i << 21)) >> 9); break;
        case ClasseThumb::BlSufixo: {
            const uint32_t alvo = c.regs[14] + (i & 0x7FF) * 2;
            c.regs[14] = (pc + 2) | 1;
            desviar(alvo);
            break;
        }
        default: excecao_em(ExcUnd); break;
    }
}

const char* kCond[] = {"eq", "ne", "cs", "cc", "mi", "pl", "vs", "vc", "hi", "ls", "ge", "lt", "gt", "le", "", "nv"};

}  // namespace

void Interpretador::passo(Contexto& ctx, Barramento& b) {
    const uint8_t* cod = nullptr;
    auto codigo = [&](uint32_t e) -> const uint8_t* {
        if (!mapa || mapa->codigo.empty()) return nullptr;
        e &= mapa->mascara_end();
        const uint8_t* p = mapa->codigo[e >> mapa->bits_pagina];
        return p ? p + (e & (mapa->tamanho_pagina() - 1)) : nullptr;
    };
    Cpu cpu(ctx, b);
    cod = codigo(cpu.pc);
    if (cpu.t) cpu.thumb(cod ? jit::ler_direto(cod, 2, 0) : b.ler(cpu.pc, 16));
    else cpu.arm(cod ? jit::ler_direto(cod, 4, 0) : b.ler(cpu.pc, 32));
    if (cpu.saltou && cpu.pc < kFimBios) {
        const bool dentro = cpu.prox < kFimBios;
        ctx.regs[EM_BIOS] = dentro;
        if (!dentro)
            if (const uint8_t* p = codigo((cpu.pc & ~3u) + 8)) ctx.regs[BIOS_ABERTA] = jit::ler_direto(p, 4, 0);
    }
    ctx.pc = cpu.prox | (cpu.t ? 1u : 0u);
}

bool Interpretador::iguais(const Contexto& a, const Contexto& b) const {
    if (a.pc != b.pc) return false;
    for (int r = 0; r < kRegsVisiveis; r++)
        if (r != 15 && a.regs[r] != b.regs[r]) return false;
    return true;
}

std::string Interpretador::registradores(const Contexto& c) const {
    char t[300];
    std::snprintf(t, sizeof t,
                  "r0=%08X r1=%08X r2=%08X r3=%08X r4=%08X r5=%08X r6=%08X r7=%08X r8=%08X r9=%08X r10=%08X "
                  "r11=%08X r12=%08X sp=%08X lr=%08X cpsr=%08X",
                  c.regs[0], c.regs[1], c.regs[2], c.regs[3], c.regs[4], c.regs[5], c.regs[6], c.regs[7], c.regs[8],
                  c.regs[9], c.regs[10], c.regs[11], c.regs[12], c.regs[13], c.regs[14], ler_cpsr(c));
    return t;
}

std::string desmontar_arm(uint32_t i, uint32_t pc) {
    static const char* nomes[] = {"bx", "mul", "mull", "swp", "ldrh/strh", "mrs", "msr", "dados", "indef",
                                  "ldr/str", "ldm/stm", "b", "swi"};
    char t[96];
    std::snprintf(t, sizeof t, "%08X: %08X  %s%s", pc, i, nomes[(int)classificar_arm(i)], kCond[i >> 28]);
    return t;
}

std::string desmontar_thumb(uint32_t i, uint32_t pc) {
    static const char* nomes[] = {"desloc", "add/sub", "imm", "alu", "alto/bx", "ldr pc", "ldr/str reg", "ldrh/sb reg",
                                  "ldr/str imm", "ldrh/strh imm", "ldr/str sp", "add end", "add sp", "push/pop",
                                  "ldmia/stmia", "b<cond>", "swi", "b", "bl (1)", "bl (2)", "indef"};
    char t[96];
    std::snprintf(t, sizeof t, "%08X: %04X      %s", pc, i & 0xFFFF, nomes[(int)classificar_thumb(i)]);
    return t;
}

std::string Interpretador::desmontar(uint32_t pc, Barramento& b) const {
    const uint32_t e = pc & ~1u;
    if (pc & 1) return desmontar_thumb(b.espiar(e) | b.espiar(e + 1) << 8, e);
    return desmontar_arm(b.espiar(e) | b.espiar(e + 1) << 8 | b.espiar(e + 2) << 16 | (uint32_t)b.espiar(e + 3) << 24, e);
}

}  // namespace rhemu::arm
