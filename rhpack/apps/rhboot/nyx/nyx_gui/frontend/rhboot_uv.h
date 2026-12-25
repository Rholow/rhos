/*
 * RH Boot: undervolt da CPU (Mariko) no hoc.kip do Horizon OC. Ver rhboot_uv.c.
 *
 * Licença: GPLv2, como o hekate.
 */

#ifndef _RHBOOT_UV_H_
#define _RHBOOT_UV_H_

#include <utils/types.h>

#define RH_UV_NIVEIS 5 // níveis 1..5 da tabela aprovada (decisoes-v0.1.md, D2/D4); 0 = Padrão

typedef struct _rh_uv_estado_t
{
	int estavel;       // maior nível confirmado como estável (0 = só o Padrão)
	int teste;         // nível em teste, esperando a resposta (0 = nenhum)
	int anterior;      // nível que volta se o teste travar
	int travou;        // último nível que travou (0 = nenhum) ou que a proteção desfez (D3-61)
	int novo;          // nível escolhido direto e ainda não confirmado (0 = nenhum, D3-61)
	int tentativas;    // boots da emuNAND com o nível novo sem o sinal rhpack/uv-ok.txt (D3-61)
	bool autoboot_on;  // o autoboot estava ligado antes do teste
	u32 autoboot;      // valores do [config] antes do teste
	u32 autoboot_list;
	u32 bootwait;
} rh_uv_estado_t;

// Sinal do sysmodule rh-uv-ok (só na emuNAND): gravado uns 60 s depois de o sistema iniciar (D3-62).
#define RH_UV_OK "rhpack/uv-ok.txt"
#define RH_UV_TENTATIVAS 2 // boots seguidos sem o sinal antes de voltar para o último nível que funcionou

// Todas pedem o microSD montado.
int  rh_uv_ler_kip(int *nivel, char *erro);   // 0 = ok; nivel = 0..5 ou -1 (fora da tabela)
int  rh_uv_gravar(int nivel, char *erro);     // grava o hoc.kip e o config.ini do Horizon OC
void rh_uv_ler_estado(rh_uv_estado_t *e);
bool rh_uv_gravar_estado(const rh_uv_estado_t *e);

#endif
