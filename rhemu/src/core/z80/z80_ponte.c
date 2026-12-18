/* RH-Emu — ponte em C para o z80.h do floooh/chips (zlib, third_party/chips/ORIGEM.md). */
#include <stdlib.h>
#include <string.h>
#define CHIPS_IMPL
#include "z80.h"
#include "z80_ponte.h"

void* z80p_novo(void) {
    z80_t* c = (z80_t*)malloc(sizeof(z80_t));
    z80_init(c);
    return c;
}
void z80p_livre(void* cpu) { free(cpu); }

void z80p_por(void* cpu, const z80p_regs* r) {
    z80_t* c = (z80_t*)cpu;
    c->pc = r->pc;
    c->sp = r->sp;
    c->af = r->af;
    c->bc = r->bc;
    c->de = r->de;
    c->hl = r->hl;
    c->ix = r->ix;
    c->iy = r->iy;
    c->wz = r->wz;
    c->af2 = r->af2;
    c->bc2 = r->bc2;
    c->de2 = r->de2;
    c->hl2 = r->hl2;
    c->i = r->i;
    c->r = r->r;
    c->im = r->im;
    c->iff1 = r->iff1 != 0;
    c->iff2 = r->iff2 != 0;
    c->int_bits = 0;
    c->pins = 0;
}

void z80p_ler(const void* cpu, z80p_regs* r) {
    const z80_t* c = (const z80_t*)cpu;
    r->pc = c->pc;
    r->sp = c->sp;
    r->af = c->af;
    r->bc = c->bc;
    r->de = c->de;
    r->hl = c->hl;
    r->ix = c->ix;
    r->iy = c->iy;
    r->wz = c->wz;
    r->af2 = c->af2;
    r->bc2 = c->bc2;
    r->de2 = c->de2;
    r->hl2 = c->hl2;
    r->i = c->i;
    r->r = c->r;
    r->im = c->im;
    r->iff1 = c->iff1;
    r->iff2 = c->iff2;
}

uint64_t z80p_prefetch(void* cpu, uint16_t pc) { return z80_prefetch((z80_t*)cpu, pc); }
uint64_t z80p_tick(void* cpu, uint64_t pins) { return z80_tick((z80_t*)cpu, pins); }
int z80p_opdone(void* cpu) { return z80_opdone((z80_t*)cpu); }
uint8_t z80p_opcode(const void* cpu) { return ((const z80_t*)cpu)->opcode; }
