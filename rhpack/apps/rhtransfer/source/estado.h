// RH Transfer — estado compartilhado entre a thread do servidor e a tela (notas 4.2).
// Só pthread, para ser testado também no PC.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define ESTADO_LINHAS     4     // últimos resultados mostrados na tela
#define ESTADO_LINHA_MAX  160

typedef struct {
    bool     recebendo;                 // há um arquivo chegando agora
    bool     baixando;                  // o "Pegar do console" está mandando um arquivo agora
    double   vel;                       // MB/s ao vivo em bytes por segundo (média dos últimos ~3 s; 0 = ainda não)
    char     nome[ESTADO_LINHA_MAX];    // nome do arquivo atual (já encurtado para a tela)
    char     pasta[32];                 // pasta de destino do arquivo atual (ou do último)
    char     rotulo[48];                // nome do destino, ex.: "Jogos para instalar" ("" = nenhum ainda)
    uint64_t recebido, total;
    double   segundos;                  // desde o início do arquivo atual
    int      ok, falhas;                // contadores desde que o app abriu
    int      n_linhas;                  // linhas em `linhas`, da mais nova para a mais antiga
    char     linhas[ESTADO_LINHAS][ESTADO_LINHA_MAX];
    // Último arquivo terminado, para o aviso "Concluído" (ou de falha) na tela.
    int      fim_n;                     // conta os fins; 0 = nenhum ainda
    bool     fim_ok;
    char     fim_nome[ESTADO_LINHA_MAX];
    char     fim_detalhe[ESTADO_LINHA_MAX];   // ex.: "em /switch/" ou "(motivo; incompleto apagado)"
    double   fim_em;                    // estado_relogio() do fim
} Estado;

void estado_inicio(const char *nome, const char *rotulo, const char *pasta, uint64_t total);
void estado_progresso(uint64_t recebido);
// O "Pegar do console" começou (true) ou terminou (false) de mandar um arquivo.
void estado_baixando(bool sim);
// Fim do arquivo atual (ou recusa antes de começar): guarda para a tela a linha
// "<prefixo> <nome encurtado><resto>", ex.: "OK:", "jogo.nsp", " em /rhpack/instalar/".
void estado_fim(bool ok, const char *prefixo, const char *nome, const char *resto);
// Cópia do estado, para a tela desenhar sem segurar a trava.
void estado_copiar(Estado *saida);
// Segundos de relógio contínuo (para tempos e velocidade).
double estado_relogio(void);
