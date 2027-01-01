// RH-Emu — ponte em C para os chips do SameBoy (S4b, D-81; third_party/sameboy, Expat). A CPU SM83 é o tradutor do
// RH-Emu; daqui vêm a PPU, a APU, o timer, a DMA/HDMA, o mapper, o controle e, nos casos raros (HALT, STOP,
// interrupção, HDMA), um passo da CPU do próprio SameBoy.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RhGb RhGb;

typedef struct {
    uint32_t af, bc, de, hl, sp, pc;
    bool ime, ei;  // ei = EI na instrução anterior (o IME liga na próxima)
} RhGbRegs;

// Avisos para o núcleo. `escrita_ram`: byte escrito na WRAM por fora da CPU traduzida (off dentro da WRAM).
typedef struct {
    void* usuario;
    void (*amostra)(void* u, int16_t esq, int16_t dir);
    void (*quadro)(void* u);
    void (*escrita_ram)(void* u, uint32_t off);
} RhGbAvisos;

RhGb* rh_gb_criar(bool cor, const RhGbAvisos* avisos);
void rh_gb_destruir(RhGb* g);
void rh_gb_carregar_rom(RhGb* g, const uint8_t* rom, size_t n);
// Liga o console no estado de depois da ROM de boot (sem a BIOS).
void rh_gb_ligar(RhGb* g, RhGbRegs* r);
void rh_gb_tela(RhGb* g, uint32_t* pixels);           // 160x144 XRGB8888
void rh_gb_sem_imagem(RhGb *g, bool sim);      // D-476: o que for pintado a partir daqui não sai (os tempos da PPU ficam)
void rh_gb_cores(RhGb* g, bool corrigir, int paleta);  // paleta: 0 cinza, 1 DMG, 2 Pocket, 3 Light
void rh_gb_teclas(RhGb* g, uint32_t mascara);  // bits: 0 direita 1 esquerda 2 cima 3 baixo 4 A 5 B 6 Select 7 Start

// ---- tempo (T-states da CPU)
void rh_gb_andar(RhGb* g, uint32_t t);
uint8_t rh_gb_ler(RhGb* g, uint16_t end);
// Escrita com o conflito de barramento do SameBoy: `pend` = T-states entre os chips e o ciclo da escrita (2 a 12).
// Devolve quantos T-states faltam para os chips chegarem ao fim deste ciclo de máquina (3 a 6).
uint32_t rh_gb_escrever(RhGb* g, uint16_t end, uint8_t v, uint32_t pend);

// ---- estado que a CPU precisa ver
bool rh_gb_irq(const RhGb* g);       // IE & IF
bool rh_gb_especial(const RhGb* g);  // HALT, STOP, HDMA ou o bug do HALT: só o passo do SameBoy resolve
// Depois do opcode HALT (0x76) ou STOP (0x10) da CPU traduzida; r->pc = instrução seguinte. T-states gastos.
uint32_t rh_gb_halt(RhGb* g, RhGbRegs* r);
uint32_t rh_gb_stop(RhGb* g, RhGbRegs* r);
void rh_gb_travar(RhGb* g);  // opcode inválido
// Um passo da CPU do SameBoy (instrução, entrada de interrupção ou 4 ciclos parado). T-states gastos.
uint32_t rh_gb_passo(RhGb* g, RhGbRegs* r);

// ---- memória para o mapa do executor
const uint8_t* rh_gb_rom_banco(const RhGb* g, int metade);  // metade 0 = $0000, 1 = $4000
uint8_t* rh_gb_rom(RhGb* g, uint32_t* n);                   // Prompt 4: a ROM inteira (Game Genie)
uint32_t rh_gb_rom_onde(const RhGb* g, int metade);         // onde a metade começa na ROM agora
uint8_t* rh_gb_wram(RhGb* g, uint32_t* tamanho);
uint32_t rh_gb_wram_banco(const RhGb* g);
// Prompt 9B (D-176): onde ficam os bancos da ROM e da WRAM, para o núcleo ver sem chamada se o mapa mudou.
void rh_gb_bancos(const RhGb *g, const uint16_t **rom0, const uint16_t **rom1, const uint8_t **wram);
uint8_t* rh_gb_hram(RhGb* g);
// Só para olhar (conquistas): cada memória inteira, com todos os bancos. Nulo = o cartucho não tem.
typedef enum { RH_GB_VRAM, RH_GB_CARTUCHO, RH_GB_WRAM, RH_GB_OAM, RH_GB_IO, RH_GB_HRAM, RH_GB_IE } RhGbMemoria;
const uint8_t* rh_gb_memoria(RhGb* g, RhGbMemoria m, uint32_t* tamanho);

// ---- save (SRAM + relógio, no formato comum dos emuladores) e estado
size_t rh_gb_save_tamanho(RhGb* g);
void rh_gb_save_ler(RhGb* g, uint8_t* d, size_t n);
void rh_gb_save_gravar(RhGb* g, const uint8_t* d, size_t n);
size_t rh_gb_estado_tamanho(RhGb* g);
void rh_gb_estado_salvar(RhGb* g, const RhGbRegs* r, uint8_t* d);
bool rh_gb_estado_carregar(RhGb* g, RhGbRegs* r, const uint8_t* d, size_t n);

#ifdef __cplusplus
}
#endif
