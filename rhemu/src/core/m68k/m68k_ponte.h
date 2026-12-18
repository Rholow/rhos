/* RH-Emu — ponte em C para o Musashi (MIT, third_party/musashi), a referência do 68000 no modo de comparação
 * (S4, D-77). O Musashi tem um estado global só: a ponte põe os registradores, roda uma instrução e lê de volta. */
#ifndef RHEMU_M68K_PONTE_H
#define RHEMU_M68K_PONTE_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t d[8], a[8];  /* a[7] = pilha ativa */
    uint32_t outro_sp;    /* a pilha que não está ativa: USP no supervisor, SSP no usuário */
    uint32_t sr, pc;
    uint32_t parado;      /* STOP */
} m68kp_regs;

typedef uint32_t (*m68kp_ler_fn)(void* u, uint32_t end, uint32_t larg);
typedef void (*m68kp_esc_fn)(void* u, uint32_t end, uint32_t valor, uint32_t larg);

void m68kp_iniciar(void);  /* uma vez (as tabelas são globais) */
/* Uma instrução; devolve os ciclos. Os acessos de 32 bits viram dois de 16 (alto e depois baixo), como no barramento
 * do 68000. */
uint32_t m68kp_passo(m68kp_regs* r, m68kp_ler_fn ler, m68kp_esc_fn esc, void* u);
/* Ciclos-base da instrução `op` no 68000 (tabela do Musashi) e os ciclos extras dependentes de dado. */
uint32_t m68kp_ciclos_op(uint32_t op);
/* 1 = o opcode existe no 68000 (o Musashi tem rotina para ele e ciclos no 68000). */
int m68kp_existe(uint32_t op);
uint32_t m68kp_ciclos_excecao(uint32_t vetor);
typedef struct {
    int bcc_nao_b, bcc_nao_w, dbcc_falso_nao_expirou, dbcc_falso_expirou, scc_reg_verdade, movem_w, movem_l, shift;
} m68kp_extras;
void m68kp_ler_extras(m68kp_extras* e);
/* Desmontagem (para o relatório do modo de comparação). */
void m68kp_desmontar(uint32_t pc, char* texto, uint32_t tam, m68kp_ler_fn ler, void* u);

#ifdef __cplusplus
}
#endif
#endif
