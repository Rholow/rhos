// RH Transfer — estado compartilhado (servidor escreve, tela lê).
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "estado.h"

static pthread_mutex_t g_trava = PTHREAD_MUTEX_INITIALIZER;
static Estado g_estado;
static double g_inicio;

// Velocidade ao vivo (Prompt T, D43-24): amostras a cada 0,5 s, e a velocidade é a das últimas 6 (~3 s).
#define AMOSTRAS 7
static double   g_am_t[AMOSTRAS];
static uint64_t g_am_b[AMOSTRAS];
static int      g_am_n;


double estado_relogio(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

// Copia encurtando sem cortar um caractere UTF-8 no meio; nome longo vira "começo...".
static void copiar_curto(char *sai, size_t tam, const char *ent, size_t max)
{
    size_t n = strlen(ent);
    if (n <= max) {
        snprintf(sai, tam, "%s", ent);
        return;
    }
    size_t c = max - 3;
    while (c > 0 && ((unsigned char)ent[c] & 0xC0) == 0x80)
        c--;
    snprintf(sai, tam, "%.*s...", (int)c, ent);
}

void estado_inicio(const char *nome, const char *rotulo, const char *pasta, uint64_t total)
{
    pthread_mutex_lock(&g_trava);
    g_estado.recebendo = true;
    copiar_curto(g_estado.nome, sizeof g_estado.nome, nome, 48);
    snprintf(g_estado.rotulo, sizeof g_estado.rotulo, "%s", rotulo);
    snprintf(g_estado.pasta, sizeof g_estado.pasta, "%s", pasta);
    g_estado.recebido = 0;
    g_estado.total = total;
    g_estado.segundos = 0;
    g_estado.vel = 0;
    g_inicio = estado_relogio();
    g_am_t[0] = g_inicio;
    g_am_b[0] = 0;
    g_am_n = 1;
    pthread_mutex_unlock(&g_trava);
}

void estado_progresso(uint64_t recebido)
{
    double agora = estado_relogio();
    pthread_mutex_lock(&g_trava);
    g_estado.recebido = recebido;
    g_estado.segundos = agora - g_inicio;
    if (g_am_n == 0 || agora - g_am_t[g_am_n - 1] >= 0.5) {
        if (g_am_n == AMOSTRAS) {
            memmove(g_am_t, g_am_t + 1, (AMOSTRAS - 1) * sizeof g_am_t[0]);
            memmove(g_am_b, g_am_b + 1, (AMOSTRAS - 1) * sizeof g_am_b[0]);
            g_am_n--;
        }
        g_am_t[g_am_n] = agora;
        g_am_b[g_am_n] = recebido;
        g_am_n++;
        double dt = g_am_t[g_am_n - 1] - g_am_t[0];
        if (dt >= 0.9)
            g_estado.vel = (double)(g_am_b[g_am_n - 1] - g_am_b[0]) / dt;
    }
    pthread_mutex_unlock(&g_trava);
}

void estado_baixando(bool sim)
{
    pthread_mutex_lock(&g_trava);
    g_estado.baixando = sim;
    pthread_mutex_unlock(&g_trava);
}

void estado_fim(bool ok, const char *prefixo, const char *nome, const char *resto)
{
    char curto[64], linha[ESTADO_LINHA_MAX * 2];
    copiar_curto(curto, sizeof curto, nome, 40);
    snprintf(linha, sizeof linha, "%s %s%s", prefixo, curto, resto);
    pthread_mutex_lock(&g_trava);
    g_estado.recebendo = false;
    if (ok)
        g_estado.ok++;
    else
        g_estado.falhas++;
    memmove(g_estado.linhas[1], g_estado.linhas[0], (ESTADO_LINHAS - 1) * ESTADO_LINHA_MAX);
    copiar_curto(g_estado.linhas[0], ESTADO_LINHA_MAX, linha, 84);
    if (g_estado.n_linhas < ESTADO_LINHAS)
        g_estado.n_linhas++;
    g_estado.fim_n++;
    g_estado.fim_ok = ok;
    copiar_curto(g_estado.fim_nome, sizeof g_estado.fim_nome, nome, 48);
    while (*resto == ' ')
        resto++;
    copiar_curto(g_estado.fim_detalhe, sizeof g_estado.fim_detalhe, resto, 90);
    g_estado.fim_em = estado_relogio();
    pthread_mutex_unlock(&g_trava);
}

void estado_copiar(Estado *saida)
{
    pthread_mutex_lock(&g_trava);
    *saida = g_estado;
    pthread_mutex_unlock(&g_trava);
}
