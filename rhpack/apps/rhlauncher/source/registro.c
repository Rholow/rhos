// RH Launcher — log curto no SD. Cada linha: "AAAA-MM-DD HH:MM:SS  texto".
// O launcher abre de novo toda vez que um app fecha, então o log é pequeno (32 KB) e gira
// para log.1.txt. O arquivo é aberto e fechado a cada linha.
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>

#include "config.h"
#include "registro.h"

static int g_ok = 0;

const char *rhl_sd(void)
{
#ifdef RHL_TESTE_PC
    const char *r = getenv("RHL_SD");
    return r ? r : ".";
#else
    return "sdmc:";
#endif
}

static void caminho(char *s, size_t tam, const char *rel)
{
    snprintf(s, tam, "%s%s", rhl_sd(), rel);
}

void registro_iniciar(void)
{
    char p[512], q[512];
    caminho(p, sizeof p, RHL_SWITCH);
    mkdir(p, 0777);
    caminho(p, sizeof p, RHL_PASTA);
    mkdir(p, 0777);
    caminho(p, sizeof p, RHL_LOG);
    caminho(q, sizeof q, RHL_LOG_ANTIGO);
    struct stat st;
    if (stat(p, &st) == 0 && st.st_size > RHL_LOG_MAX) {
        remove(q);
        rename(p, q);
    }
    g_ok = 1;
}

void registro(const char *fmt, ...)
{
    if (!g_ok)
        return;
    char p[512];
    caminho(p, sizeof p, RHL_LOG);
    FILE *f = fopen(p, "a");
    if (!f)
        return;
    time_t agora = time(NULL);
    struct tm tm_agora;
    struct tm *t = localtime_r(&agora, &tm_agora);
    char hora[32] = "(sem hora)";
    if (t)
        strftime(hora, sizeof hora, "%Y-%m-%d %H:%M:%S", t);
    fprintf(f, "%s  ", hora);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

void registro_erro(const char *onde, uint32_t rc)
{
    registro("ERRO %s: 0x%X (módulo %u, código %u)", onde, (unsigned)rc, (unsigned)(rc & 0x1FF),
             (unsigned)((rc >> 9) & 0x1FFF));
}
