/*
 * RH Boot (Correção sysNAND, D3-36): a entrada [NAND original] do bootloader/hekate_ipl.ini.
 *
 * A NAND original liga sempre em stock, como a Nintendo: só o pkg3 (para o hekate achar o Exosphère, o monitor de
 * segurança que o hekate precisa nos firmwares novos; em stock o pkg3.c pula os kips e o kernel da Atmosphère),
 * stock=1 e emummc_force_disable=1. Qualquer outra chave (kip1, secmon, kernel, pkg2, emummcforce, kip1patch,
 * debugmode, atmosphere, cal0blank, cal0writesys...) ou outro valor deixa a entrada "diferente".
 *
 * Usado pelo menu (gui_rhboot.c: confere e regrava a seção) e pelo bootloader (main.c: o autoboot não inicia uma
 * [NAND original] diferente; abre o menu, que a regrava). Testado no PC pelo testes/simulador.c.
 * Arquivo do RH Boot (não é do hekate). Licença: GPLv2, como o hekate.
 */
#ifndef _RHBOOT_NAND_H_
#define _RHBOOT_NAND_H_

#include <string.h>
#include <utils/ini.h>

#define RH_NAND_ENTRADA "NAND original"
// O corpo da seção, como no rhpack/sd-overlay/bootloader/hekate_ipl.ini.
#define RH_NAND_CORPO   "pkg3=atmosphere/package3\nstock=1\nemummc_force_disable=1\n"

// true = a seção tem exatamente pkg3=atmosphere/package3, stock=1 e emummc_force_disable=1 (cada uma uma vez).
static inline bool rh_nand_original_ok(ini_sec_t *sec)
{
	static const char *chaves[3]  = { "pkg3", "stock", "emummc_force_disable" };
	static const char *valores[3] = { "atmosphere/package3", "1", "1" };
	u32 achadas = 0;

	LIST_FOREACH_ENTRY(ini_kv_t, kv, &sec->kvs, link)
	{
		u32 i = 0;
		while (i < 3 && strcmp(kv->key, chaves[i]))
			i++;
		if (i == 3 || strcmp(kv->val, valores[i]) || (achadas & (1u << i)))
			return false;
		achadas |= 1u << i;
	}

	return achadas == 7;
}

#endif
