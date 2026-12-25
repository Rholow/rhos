/*
 * RH Boot (Correção sysNAND, D3-39): pasta Nintendo da emuNAND.
 *
 * A pasta Nintendo/ da raiz do microSD é da NAND original. A emuNAND usa sempre a dela, dentro da própria pasta:
 * <path do emummc.ini>/Nintendo (emuMMC/SD00/Nintendo...). Sem esta escolha, o hekate (secmon_exo.c) mandava a
 * emuNAND para a Nintendo/ da raiz quando o emummc.ini não tinha nintendo_path.
 *
 * Arquivo do RH Boot (não é do hekate). Usado pelo bootloader (hos.c e secmon_exo.c) e testado no PC pelo
 * testes/simulador.c (caso pasta_nintendo). Licença: GPLv2, como o hekate.
 */
#ifndef _RH_NINTENDO_H_
#define _RH_NINTENDO_H_

#include <string.h>
#include <utils/types.h>

// "Nintendo", "/Nintendo", "nintendo/", "//NINTENDO//"...: a pasta Nintendo da raiz (o FAT não diferencia maiúsculas).
// Com dentro=true também vale um caminho dentro dela ("Nintendo/Contents...").
static inline bool rh_nintendo_raiz_ex(const char *p, bool dentro)
{
	while (*p == '/')
		p++;
	const char *n = "nintendo";
	u32 i = 0;
	for (; n[i]; i++)
	{
		char c = p[i];
		if (c >= 'A' && c <= 'Z')
			c += 'a' - 'A';
		if (c != n[i])
			return false;
	}
	p += i;
	if (dentro && *p == '/')
		return true;
	while (*p == '/')
		p++;
	return !*p;
}

static inline bool rh_nintendo_da_raiz(const char *p)
{
	return rh_nintendo_raiz_ex(p, false);
}

/* Pasta Nintendo que a emuNAND vai usar, em out (tam bytes).
   path = "path" do emummc.ini; np = "nintendo_path" (NULL ou vazio = não tem).
   np vazio, a Nintendo/ da raiz ("Nintendo", "/Nintendo"...) ou fora da pasta da emuNAND -> <path>/Nintendo.
   np dentro da pasta da emuNAND (<path>/...) -> np.
   0 = out tem a pasta; 1 = sem path, path na Nintendo/ da raiz (ou grande demais): a emuNAND não pode iniciar. */
static inline int rh_pasta_nintendo(const char *path, const char *np, char *out, u32 tam)
{
	if (!path || !path[0] || rh_nintendo_raiz_ex(path, true))
		return 1;

	u32 n = strlen(path);
	bool dentro = np && !strncmp(np, path, n) && np[n] == '/' && np[n + 1] && !strstr(np, "..");
	if (dentro)
	{
		if (strlen(np) >= tam)
			return 1;
		strcpy(out, np);
		return 0;
	}

	if (n + sizeof("/Nintendo") > tam)
		return 1;
	strcpy(out, path);
	strcat(out, "/Nintendo");
	return 0;
}

#endif
