// RH Transfer — estado compartilhado entre a thread do servidor e a tela (notas 4.2).
// Só pthread, para ser testado também no PC.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define ESTADO_LINHAS     4     // últimos resultados mostrados na tela
#define ESTADO_LINHA_MAX  160

typedef struct {
    bool     recebendo;                 // há um arquivo chegando agora
    char     nome[ESTADO_LINHA_MAX];    // nome do arquivo atual (já encurtado para a tela)
    char     pasta[32];                 // pasta de destino do arquivo atual
    uint64_t recebido, total;
    double   segundos;                  // desde o início do arquivo atual
    int      ok, falhas;                // contadores desde que o app abriu
    int      n_linhas;                  // linhas em `linhas`, da mais nova para a mais antiga
    char     linhas[ESTADO_LINHAS][ESTADO_LINHA_MAX];
} Estado;

void estado_inicio(const char *nome, const char *pasta, uint64_t total);
void estado_progresso(uint64_t recebido);
// Fim do arquivo atual (ou recusa antes de começar): guarda para a tela a linha
// "<prefixo> <nome encurtado><resto>", ex.: "OK:", "jogo.nsp", " em /rhpack/instalar/".
void estado_fim(bool ok, const char *prefixo, const char *nome, const char *resto);
// Cópia do estado, para a tela desenhar sem segurar a trava.
void estado_copiar(Estado *saida);
// Segundos de relógio contínuo (para tempos e velocidade).
double estado_relogio(void);
