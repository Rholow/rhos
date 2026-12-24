/* RH-Emu — ponte para as partes internas do rcheevos (gancho_rc.c). */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
struct rc_client_t;
/* O rc_client pergunta antes de mandar um desbloqueio; 0 = não manda (o RH-Emu manda pela fila dele). */
void rhemu_rc_gancho_desbloqueio(struct rc_client_t* c, int (*f)(uint32_t id, struct rc_client_t* c));
/* 1 = a resposta é de "tente de novo" (sem resposta, 429, 502 a 504, 521 a 525), como o rc_client decide. */
int rhemu_rc_tentar_de_novo(int codigo, const char* corpo, size_t n);
/* Lê a resposta de um awardachievement: RC_OK = aceito ou já estava ganha; senão o código do rcheevos e a mensagem em `erro`. */
int rhemu_rc_resposta_desbloqueio(int codigo, const char* corpo, size_t n, char* erro, size_t erro_n);
#ifdef __cplusplus
}
#endif
