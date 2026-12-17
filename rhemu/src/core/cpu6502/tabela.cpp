#include "tabela.hpp"

#include <initializer_list>

namespace rhemu::cpu6502 {

namespace {
void d(InfoOpcode* t, int op, Mn mn, Modo m, int c, bool p = false) { t[op] = InfoOpcode{mn, m, (uint8_t)c, p}; }
}  // namespace

Tabela6502::Tabela6502() {
    InfoOpcode* t = op;
    for (int i = 0; i < 256; i++) t[i] = InfoOpcode{};
    // Grupo cc=01 (ORA AND EOR ADC STA LDA CMP SBC): bbb = indx zp imm abs indy zpx absy absx.
    const Mn g1[8] = {Mn::Ora, Mn::And, Mn::Eor, Mn::Adc, Mn::Sta, Mn::Lda, Mn::Cmp, Mn::Sbc};
    const Modo m1[8] = {Modo::Indx, Modo::Zp, Modo::Imm, Modo::Abs, Modo::Indy, Modo::Zpx, Modo::Absy, Modo::Absx};
    const int c1[8] = {6, 3, 2, 4, 5, 4, 4, 4};
    for (int a = 0; a < 8; a++)
        for (int b = 0; b < 8; b++) {
            if (g1[a] == Mn::Sta && m1[b] == Modo::Imm) continue;
            const bool indexada = m1[b] == Modo::Indy || m1[b] == Modo::Absy || m1[b] == Modo::Absx;
            int c = c1[b];
            if (g1[a] == Mn::Sta && indexada) c++;
            d(t, (a << 5) | (b << 2) | 1, g1[a], m1[b], c, indexada && g1[a] != Mn::Sta);
        }
    // Deslocamentos e INC/DEC (RMW).
    const Mn rmw[6] = {Mn::Asl, Mn::Rol, Mn::Lsr, Mn::Ror, Mn::Dec, Mn::Inc};
    const int base[6] = {0x00, 0x20, 0x40, 0x60, 0xC0, 0xE0};
    for (int k = 0; k < 6; k++) {
        const int o = base[k];
        if (k < 4) d(t, o | 0x0A, rmw[k], Modo::Acc, 2);
        d(t, o | 0x06, rmw[k], Modo::Zp, 5);
        d(t, o | 0x16, rmw[k], Modo::Zpx, 6);
        d(t, o | 0x0E, rmw[k], Modo::Abs, 6);
        d(t, o | 0x1E, rmw[k], Modo::Absx, 7);
    }
    d(t, 0x90, Mn::Bcc, Modo::Rel, 2); d(t, 0xB0, Mn::Bcs, Modo::Rel, 2); d(t, 0xF0, Mn::Beq, Modo::Rel, 2);
    d(t, 0x30, Mn::Bmi, Modo::Rel, 2); d(t, 0xD0, Mn::Bne, Modo::Rel, 2); d(t, 0x10, Mn::Bpl, Modo::Rel, 2);
    d(t, 0x50, Mn::Bvc, Modo::Rel, 2); d(t, 0x70, Mn::Bvs, Modo::Rel, 2);
    d(t, 0x24, Mn::Bit, Modo::Zp, 3); d(t, 0x2C, Mn::Bit, Modo::Abs, 4);
    d(t, 0x00, Mn::Brk, Modo::Imp, 7);
    d(t, 0x18, Mn::Clc, Modo::Imp, 2); d(t, 0xD8, Mn::Cld, Modo::Imp, 2); d(t, 0x58, Mn::Cli, Modo::Imp, 2);
    d(t, 0xB8, Mn::Clv, Modo::Imp, 2);
    d(t, 0xE0, Mn::Cpx, Modo::Imm, 2); d(t, 0xE4, Mn::Cpx, Modo::Zp, 3); d(t, 0xEC, Mn::Cpx, Modo::Abs, 4);
    d(t, 0xC0, Mn::Cpy, Modo::Imm, 2); d(t, 0xC4, Mn::Cpy, Modo::Zp, 3); d(t, 0xCC, Mn::Cpy, Modo::Abs, 4);
    d(t, 0xCA, Mn::Dex, Modo::Imp, 2); d(t, 0x88, Mn::Dey, Modo::Imp, 2);
    d(t, 0xE8, Mn::Inx, Modo::Imp, 2); d(t, 0xC8, Mn::Iny, Modo::Imp, 2);
    d(t, 0x4C, Mn::Jmp, Modo::Abs, 3); d(t, 0x6C, Mn::Jmp, Modo::Ind, 5);
    d(t, 0x20, Mn::Jsr, Modo::Abs, 6);
    d(t, 0xA2, Mn::Ldx, Modo::Imm, 2); d(t, 0xA6, Mn::Ldx, Modo::Zp, 3); d(t, 0xB6, Mn::Ldx, Modo::Zpy, 4);
    d(t, 0xAE, Mn::Ldx, Modo::Abs, 4); d(t, 0xBE, Mn::Ldx, Modo::Absy, 4, true);
    d(t, 0xA0, Mn::Ldy, Modo::Imm, 2); d(t, 0xA4, Mn::Ldy, Modo::Zp, 3); d(t, 0xB4, Mn::Ldy, Modo::Zpx, 4);
    d(t, 0xAC, Mn::Ldy, Modo::Abs, 4); d(t, 0xBC, Mn::Ldy, Modo::Absx, 4, true);
    d(t, 0xEA, Mn::Nop, Modo::Imp, 2);
    d(t, 0x48, Mn::Pha, Modo::Imp, 3); d(t, 0x08, Mn::Php, Modo::Imp, 3);
    d(t, 0x68, Mn::Pla, Modo::Imp, 4); d(t, 0x28, Mn::Plp, Modo::Imp, 4);
    d(t, 0x40, Mn::Rti, Modo::Imp, 6); d(t, 0x60, Mn::Rts, Modo::Imp, 6);
    d(t, 0x38, Mn::Sec, Modo::Imp, 2); d(t, 0xF8, Mn::Sed, Modo::Imp, 2); d(t, 0x78, Mn::Sei, Modo::Imp, 2);
    d(t, 0x86, Mn::Stx, Modo::Zp, 3); d(t, 0x96, Mn::Stx, Modo::Zpy, 4); d(t, 0x8E, Mn::Stx, Modo::Abs, 4);
    d(t, 0x84, Mn::Sty, Modo::Zp, 3); d(t, 0x94, Mn::Sty, Modo::Zpx, 4); d(t, 0x8C, Mn::Sty, Modo::Abs, 4);
    d(t, 0xAA, Mn::Tax, Modo::Imp, 2); d(t, 0xA8, Mn::Tay, Modo::Imp, 2); d(t, 0xBA, Mn::Tsx, Modo::Imp, 2);
    d(t, 0x8A, Mn::Txa, Modo::Imp, 2); d(t, 0x9A, Mn::Txs, Modo::Imp, 2); d(t, 0x98, Mn::Tya, Modo::Imp, 2);

    // --- não oficiais estáveis ---
    for (int o : {0x1A, 0x3A, 0x5A, 0x7A, 0xDA, 0xFA}) d(t, o, Mn::Nop, Modo::Imp, 2);
    for (int o : {0x80, 0x82, 0x89, 0xC2, 0xE2}) d(t, o, Mn::Nop, Modo::Imm, 2);
    for (int o : {0x04, 0x44, 0x64}) d(t, o, Mn::Nop, Modo::Zp, 3);
    for (int o : {0x14, 0x34, 0x54, 0x74, 0xD4, 0xF4}) d(t, o, Mn::Nop, Modo::Zpx, 4);
    d(t, 0x0C, Mn::Nop, Modo::Abs, 4);
    for (int o : {0x1C, 0x3C, 0x5C, 0x7C, 0xDC, 0xFC}) d(t, o, Mn::Nop, Modo::Absx, 4, true);
    d(t, 0xA7, Mn::Lax, Modo::Zp, 3); d(t, 0xB7, Mn::Lax, Modo::Zpy, 4); d(t, 0xAF, Mn::Lax, Modo::Abs, 4);
    d(t, 0xBF, Mn::Lax, Modo::Absy, 4, true); d(t, 0xA3, Mn::Lax, Modo::Indx, 6); d(t, 0xB3, Mn::Lax, Modo::Indy, 5, true);
    d(t, 0x87, Mn::Sax, Modo::Zp, 3); d(t, 0x97, Mn::Sax, Modo::Zpy, 4); d(t, 0x8F, Mn::Sax, Modo::Abs, 4);
    d(t, 0x83, Mn::Sax, Modo::Indx, 6);
    d(t, 0xEB, Mn::Sbc, Modo::Imm, 2);
    // RMW combinados: mesmo padrão de endereços e ciclos.
    const Mn comb[6] = {Mn::Slo, Mn::Rla, Mn::Sre, Mn::Rra, Mn::Dcp, Mn::Isc};
    const int base_c[6] = {0x00, 0x20, 0x40, 0x60, 0xC0, 0xE0};
    for (int k = 0; k < 6; k++) {
        const int o = base_c[k];
        d(t, o | 0x07, comb[k], Modo::Zp, 5);
        d(t, o | 0x17, comb[k], Modo::Zpx, 6);
        d(t, o | 0x0F, comb[k], Modo::Abs, 6);
        d(t, o | 0x1F, comb[k], Modo::Absx, 7);
        d(t, o | 0x1B, comb[k], Modo::Absy, 7);
        d(t, o | 0x03, comb[k], Modo::Indx, 8);
        d(t, o | 0x13, comb[k], Modo::Indy, 8);
    }
    d(t, 0x0B, Mn::Anc, Modo::Imm, 2); d(t, 0x2B, Mn::Anc, Modo::Imm, 2);
    d(t, 0x4B, Mn::Alr, Modo::Imm, 2); d(t, 0x6B, Mn::Arr, Modo::Imm, 2);
    d(t, 0xCB, Mn::Axs, Modo::Imm, 2); d(t, 0xAB, Mn::Atx, Modo::Imm, 2);
    d(t, 0x9C, Mn::Sya, Modo::Absx, 5); d(t, 0x9E, Mn::Sxa, Modo::Absy, 5);
    // KIL (02, 12...) e os instáveis 8B, 93, 9B, 9F, BB ficam como Trava.
}

const Tabela6502 kTabela;

const char* nome(Mn mn) {
    static const char* const n[] = {
        "???", "ADC", "AND", "ASL", "BCC", "BCS", "BEQ", "BIT", "BMI", "BNE", "BPL", "BRK", "BVC", "BVS",
        "CLC", "CLD", "CLI", "CLV", "CMP", "CPX", "CPY", "DEC", "DEX", "DEY", "EOR", "INC", "INX", "INY",
        "JMP", "JSR", "LDA", "LDX", "LDY", "LSR", "NOP", "ORA", "PHA", "PHP", "PLA", "PLP", "ROL", "ROR",
        "RTI", "RTS", "SBC", "SEC", "SED", "SEI", "STA", "STX", "STY", "TAX", "TAY", "TSX", "TXA", "TXS",
        "TYA", "LAX", "SAX", "DCP", "ISC", "SLO", "RLA", "SRE", "RRA", "ANC", "ALR", "ARR", "AXS", "ATX",
        "SYA", "SXA"};
    return n[(int)mn];
}

}  // namespace rhemu::cpu6502
