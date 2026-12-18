/* RH-Emu — ponte para o Musashi (ver m68k_ponte.h). */
#include "m68k_ponte.h"

#include <stdio.h>

#include "m68kcpu.h"
#include "m68kops.h"

static m68kp_ler_fn g_ler;
static m68kp_esc_fn g_esc;
static void* g_u;
static int g_iniciado;

unsigned int m68k_read_memory_8(unsigned int a) { return g_ler(g_u, a & 0xFFFFFF, 8) & 0xFF; }
unsigned int m68k_read_memory_16(unsigned int a) { return g_ler(g_u, a & 0xFFFFFF, 16) & 0xFFFF; }
unsigned int m68k_read_memory_32(unsigned int a) {
    const unsigned int hi = g_ler(g_u, a & 0xFFFFFF, 16) & 0xFFFF;
    return hi << 16 | (g_ler(g_u, (a + 2) & 0xFFFFFF, 16) & 0xFFFF);
}
void m68k_write_memory_8(unsigned int a, unsigned int v) { g_esc(g_u, a & 0xFFFFFF, v & 0xFF, 8); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { g_esc(g_u, a & 0xFFFFFF, v & 0xFFFF, 16); }
void m68k_write_memory_32(unsigned int a, unsigned int v) {
    g_esc(g_u, a & 0xFFFFFF, (v >> 16) & 0xFFFF, 16);
    g_esc(g_u, (a + 2) & 0xFFFFFF, v & 0xFFFF, 16);
}
unsigned int m68k_read_disassembler_8(unsigned int a) { return m68k_read_memory_8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return m68k_read_memory_16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }

void m68kp_iniciar(void) {
    if (g_iniciado) return;
    g_iniciado = 1;
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
}

uint32_t m68kp_passo(m68kp_regs* r, m68kp_ler_fn ler, m68kp_esc_fn esc, void* u) {
    int i;
    uint32_t ciclos;
    m68kp_iniciar();
    g_ler = ler, g_esc = esc, g_u = u;
    for (i = 0; i < 8; i++) REG_D[i] = r->d[i], REG_A[i] = r->a[i];
    m68ki_set_sr_noint_nosp(r->sr & 0xA71F);  /* troca as flags sem trocar a pilha */
    if (FLAG_S) REG_SP_BASE[0] = r->outro_sp;
    else REG_SP_BASE[4] = r->outro_sp;
    REG_PC = r->pc & 0xFFFFFF;
    CPU_PREF_ADDR = 1; /* sem palavra guardada (o código pode ter mudado) */
    CPU_STOPPED = 0;
    CPU_INT_LEVEL = 0;
    ciclos = (uint32_t)m68k_execute(1);
    for (i = 0; i < 8; i++) r->d[i] = REG_D[i], r->a[i] = REG_A[i];
    r->sr = m68ki_get_sr();
    r->outro_sp = FLAG_S ? REG_SP_BASE[0] : REG_SP_BASE[4];
    r->pc = REG_PC & 0xFFFFFF;
    r->parado = CPU_STOPPED ? 1 : 0;
    return ciclos;
}

uint32_t m68kp_ciclos_op(uint32_t op) {
    m68kp_iniciar();
    return CYC_INSTRUCTION[op & 0xFFFF];
}

int m68kp_existe(uint32_t op) {
    m68kp_iniciar();
    /* $4AFC (ILLEGAL) usa a rotina de opcode ilegal (estática no m68kops.c) */
    return m68ki_instruction_jump_table[op & 0xFFFF] != m68ki_instruction_jump_table[0x4AFC] &&
           CYC_INSTRUCTION[op & 0xFFFF] != 0;
}

uint32_t m68kp_ciclos_excecao(uint32_t vetor) {
    m68kp_iniciar();
    return CYC_EXCEPTION[vetor & 0xFF];
}

void m68kp_ler_extras(m68kp_extras* e) {
    m68kp_iniciar();
    e->bcc_nao_b = CYC_BCC_NOTAKE_B;
    e->bcc_nao_w = CYC_BCC_NOTAKE_W;
    e->dbcc_falso_nao_expirou = CYC_DBCC_F_NOEXP;
    e->dbcc_falso_expirou = CYC_DBCC_F_EXP;
    e->scc_reg_verdade = CYC_SCC_R_TRUE;
    e->movem_w = CYC_MOVEM_W;
    e->movem_l = CYC_MOVEM_L;
    e->shift = CYC_SHIFT;
}

void m68kp_desmontar(uint32_t pc, char* texto, uint32_t tam, m68kp_ler_fn ler, void* u) {
    char buf[256];
    m68kp_iniciar();
    g_ler = ler, g_u = u;
    m68k_disassemble(buf, pc, M68K_CPU_TYPE_68000);
    snprintf(texto, tam, "%06X  %s", pc & 0xFFFFFF, buf);
}
