// RH-Emu — tabela de opcodes do 6502 (oficiais + não oficiais estáveis), usada pelo tradutor e pelo
// interpretador de referência. Ciclos conferidos com o nestest.log e o instr_test-v5 (docs/decisoes.md,
// D-51 e D-52).
#pragma once
#include <cstdint>

namespace rhemu::cpu6502 {

enum class Modo : uint8_t { Imp, Acc, Imm, Zp, Zpx, Zpy, Abs, Absx, Absy, Indx, Indy, Ind, Rel };

enum class Mn : uint8_t {
    Trava,  // KIL e os instáveis sem comportamento definido: a CPU para no lugar
    Adc, And, Asl, Bcc, Bcs, Beq, Bit, Bmi, Bne, Bpl, Brk, Bvc, Bvs, Clc, Cld, Cli, Clv, Cmp, Cpx,
    Cpy, Dec, Dex, Dey, Eor, Inc, Inx, Iny, Jmp, Jsr, Lda, Ldx, Ldy, Lsr, Nop, Ora, Pha, Php, Pla, Plp,
    Rol, Ror, Rti, Rts, Sbc, Sec, Sed, Sei, Sta, Stx, Sty, Tax, Tay, Tsx, Txa, Txs, Tya,
    // não oficiais
    Lax, Sax, Dcp, Isc, Slo, Rla, Sre, Rra, Anc, Alr, Arr, Axs, Atx, Sya, Sxa,
};

struct InfoOpcode {
    Mn mn = Mn::Trava;
    Modo modo = Modo::Imp;
    uint8_t ciclos = 2;
    bool pagina = false;  // +1 ciclo se o índice cruzar página (leituras indexadas)
};

struct Tabela6502 {
    InfoOpcode op[256];
    Tabela6502();
};
extern const Tabela6502 kTabela;

inline int tamanho(Modo m) {
    switch (m) {
        case Modo::Imp: case Modo::Acc: return 1;
        case Modo::Abs: case Modo::Absx: case Modo::Absy: case Modo::Ind: return 3;
        default: return 2;
    }
}

const char* nome(Mn mn);

// Registradores do 6502 em Contexto::regs (os mesmos no tradutor e no interpretador).
// N e Z são preguiçosos (D-46): N = bit 7 de RN; Z = 1 se (RZ & 0xFF) == 0.
enum Reg : uint16_t { A = 0, X, Y, S, C, V, D, I, RN, RZ, kRegs };

}  // namespace rhemu::cpu6502
