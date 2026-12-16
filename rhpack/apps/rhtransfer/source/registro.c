// RH Transfer — log curto no SD. Cada linha: "AAAA-MM-DD HH:MM:SS  texto".
// O arquivo é aberto e fechado a cada linha, para não perder nada se o app cair.
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>

#include "config.h"
#include "registro.h"

static bool g_ok = false;
// O servidor escreve da thread dele; o mutex evita linhas misturadas.
static pthread_mutex_t g_trava = PTHREAD_MUTEX_INITIALIZER;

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
    pthread_mutex_lock(&g_trava);
    FILE *f = fopen(RHT_LOG, "a");
    if (!f) {
        pthread_mutex_unlock(&g_trava);
        return;
    }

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
    pthread_mutex_unlock(&g_trava);
}

void registro_erro(const char *onde, Result rc)
{
    registro("ERRO %s: 0x%X (módulo %u, código %u)", onde, rc, R_MODULE(rc), R_DESCRIPTION(rc));
}

void registro_fechar(void)
{
    g_ok = false;
}
