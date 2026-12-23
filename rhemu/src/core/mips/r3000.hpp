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
//  * 1 ciclo por instrução, mais um custo fixo por instrução (custo_extra: MULT, DIV, GTE e código fora do cache) e
//    o da leitura da memória, por região (Contexto::espera, linha EspCarga, preenchida pelo console).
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

// Linhas de Contexto::espera.
enum Espera : uint16_t { EspCarga = 0 };

// Ganchos do console (Contexto::usuario aponta para isto, ou é nulo).
struct Ganchos {
    void* dono = nullptr;
    void (*isolar_cache)(void* dono, bool isolada) = nullptr;  // SR.IsC (bit 16)
    void (*interrupcao)(void* dono) = nullptr;  // MTC0 ou RFE deixou passar uma interrupção que já estava pedida
    // S6: SYSCALL dentro de uma importação do IOP. true = o console atende entre fatias e o PC fica na instrução.
    bool (*chamada)(void* dono, uint32_t pc) = nullptr;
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

// Ciclos além de 1. MULT, DIV e GTE andam junto com a CPU no console e ela só espera se pedir o resultado cedo; aqui
// a espera vai toda na instrução, com um pequeno desconto. Código em KSEG1 (sem cache) busca cada instrução na
// memória: 25 ciclos na BIOS, 5 na RAM.
inline uint32_t custo_extra(uint32_t i, uint32_t pc) {
    static constexpr uint8_t kGte[64] = {
        16, 15, 13, 12, 5, 18, 8, 7, 6, 5, 19, 18, 6, 5, 19, 18, 8, 8, 8, 19, 13, 8, 44, 31, 17, 13, 8, 17, 11, 5, 14, 8,
        30, 17, 15, 14, 12, 8, 6, 5, 5, 8, 17, 13, 8, 5, 6, 18, 23, 22, 20, 19, 17, 16, 14, 13, 11, 7, 6, 5, 18, 5, 5, 39};
    uint32_t c = 0;
    if ((pc >> 29) == 5) c = (pc & 0x1FFFFFFF) >= 0x1F000000 ? 24 : 4;
    if (op_de(i) == 0) {
        if ((fn_de(i) & 0x3E) == 0x18) c += 5;
        if ((fn_de(i) & 0x3E) == 0x1A) c += 28;
    } else if (op_de(i) == 0x12 && (i >> 25 & 1)) {
        c += kGte[i & 63] - 3u;
    } else if ((op_de(i) & 0x38) == 0x28 || op_de(i) == 0x3A) {
        c += 1;  // a fila de escrita segura as próximas leituras da RAM
    }
    return c;
}
inline bool eh_carga(uint32_t i) { return (op_de(i) >= 0x20 && op_de(i) <= 0x26) || op_de(i) == 0x32; }

}  // namespace rhemu::mips
