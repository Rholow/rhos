// RH-Emu — MIPS Allegrex (CPU do PSP) no tradutor universal (S5): variante do tradutor MIPS com desvios "likely",
// as instruções de bits, a FPU de 32 bits e a VFPU. Registradores no Contexto e as ajudas comuns ao tradutor e à
// referência. Modelo em docs/decisoes.md (D-86):
//  * regs[0..31] = GPR, HI, LO, 32 da FPU, FCR31, 16 de controle da VFPU e 128 da VFPU, na numeração da instrução.
//  * Sem atraso de load; o delay slot roda dentro do bloco (e não roda no desvio "likely" que não é tomado).
//  * SYSCALL só anota o número e para a fatia: quem atende é o núcleo do sistema (HLE), entre fatias.
//  * Prefixos da VFPU (vpfxs/t/d) são resolvidos na tradução; o bloco que acabar com um prefixo pendente devolve o
//    controle ao executor, e o interpretador anda até ele ser usado.
//  * 1 ciclo por instrução, com custo fixo nas divisões e raízes.
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"

namespace rhemu::allegrex {

enum Reg : uint16_t {
    HI = 32, LO = 33,
    F0 = 34,          // 34–65: FPU
    FCOND = 66,       // bit 23 do FCR31, separado
    FCR31 = 67,       // o resto do FCR31
    PFX_SUJO = 68,    // 1 = há prefixo da VFPU pendente
    LLBIT = 69,
    ATRASO = 70, ATRASO_ALVO = 71,  // só a referência usa
    VCTRL = 72,       // 72–87: PFXS, PFXT, PFXD, CC, INF4, RSV5, RSV6, REV, RCX0–7
    PFXS = 72, PFXT = 73, PFXD = 74, VCC = 75,
    V0 = 96,          // 96–223: VFPU, índice = nº do registrador simples na instrução (7 bits)
    kRegsUsados = 224,
};
constexpr uint32_t kPfxPadrao = 0xE4;

enum Ajudas : uint16_t {
    AjSyscall = 0,  // (código, pc)
    AjBreak,        // (código, pc)
    AjDiv, AjDivu,
    AjBitrev, AjClz,
    AjVfpu,         // (instrução, 0): conta da VFPU sem memória
    AjParar,        // sai do código traduzido no fim do bloco
    AjCop0,         // (instrução, valor) -> valor
};

// Ganchos do sistema (Contexto::usuario aponta para isto, ou é nulo).
struct Ganchos {
    void* dono = nullptr;
    void (*syscall)(void* dono, uint32_t codigo) = nullptr;  // só anota e pede para o executor sair
    void (*parada)(void* dono, uint32_t codigo, uint32_t pc) = nullptr;  // BREAK
};

void instalar_ajudas(jit::Contexto& ctx);
void reiniciar(jit::Contexto& c, uint32_t pc);

inline uint32_t op_de(uint32_t i) { return i >> 26; }
inline uint32_t rs_de(uint32_t i) { return (i >> 21) & 31; }
inline uint32_t rt_de(uint32_t i) { return (i >> 16) & 31; }
inline uint32_t rd_de(uint32_t i) { return (i >> 11) & 31; }
inline uint32_t sa_de(uint32_t i) { return (i >> 6) & 31; }
inline uint32_t fn_de(uint32_t i) { return i & 63; }
inline uint32_t imm_s(uint32_t i) { return (uint32_t)(int32_t)(int16_t)(i & 0xFFFF); }
inline uint32_t imm_u(uint32_t i) { return i & 0xFFFF; }

// Modo da conta (Contexto::fp_modo) para um FCR31: os bits de arredondamento têm a mesma ordem.
inline uint32_t modo_fp(uint32_t fcr31) { return (fcr31 & 3) | (fcr31 >> 24 & 1) << 2; }

inline bool eh_desvio(uint32_t i) {
    const uint32_t op = op_de(i);
    if (op == 0) return fn_de(i) == 8 || fn_de(i) == 9;
    return op == 1 || (op >= 2 && op <= 7) || (op >= 0x14 && op <= 0x17) || ((op == 0x11 || op == 0x12) && rs_de(i) == 8);
}
inline uint32_t ciclos_de(uint32_t i) {
    const uint32_t op = op_de(i), fn = fn_de(i);
    if (op == 0 && (fn == 26 || fn == 27)) return 36;
    if (op == 0 && (fn == 24 || fn == 25 || fn == 28 || fn == 29 || fn == 46 || fn == 47)) return 2;
    if (op == 0x11 && rs_de(i) == 16 && (fn == 3 || fn == 4)) return 28;
    if (op == 0x18 && (i >> 23 & 7) == 7) return 14;
    return 1;
}

// ------------------------------------------------------------------ VFPU
inline uint32_t tam_vetor(uint32_t i) { return 1 + (i >> 7 & 1) + 2 * (i >> 15 & 1); }  // 1 a 4 elementos
void regs_vetor(uint8_t* r, uint32_t n, uint32_t v);        // n registradores do vetor v
void regs_matriz(uint8_t* r, uint32_t n, uint32_t m);       // r[coluna * 4 + linha]
extern const uint32_t kConstPrefixo[8];                     // constantes do vpfxs/vpfxt
extern const uint32_t kConstVcst[32];
// Conta da VFPU que não mexe na memória. Devolve false se a instrução não existe. Usa e limpa os prefixos.
bool vfpu(jit::Contexto& c, uint32_t i);
// A instrução usa (e limpa) os prefixos?
bool vfpu_come_prefixo(uint32_t i);
uint32_t meio_para_float(uint32_t h);
uint32_t float_para_meio(uint32_t f);

}  // namespace rhemu::allegrex
