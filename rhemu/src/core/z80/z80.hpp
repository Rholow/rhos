// RH-Emu — Zilog Z80 (Master System, Game Gear, som do Mega Drive) no tradutor universal (S4, D-75):
// registradores no Contexto, interrupções e as ajudas.
//
// Modelo:
//  * O comportamento de referência é o z80.h do floooh/chips (zlib, third_party/chips): o interpretador de
//    referência é ele mesmo, por uma ponte em C (z80_ponte.c), ciclo a ciclo; o tradutor gera a IR com as mesmas
//    contas de flags (inclusive X/Y e o MEMPTR, "WZ") e os mesmos T-states por instrução.
//  * Memória de 16 bits; as portas de E/S ficam no mesmo mapa, em 0x10000 + porta (16 bits, como no barramento
//    do Z80): o console trata as duas no chip_ler/chip_esc e o modo de comparação grava as duas.
//  * R: contador livre (R) e o bit 7 (R7) separados; o valor visível é R7 | (R & 0x7F).
//  * HALT deixa o PC na própria instrução, marca HALT e termina o rodar() (Executor::sair); a interrupção
//    (interromper) volta para a instrução seguinte.
//  * EI marca EI = 1 até a instrução seguinte: o console não aceita IRQ logo depois do EI.
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"
#include "../jit/referencia.hpp"

namespace rhemu::z80 {

enum Reg : uint16_t {
    A = 0, F = 1, B = 2, C = 3, D = 4, E = 5, H = 6, L = 7,
    IX = 8, IY = 9, SP = 10, I = 11,
    R = 12, R7 = 13,                // R = contador (7 bits de baixo valem), R7 = bit 7
    AF2 = 14, BC2 = 15, DE2 = 16, HL2 = 17,
    WZ = 18, IM = 19, IFF1 = 20, IFF2 = 21,
    EI = 22,                        // a última instrução foi EI
    HALT = 23,
    kRegsVisiveis = 24,
};

enum AjudaZ80 : uint16_t {
    AjSair = 0,  // HALT: termina o rodar()
    kNumAjudas,
};

constexpr uint32_t kPortas = 0x10000;  // endereço da porta 0 no mapa

inline uint32_t ler_r(const jit::Contexto& c) { return (c.regs[R7] & 0x80) | (c.regs[R] & 0x7F); }

void instalar_ajudas(jit::Contexto& ctx);
// Estado de quando a CPU liga (registradores em $FF como no hardware de verdade, PC = 0, IM 0, sem interrupção).
void reiniciar(jit::Contexto& c);
// NMI (nmi = true) ou INT (IM 0/1: RST $38; IM 2: vetor I << 8 | dado). Confira IFF1 e EI antes de chamar a
// INT. Empilha o PC pelo barramento, soma os ciclos em c.ciclos e devolve quantos foram.
uint32_t interromper(jit::Contexto& c, jit::Barramento& b, bool nmi, uint8_t dado = 0xFF);
// INT pode entrar agora?
inline bool aceita_int(const jit::Contexto& c) { return c.regs[IFF1] && !c.regs[EI]; }

}  // namespace rhemu::z80
