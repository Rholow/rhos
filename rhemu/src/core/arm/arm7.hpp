// RH-Emu — ARM7TDMI (CPU do GBA) no tradutor universal (S4): registradores e bancos no Contexto, CPSR/SPSR,
// exceções e as ajudas comuns ao tradutor e ao interpretador de referência.
//
// Modelo (D-72):
//  * regs[0..14] = r0–r14 do modo atual; o r15 é o Contexto::pc. No estado Thumb o pc vai como endereço|1
//    (as instruções Thumb são de 2 bytes, então o bit 0 sobra), no ARM como o endereço (múltiplo de 4).
//  * Flags N, Z, C, V em registradores separados (0 ou 1): a condição de cada instrução sai barata na IR.
//    O resto do CPSR (modo, T, F, I e os bits reservados) fica em CTRL.
//  * Bancos: r8–r14 de cada modo guardados em regs[21..42] (o modo atual fica em r8–r14); SPSRs em 43..47.
//    A troca de modo passa sempre por ajuda (MSR, exceção, retorno com S, LDM com ^).
//  * Ciclos fixos por instrução (sem estados de espera da memória: o console soma os dele), iguais no
//    tradutor e na referência: 1 por instrução; +1 deslocamento por registrador; +2 load; +1 store;
//    LDM n+1, STM n; MUL +1, MLA +2, MULL +2, MLAL +3; SWP +3; PC escrito (desvio tomado) +2.
//  * O MSR não muda o bit T (o manual proíbe); o resto do CPSR muda, com a troca de banco.
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"

namespace rhemu::arm {

enum Reg : uint16_t {
    FN = 16, FZ = 17, FC = 18, FV = 19,
    CTRL = 20,        // CPSR sem as flags: bits 0–7 (os reservados, 8–27, leem 0)
    B_USR = 21,       // r8–r14 do usr/sys: 21..27 (r8–r12 de todo modo menos o FIQ)
    B_FIQ = 28,       // r8–r14 do FIQ: 28..34
    B_SVC = 35, B_ABT = 37, B_IRQ = 39, B_UND = 41,  // r13, r14
    SPSR_FIQ = 43, SPSR_SVC = 44, SPSR_ABT = 45, SPSR_IRQ = 46, SPSR_UND = 47,
    // S4b: a BIOS do GBA só se deixa ler por ela mesma. EM_BIOS = 1 enquanto o código dela roda; fora dela, a leitura
    // da área devolve BIOS_ABERTA, a última palavra que ela buscou (o console cuida disso nas leituras de 0–3FFF).
    EM_BIOS = 48, BIOS_ABERTA = 49,
    kRegsVisiveis = 50,
};

constexpr uint32_t M_USR = 0x10, M_FIQ = 0x11, M_IRQ = 0x12, M_SVC = 0x13, M_ABT = 0x17, M_UND = 0x1B, M_SYS = 0x1F;
constexpr uint32_t T_BIT = 0x20, F_BIT = 0x40, I_BIT = 0x80;

// S4b: linhas de Contexto::espera (tudo zero = sem esperas). São os ciclos além de 1 por acesso, pela região. As de
// "ROM" valem para o código que roda no cartucho e já somam a busca seguinte, que perde a sequência (ou, com o
// prefetch ligado, sai de graça).
enum Espera : uint16_t {
    EspDado16 = 0, EspDado32, EspSeq32,  // LDRB/LDRH/STR… ; LDR/STR e o 1º do LDM/STM; os outros do LDM/STM
    EspRom16, EspRom32,
    EspBusca16, EspBusca32,              // cada instrução Thumb e ARM
    EspSalto16, EspSalto32,              // desvio tomado, pela região do destino
};
// Regiões em que buscar código não tem espera nenhuma (BIOS e IWRAM).
inline bool regiao_rapida(uint32_t end) { return ((end >> 24) & 15) == 0 || ((end >> 24) & 15) == 3; }
inline bool regiao_rom(uint32_t end) { return ((end >> 24) & 15) >= 8; }
constexpr uint32_t kFimBios = 0x4000;

enum AjudaArm : uint16_t {
    AjExcecao = 0,  // (tipo, endereço de volta) -> vetor
    AjLerCpsr,      // () -> CPSR
    AjEscCpsr,      // (valor, máscara)
    AjLerSpsr,      // () -> SPSR do modo (usr/sys: CPSR)
    AjEscSpsr,      // (valor, máscara)
    AjRestaurar,    // CPSR = SPSR -> bit T (0/1)
    AjLerUsr,       // (r) -> registrador r (8..14) do banco do usuário
    AjEscUsr,       // (r, valor)
    kNumAjudas,
};
enum TipoExc : uint32_t { ExcSwi = 0, ExcUnd = 1, ExcIrq = 2, ExcFiq = 3 };

void instalar_ajudas(jit::Contexto& ctx);
uint32_t ler_cpsr(const jit::Contexto& c);
void esc_cpsr(jit::Contexto& c, uint32_t v, uint32_t mascara);
uint32_t ler_spsr(const jit::Contexto& c);
void esc_spsr(jit::Contexto& c, uint32_t v, uint32_t mascara);
uint32_t restaurar(jit::Contexto& c);  // CPSR = SPSR; devolve o bit T
uint32_t ler_usr(const jit::Contexto& c, uint32_t r);
void esc_usr(jit::Contexto& c, uint32_t r, uint32_t v);
// Entra na exceção e devolve o vetor. `volta` = valor do r14 do novo modo.
uint32_t excecao(jit::Contexto& c, uint32_t tipo, uint32_t volta);
// IRQ (se o bit I estiver livre): entra na exceção em ctx.pc e devolve true.
bool interromper(jit::Contexto& c);
// Estado depois do reset (sem BIOS: modo sistema e pilhas do GBA, se `gba`).
void reiniciar(jit::Contexto& c, uint32_t pc, bool gba_sem_bios);
inline bool thumb(const jit::Contexto& c) { return c.regs[CTRL] & T_BIT; }
// Condição (bits 31–28) com as flags do contexto.
bool condicao(const jit::Contexto& c, uint32_t cond);

// Classe de cada instrução (a decodificação é a mesma no tradutor e na referência; o que cada classe faz é
// escrito duas vezes, uma em cada um).
enum class ClasseArm : uint8_t { Bx, Mul, MulLongo, Swp, Meia, Mrs, Msr, Dados, Indefinida, Simples, Bloco, Desvio, Swi };
ClasseArm classificar_arm(uint32_t i);
enum class ClasseThumb : uint8_t {
    Desloc, SomaSub, Imediato, Alu, Alto, LerPc, RegOff, RegOffMeia, ImmOff, ImmOffMeia, Sp, Endereco, SomaSp,
    PushPop, Multiplo, DesvioCond, Swi, Desvio, BlPrefixo, BlSufixo, Indefinida,
};
ClasseThumb classificar_thumb(uint32_t i);

}  // namespace rhemu::arm
