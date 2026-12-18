/* RH-Emu — ponte em C para o z80.h do floooh/chips (third_party/chips, zlib): a referência do tradutor Z80. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t pc, sp, af, bc, de, hl, ix, iy, wz, af2, bc2, de2, hl2;
    uint8_t i, r, im, iff1, iff2;
} z80p_regs;

/* pinos (os mesmos bits do z80.h) */
#define Z80P_M1 (1ULL << 24)
#define Z80P_MREQ (1ULL << 25)
#define Z80P_IORQ (1ULL << 26)
#define Z80P_RD (1ULL << 27)
#define Z80P_WR (1ULL << 28)
#define Z80P_HALT (1ULL << 29)

void* z80p_novo(void);
void z80p_livre(void* cpu);
void z80p_por(void* cpu, const z80p_regs* r);
void z80p_ler(const void* cpu, z80p_regs* r);
uint64_t z80p_prefetch(void* cpu, uint16_t pc);
uint64_t z80p_tick(void* cpu, uint64_t pins);
int z80p_opdone(void* cpu);
uint8_t z80p_opcode(const void* cpu);

#ifdef __cplusplus
}
#endif
