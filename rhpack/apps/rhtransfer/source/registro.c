// RH Transfer — log curto no SD. Cada linha: "AAAA-MM-DD HH:MM:SS  texto".
// O arquivo é aberto e fechado a cada linha, para não perder nada se o app cair.
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

#include "config.h"
#include "registro.h"

static bool g_ok = false;

void registro_iniciar(void)
{
    mkdir("sdmc:/switch", 0777);
    mkdir(RHT_PASTA, 0777);

    struct stat st;
    if (stat(RHT_LOG, &st) == 0 && st.st_size > RHT_LOG_MAX) {
        remove(RHT_LOG_ANTIGO);
        rename(RHT_LOG, RHT_LOG_ANTIGO);
    }
    g_ok = true;
}

void registro(const char *fmt, ...)
{
    if (!g_ok)
        return;
    FILE *f = fopen(RHT_LOG, "a");
    if (!f)
        return;

    time_t agora = time(NULL);
    struct tm *t = localtime(&agora);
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

void registro_erro(const char *onde, Result rc)
{
    registro("ERRO %s: 0x%X (módulo %u, código %u)", onde, rc, R_MODULE(rc), R_DESCRIPTION(rc));
}

void registro_fechar(void)
{
    g_ok = false;
}
