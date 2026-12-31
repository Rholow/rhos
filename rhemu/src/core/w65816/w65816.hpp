// RH-Emu — WDC 65C816 (CPU do SNES) no tradutor universal (S4): registradores no Contexto, PC com os modos,
// velocidade de cada acesso e as ajudas.
//
// Modelo (D-73):
//  * O comportamento de referência é a CPU do LakeSnes (third_party/lakesnes/cpu.c, MIT), a mesma que o
//    núcleo da S1 usava: o interpretador de referência é ela mesma, ligada ao barramento do executor; o
//    tradutor gera a IR com a mesma ordem de acessos (leitura, escrita, ciclo interno) e os mesmos ciclos.
//  * Contexto::pc = PC | K << 16 | X << 24 | M << 25 | E << 26: o bloco sabe a largura de A e de X/Y (o
//    tamanho dos imediatos) e o modo de emulação; REP, SEP, PLP, XCE e RTI terminam o bloco.
//  * Ciclos do relógio mestre: cada leitura/escrita custa 6, 8 ou 12 conforme o endereço (a tabela do
//    LakeSnes, `snes_getAccessTime`, com o FastROM em VEL_RAPIDA) e cada ciclo interno 6.
//  * WAI e STP deixam ESPERA/PARADO em 1 e terminam o rodar() (Executor::sair); o console espera a
//    interrupção (NMI/IRQ entram por entrar_interrupcao, entre fatias).
#pragma once
#include <cstdint>

#include "../jit/contexto.hpp"
#include "../jit/referencia.hpp"

namespace rhemu::w65816 {

enum Reg : uint16_t {
    A = 0, X = 1, Y = 2, S = 3, D = 4, DB = 5,
    FN = 6, FV = 7, FZ = 8, FC = 9, FI = 10, FD = 11,
    FM = 12, FX = 13, FE = 14,     // espelho dos bits do PC (a referência usa)
    ESPERA = 15, PARADO = 16,
    VEL_RAPIDA = 17,                // 6 (FastROM ligado, $420D) ou 8; kRapidaSa1 na CPU do SA-1
    kRegsVisiveis = 17,             // VEL_RAPIDA é do console, não entra na comparação
};

enum Ajuda65816 : uint16_t {
    AjSair = 0,  // WAI/STP: termina o rodar()
    AjAdc,       // (A | C << 16 | D << 17 | 16 bits << 18, valor) -> resultado | C << 16 | V << 17
    AjSbc,
    kNumAjudas,
};
// As contas do ADC/SBC (binário e decimal), iguais às do LakeSnes.
uint32_t adc(uint32_t a_c_d_l, uint32_t valor);
uint32_t sbc(uint32_t a_c_d_l, uint32_t valor);

inline uint32_t montar_pc(uint32_t k, uint32_t pc, uint32_t e, uint32_t m, uint32_t x) {
    return (pc & 0xFFFF) | (k & 0xFF) << 16 | (x & 1) << 24 | (m & 1) << 25 | (e & 1) << 26;
}
// Os bits de modo do PC conforme os registradores (depois de mudar FE/FM/FX).
inline uint32_t pc_do_contexto(const jit::Contexto& c, uint32_t k, uint32_t pc) {
    return montar_pc(k, pc, c.regs[FE], c.regs[FM], c.regs[FX]);
}

// D-419: VEL_RAPIDA = 2 é a CPU do SA-1: 2 ciclos mestres por acesso (4 na BW-RAM) e por ciclo interno.
constexpr uint32_t kRapidaSa1 = 2;
inline uint32_t velocidade_sa1(uint32_t adr) {
    const uint32_t banco = (adr >> 16) & 0xFF;
    return (!(banco & 0x40) && (adr & 0xE000) == 0x6000) || (banco >= 0x40 && banco < 0x70) ? 4 : 2;
}
inline uint32_t interno(uint32_t rapida) { return rapida == kRapidaSa1 ? 2 : 6; }
// Ciclos mestres de um acesso (LakeSnes, snes_getAccessTime).
inline uint32_t velocidade(uint32_t adr, uint32_t rapida) {
    if (rapida == kRapidaSa1) return velocidade_sa1(adr);
    const uint32_t banco = (adr >> 16) & 0xFF, a = adr & 0xFFFF;
    if (!(banco & 0x40) && a < 0x8000) {
        if (a < 0x2000 || a >= 0x6000) return 8;
        if (a < 0x4000 || a >= 0x4200) return 6;
        return 12;
    }
    return banco >= 0x80 ? rapida : 8;
}

void instalar_ajudas(jit::Contexto& ctx);
void reiniciar(jit::Contexto& c);  // como o reset do LakeSnes depois de ler o vetor: chame com o PC já lido
uint8_t ler_p(const jit::Contexto& c);
// NMI/IRQ (como o cpu_doInterrupt do LakeSnes): empilha K, PC e P pelo barramento e vai ao vetor.
// Devolve os ciclos gastos.
uint32_t entrar_interrupcao(jit::Contexto& c, jit::Barramento& b, bool nmi);

}  // namespace rhemu::w65816
