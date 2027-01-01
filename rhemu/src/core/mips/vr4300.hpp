// RH-Emu — NEC VR4300 (CPU do Nintendo 64) no tradutor universal (S5, D-93): variante MIPS III de 64 bits.
//  * Cada registrador de 64 bits são duas palavras do Contexto. As contas de 32 bits (quase todas nos jogos) saem
//    direto na IR e estendem o sinal na palavra de cima; o otimizador tira o que ninguém lê.
//  * FPU: contas de 32 bits na IR, as de 64 por ajuda. O FR do Status (16 pares ou 32 registradores) vai no bit 1 do PC.
//  * PC com o bit 0 = "o interpretador faz a próxima": sai do bloco quando a FPU está desligada no Status.
//  * TLB, contador e interrupções são do console, pelos Ganchos. A falta na TLB (com o ASID) e o endereço desalinhado viram
//    exceção (D-385): o tradutor confere antes de cada acesso o que ainda não sabe da base e, se algo estiver errado, passa a
//    instrução para o interpretador.
//  * 1 ciclo por instrução, mais o custo fixo das contas longas. O contador anda a cada 2 ciclos.
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"
#include "r3000.hpp"

namespace rhemu::vr4300 {
using mips::fn_de;
using mips::imm_s;
using mips::imm_u;
using mips::op_de;
using mips::rd_de;
using mips::rs_de;
using mips::rt_de;
using mips::sa_de;

enum Reg : uint16_t {
    ALTO = 32,                    // palavra de cima de cada registrador
    HI = 64, LO = 66,             // baixo, alto
    C0 = 68,                      // COP0, 32 palavras
    FPR = 100,                    // 32 pares: baixo, alto
    FCR31 = 164, LL = 165, ATRASO = 166, ATRASO_ALVO = 167,
    CONTA_BASE = 168,             // ciclos na última vez que o contador foi acertado
    kRegsUsados = 169,
};
constexpr uint32_t C0Index = 0, C0Random = 1, C0BadVAddr = 8, C0Count = 9, C0EntryHi = 10, C0Compare = 11, C0Status = 12, C0Cause = 13, C0EPC = 14, C0PRId = 15, C0Config = 16, C0ErrorEPC = 30;
constexpr uint32_t kStEXL = 2, kStERL = 4, kStBEV = 1u << 22, kStFR = 1u << 26, kStCU1 = 1u << 29;
constexpr uint32_t kPcInterp = 1, kPcFR = 2;

enum Excecao : uint32_t { ExcInt = 0, ExcAdEL = 4, ExcAdES = 5, ExcSys = 8, ExcBp = 9, ExcRI = 10, ExcCpU = 11, ExcOv = 12, ExcTr = 13 };
enum Ajudas : uint16_t {
    AjExcecao = 0,  // (código | bd << 8 | cop << 9, pc) -> vetor
    AjSeExcecao,    // (condição, pc / 4 * 4 | bd | 2 = trap) -> vetor, ou 0 se a condição for 0
    AjMfc0, AjMtc0,
    AjEret,         // () -> destino
    AjTlb,          // (função)
    AjLongo,        // (instrução): conta de 64 bits
    AjFp,           // (instrução): conta da FPU que não sai na IR
    AjCtc1,         // (valor)
};
struct Ganchos {
    void* dono = nullptr;
    void (*tlb)(void* dono, jit::Contexto& c, uint32_t funcao) = nullptr;       // 1 TLBR, 2 TLBWI, 6 TLBWR, 8 TLBP
    void (*mudou)(void* dono, uint32_t reg) = nullptr;        // MTC0, ou ERET (reg = Status)
    // Memória fora de KSEG0/KSEG1: verdadeiro = falta na TLB (a exceção já entrou nos registradores; `vetor` é o destino).
    bool (*falta)(void* dono, jit::Contexto& c, uint32_t end, uint32_t pc, bool escreve, bool no_slot, uint32_t& vetor) = nullptr;
    uint32_t desl_conta = 1;                                  // o Count anda a cada 1 << desl_conta ciclos do Contexto
    uint32_t conta_meios = 0;                                 // D-477: se não for 0, o Count anda tantos meios por ciclo do Contexto
};
void instalar_ajudas(jit::Contexto& c);
void reiniciar(jit::Contexto& c, uint32_t pc);
uint32_t entrar_excecao(jit::Contexto& c, uint32_t codigo, uint32_t pc, bool bd, uint32_t cop = 0);
uint32_t endereco_errado(jit::Contexto& c, uint32_t end, uint32_t pc, bool escreve, bool no_slot);   // desalinhado -> vetor
bool interromper_se_preciso(jit::Contexto& c);  // entre fatias
uint32_t contador(jit::Contexto& c);            // acerta e devolve o Count
uint32_t falta_contar(const jit::Contexto& c, uint32_t& ciclos);   // quanto o Count tem a andar, e de quantos ciclos isso sai
void conta_fp(jit::Contexto& c, uint32_t i);    // qualquer conta da FPU (COP1 com formato), pela instrução
inline uint32_t modo_pc(uint32_t status) { return status >> 25 & kPcFR; }
inline uint32_t modo_fp(uint32_t fcr31) { return (fcr31 & 3) | (fcr31 >> 24 & 1) << 2; }
// Palavra do registrador `k` da FPU (de 32 bits) com e sem FR; o de 64 bits é sempre um par.
inline uint32_t f32(uint32_t k, bool fr) { return fr ? FPR + 2 * k : FPR + 2 * (k & 30) + (k & 1); }
inline uint32_t f64(uint32_t k, bool fr) { return FPR + 2 * (fr ? k : k & 30); }

inline bool eh_desvio(uint32_t i) {
    const uint32_t op = op_de(i);
    if (op == 0) return fn_de(i) == 8 || fn_de(i) == 9;
    return (op == 1 && (rt_de(i) & 0x0C) == 0) || (op >= 2 && op <= 7) || (op >= 0x14 && op <= 0x17) || (op == 0x11 && rs_de(i) == 8);
}
inline bool usa_cop1(uint32_t i) {
    const uint32_t op = op_de(i);
    return op == 0x11 || op == 0x31 || op == 0x35 || op == 0x39 || op == 0x3D;
}
inline bool eh_memoria(uint32_t i) {
    const uint32_t op = op_de(i);
    return op == 0x1A || op == 0x1B || (op >= 0x20 && op != 0x2F && op != 0x32 && op != 0x33 && op != 0x36 && op != 0x3A && op != 0x3B && op != 0x3E);
}
// Bits do endereço que têm de ser zero no acesso (LWL, SWR e parecidas aceitam qualquer um).
inline uint32_t alinhamento(uint32_t i) {
    switch (op_de(i)) {
        case 0x21: case 0x25: case 0x29: return 1;
        case 0x23: case 0x27: case 0x2B: case 0x30: case 0x31: case 0x38: case 0x39: return 3;
        case 0x34: case 0x35: case 0x37: case 0x3C: case 0x3D: case 0x3F: return 7;
        default: return 0;
    }
}
inline bool escreve_memoria(uint32_t i) { return (op_de(i) & 0x38) == 0x28 || (op_de(i) & 0x38) == 0x38; }
inline uint32_t ciclos_de(uint32_t i) {
    if (op_de(i) == 0) switch (fn_de(i)) {
        case 0x18: case 0x19: return 5;
        case 0x1A: case 0x1B: return 37;
        case 0x1C: case 0x1D: return 8;
        case 0x1E: case 0x1F: return 69;
        default: return 1;
    }
    if (op_de(i) == 0x11 && rs_de(i) >= 16) {
        const bool d = rs_de(i) == 17;
        switch (fn_de(i)) {
            case 0: case 1: return 3;
            case 2: return d ? 8 : 5;
            case 3: case 4: return d ? 58 : 29;
            default: return fn_de(i) >= 8 && fn_de(i) < 48 ? 5 : 1;
        }
    }
    return 1;
}
}  // namespace rhemu::vr4300
