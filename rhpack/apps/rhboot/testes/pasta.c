/*
 * Lista uma pasta do PC para o f_readdir() falso do simulador. Fica fora do simulador.c porque o <dirent.h> da libc
 * também define DIR, que o FatFs usa.
 *
 * Licença: GPLv2, como o hekate.
 */
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

// Põe em nome o i-ésimo item da pasta (sem "." e ".."). Devolve 0 se há item, 1 no fim, 2 se a pasta não abre.
int pasta_item(const char *pasta, unsigned i, char *nome, unsigned tam, int *eh_pasta, unsigned long long *bytes)
{
	DIR *d = opendir(pasta);
	if (!d)
		return 2;
	struct dirent *e;
	unsigned n = 0;
	int r = 1;
	while ((e = readdir(d)))
	{
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
			continue;
		if (n++ != i)
			continue;
		char c[1024];
		struct stat s;
		snprintf(c, sizeof c, "%s/%s", pasta, e->d_name);
		if (stat(c, &s))
			break;
		snprintf(nome, tam, "%s", e->d_name);
		*eh_pasta = S_ISDIR(s.st_mode);
		*bytes = S_ISDIR(s.st_mode) ? 0 : (unsigned long long)s.st_size;
		r = 0;
		break;
	}
	closedir(d);
	return r;
}
