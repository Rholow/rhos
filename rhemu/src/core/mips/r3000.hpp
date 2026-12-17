// RH-Emu — MIPS R3000A (CPU do PS1) no tradutor universal (S4): registradores no Contexto, COP0, exceções
// e as ajudas comuns ao tradutor e ao interpretador de referência. O GTE (COP2) mora em Contexto::extra.
//
// Modelo (D-71):
//  * regs[0..31] = GPR (r0 sempre 0), 32 = HI, 33 = LO, 34–37 = COP0 SR, CAUSE, EPC, BADV.
//  * Atraso de desvio: a instrução do "delay slot" roda dentro do bloco, antes da saída.
//  * Atraso de load: exato dentro do bloco; o bloco nunca termina com um load pendente, menos no "delay
//    slot" de um desvio, onde o valor entra no fim do slot (o interpretador faz igual).
//  * Exceções de endereço de dados desalinhado não são emuladas (os jogos não as usam); estouro do
//    ADD/ADDI/SUB, SYSCALL, BREAK, instrução reservada e busca em endereço desalinhado são.
//  * 1 ciclo por instrução (o PS1 calibra o resto pelo relógio do console).
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"

namespace rhemu::mips {

enum Reg : uint16_t {
    HI = 32, LO = 33, SR = 34, CAUSE = 35, EPC = 36, BADV = 37,
    // Só o interpretador de referência usa (o tradutor deixa sempre em 0 no fim do bloco):
    PEND_REG = 38, PEND_VAL = 39, ATRASO = 40, ATRASO_ALVO = 41,
    kRegsVisiveis = 38,
};

enum Excecao : uint32_t { ExcInt = 0, ExcAdEL = 4, ExcAdES = 5, ExcSyscall = 8, ExcBreak = 9, ExcRI = 10, ExcCpU = 11, ExcOv = 12 };

enum AjudaR3000 : uint16_t {
    AjExcecao = 0,  // (codigo | bd << 8 | cop << 9, pc) -> vetor
    AjOverflow,     // (ov, pc | bd) -> vetor se ov, senão 0
    AjMfc0,         // (reg, 0) -> valor
    AjMtc0,         // (reg, valor)
    AjRfe,
    AjDiv,          // (rs, rt): HI/LO
    AjDivu,
    AjCop2,         // (comando)
    AjMfc2,         // (reg) -> valor
    AjCfc2,
    AjMtc2,         // (reg, valor)
    AjCtc2,
    kNumAjudas,
};

// Ganchos do console (Contexto::usuario aponta para isto, ou é nulo).
struct Ganchos {
    void* dono = nullptr;
    void (*isolar_cache)(void* dono, bool isolada) = nullptr;  // SR.IsC (bit 16)
};

void instalar_ajudas(jit::Contexto& ctx);
// Entra na exceção: EPC, CAUSE (código, BD), pilha de modo do SR; devolve o vetor. `pc` é o da instrução
// que causou; `bd` = estava no delay slot (EPC = pc - 4).
uint32_t entrar_excecao(jit::Contexto& c, uint32_t codigo, uint32_t pc, bool bd, uint32_t cop = 0);
// Interrupção (SR.IEc e SR.IM & CAUSE.IP): entra na exceção em ctx.pc e devolve true.
bool interromper_se_preciso(jit::Contexto& c);
uint32_t ler_cop0(const jit::Contexto& c, uint32_t r);
void esc_cop0(jit::Contexto& c, uint32_t r, uint32_t v);
void reiniciar(jit::Contexto& c, uint32_t pc = 0xBFC00000u);

// Campos de uma instrução.
inline uint32_t op_de(uint32_t i) { return i >> 26; }
inline uint32_t rs_de(uint32_t i) { return (i >> 21) & 31; }
inline uint32_t rt_de(uint32_t i) { return (i >> 16) & 31; }
inline uint32_t rd_de(uint32_t i) { return (i >> 11) & 31; }
inline uint32_t sa_de(uint32_t i) { return (i >> 6) & 31; }
inline uint32_t fn_de(uint32_t i) { return i & 63; }
inline uint32_t imm_s(uint32_t i) { return (uint32_t)(int32_t)(int16_t)(i & 0xFFFF); }
inline uint32_t imm_u(uint32_t i) { return i & 0xFFFF; }

}  // namespace rhemu::mips
