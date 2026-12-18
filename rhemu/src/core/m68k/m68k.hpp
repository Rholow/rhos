// RH-Emu — Motorola 68000 (Mega Drive) no tradutor universal (S4, D-77): registradores no Contexto,
// interrupções e as ajudas.
//
// Modelo:
//  * O comportamento de referência é o do Musashi (MIT, third_party/musashi), pela ponte em C (m68k_ponte.c):
//    os mesmos resultados, a mesma ordem de acessos e os mesmos ciclos (os ciclos-base vêm da tabela dele).
//  * Endereços de 24 bits, big-endian (Mapa::grande_endian). Acesso de 32 bits = dois de 16 (alto e baixo).
//  * A7 é a pilha ativa; OUTRO_SP guarda a outra (USP no supervisor, SSP no usuário). SR inteiro num registrador.
//  * Erro de endereço (acesso de 16/32 bits em endereço ímpar) fica fora do modelo, como no Musashi sem
//    M68K_EMULATE_ADDRESS_ERROR: o acesso acontece em bytes.
//  * O que o tradutor não traduz (exceções, BCD, MOVEP, RTE, STOP…) o executor roda pelo Musashi: o bloco
//    acaba antes da instrução e o tradutor devolve "nada" para ela.
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"
#include "../jit/referencia.hpp"

namespace rhemu::m68k {

enum Reg : uint16_t {
    D0 = 0,
    A0 = 8,
    A7 = 15,
    OUTRO_SP = 16,
    SR = 17,
    PARADO = 18,  // STOP
    kRegsVisiveis = 19,
};

enum AjudaM68k : uint16_t {
    AjSair = 0,
    AjDeslocarReg,  // (opcode, contagem): ASx/LSx/ROXx/ROx em Dn; muda Dn e SR; devolve os ciclos extras
    AjDeslocarMem,  // (opcode, valor de 16 bits): deslocamento de 1 na memória; muda SR; devolve o resultado
    AjCiclosMul,    // (1 = MULS, fonte de 16 bits): ciclos extras do MULU/MULS no 68000 (como no Musashi)
    kNumAjudas,
};

constexpr uint32_t XF = 0x10, NF = 0x08, ZF = 0x04, VF = 0x02, CF = 0x01;
constexpr uint32_t SF = 0x2000;

void instalar_ajudas(jit::Contexto& ctx);
// Reset: SR = $2700, SSP = long em 0, PC = long em 4 (lidos pelo barramento).
void reiniciar(jit::Contexto& c, jit::Barramento& b);
// Interrupção de nível `nivel` (1–7) com autovetor: confira nivel > máscara (ou 7) antes. Empilha PC e SR,
// supervisor, máscara = nivel, PC = vetor 24 + nivel. Soma os ciclos (44) e os devolve.
uint32_t interromper(jit::Contexto& c, jit::Barramento& b, uint32_t nivel);
inline bool aceita(const jit::Contexto& c, uint32_t nivel) {
    return nivel == 7 || nivel > ((c.regs[SR] >> 8) & 7);
}

}  // namespace rhemu::m68k
