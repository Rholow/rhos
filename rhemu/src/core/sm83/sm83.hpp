// RH-Emu — Sharp SM83 (LR35902: Game Boy e Game Boy Color) no tradutor universal (S4, D-76):
// registradores no Contexto, interrupções e as ajudas.
//
// Modelo:
//  * Ciclos em T-states (4 por ciclo de máquina), na velocidade normal; o Color em velocidade dupla conta igual
//    e o console divide o tempo do vídeo e do som.
//  * Memória de 16 bits. Os registradores de E/S ($FF00–$FF7F) são do console (chip_ler/chip_esc).
//  * F guarda só os 4 bits de cima (Z N H C); os de baixo são sempre 0.
//  * EI liga o IME depois da instrução seguinte: EI marca EI = 1 e fecha o bloco; no começo da instrução seguinte
//    IME |= EI e EI = 0 (o tradutor faz isso no começo de cada bloco, o interpretador em cada passo). O console só
//    atende interrupção entre fatias e olha o IME.
//  * HALT anda o PC para a instrução seguinte, marca HALT e termina o rodar() (Executor::sair); STOP faz o mesmo
//    com PARADO = 1 (o console troca a velocidade do Color ou espera o controle). Opcode inválido trava a CPU:
//    PARADO = 2 e o PC fica nele.
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"
#include "../jit/referencia.hpp"

namespace rhemu::sm83 {

enum Reg : uint16_t {
    A = 0, F = 1, B = 2, C = 3, D = 4, E = 5, H = 6, L = 7,
    SP = 8,
    IME = 9,
    EI = 10,      // EI na instrução anterior: o IME liga no começo da próxima
    HALT = 11,
    PARADO = 12,  // 1 = STOP, 2 = travado (opcode inválido)
    kRegsVisiveis = 13,
};

enum AjudaSm83 : uint16_t {
    AjSair = 0,  // HALT, STOP, opcode inválido: termina o rodar()
    kNumAjudas,
};

constexpr uint32_t ZF = 0x80, NF = 0x40, HF = 0x20, CF = 0x10;

void instalar_ajudas(jit::Contexto& ctx);
// Estado depois da ROM de boot do DMG (A=01 F=B0 BC=0013 DE=00D8 HL=014D SP=FFFE PC=0100); `cor` = Game Boy
// Color (A=11 F=80 BC=0000 DE=FF56 HL=000D).
void reiniciar(jit::Contexto& c, bool cor);
// Entra na interrupção `bit` (0 V-Blank … 4 controle): IME = 0, empilha o PC pelo barramento, PC = $40 + 8·bit,
// 20 ciclos. Quem chama confere IME e IE & IF e zera o bit do IF.
uint32_t interromper(jit::Contexto& c, jit::Barramento& b, uint32_t bit);
// Sai do HALT sem atender (IME = 0 e IE & IF != 0).
inline void acordar(jit::Contexto& c) { c.regs[HALT] = 0; }

}  // namespace rhemu::sm83
