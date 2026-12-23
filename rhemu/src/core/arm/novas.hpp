// RH-Emu — o que o ARMv5TE (ARM946E-S do DS) e o ARMv6K com VFPv2 (ARM11 do 3DS) têm a mais que o ARM7TDMI (S5, D-94).
// A decodificação e as contas raras (saturação, contas em paralelo, double) são comuns ao tradutor e à referência; quem
// diz se estão certas é o gabarito do qemu (tests/dados/arm-ouro.c).
//  * v5: carga no r15 troca de estado; CLZ, BLX, QADD, SMLAxy, LDRD, CP15 pelo console.
//  * v6: acesso desalinhado de verdade, contas em paralelo com os bits GE, LDREX/STREX (pelo interpretador), VFP.
//    O SWI só anota o número: quem atende é o sistema do console em HLE (como no PSP).
//  * Fora: modo vetorial do VFP (LEN e STRIDE do FPSCR) e ordem de bytes trocada (SETEND BE).
#pragma once
#include "arm7.hpp"

namespace rhemu::arm {

enum class Variante : uint8_t { V4T = 4, V5TE = 5, V6K = 6 };

enum RegNovo : uint16_t {
    VETOR = 50,       // base dos vetores de exceção (CP15)
    CPSR_MAIS = 51,   // bits do CPSR que existem além dos 8 de baixo e das 4 flags
    SVC_NUM = 52,     // v6: número do SWI + 1, à espera do sistema
    EXCL = 53,        // LDREX em aberto
    FPSCR = 54,
    S0 = 56,          // 56–87: S0–S31 (D0 = S0 e S1)
    kRegsNovos = 88,
};
constexpr uint32_t Q_BIT = 1u << 27;

enum AjudaNova : uint16_t {
    AjMidia = kNumAjudas,  // (instrução): inteiros raros
    AjVfp,                 // (instrução): conta do VFP
    AjFpscr,               // (valor)
    AjCopLer,              // (instrução) -> valor
    AjCopEsc,              // (instrução, valor)
};
struct Ganchos {
    void* dono = nullptr;
    uint32_t (*ler)(void* dono, uint32_t instrucao) = nullptr;                // MRC
    void (*esc)(void* dono, uint32_t instrucao, uint32_t valor) = nullptr;    // MCR
};

enum class Nova : uint8_t {
    Nenhuma, Nada, BlxImm, BlxReg, Midia, MulMeia, Estende, Rev, Rev16, Revsh, SmMul, LdrD, StrD, Cps, SoRef, Cop, Swi,
    VfpConta, VfpMemUm, VfpMemVarios, VfpDois, VfpReg, Indefinida,
};
Nova decodificar(uint32_t i, Variante v);
enum class NovaT : uint8_t { Nenhuma, BlxSufixo, BlxReg, Estende, Rev, Rev16, Revsh, Cps, Nada, Swi };
NovaT decodificar_thumb(uint32_t i, Variante v);

void midia(jit::Contexto& c, uint32_t i);
void vfp(jit::Contexto& c, uint32_t i);
void por_fpscr(jit::Contexto& c, uint32_t v);
void instalar_novas(jit::Contexto& c);
void reiniciar(jit::Contexto& c, uint32_t pc, Variante v);
inline uint32_t modo_fp(uint32_t fpscr) {  // RN, RP, RM, RZ -> perto, zero, +inf, -inf
    return (0x1320u >> (fpscr >> 20 & 12) & 3) | (fpscr >> 24 & 1) << 2;
}
// Registradores do VFP na instrução: simples (4 bits + 1) e duplos.
inline uint32_t vs(uint32_t i, int alto, int baixo) { return S0 + ((i >> alto & 15) << 1 | (i >> baixo & 1)); }
inline uint32_t vd(uint32_t i, int alto) { return S0 + 2 * (i >> alto & 15); }

}  // namespace rhemu::arm
