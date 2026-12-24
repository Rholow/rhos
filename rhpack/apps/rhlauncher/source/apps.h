// RH Launcher — lista de apps (.nro) do microSD, favoritos, recentes e apps pesados.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"

typedef struct {
    char     caminho[512];   // completo: "sdmc:/switch/pasta/app.nro"
    char     rel[512];       // sem a raiz: "/switch/pasta/app.nro" (é o que vai no .ini)
    char     arquivo[256];   // só o nome do arquivo: "app.nro"
    char     nome[0x201];    // do NACP; sem NACP, o nome do arquivo sem ".nro"
    char     autor[0x101];
    char     versao[0x11];
    uint64_t icone_ofs;      // posição do JPEG do ícone dentro do arquivo (0 = sem ícone)
    uint64_t icone_tam;
    int      fixo;           // -1 = não é fixo; 0, 1 = posição entre os fixos
    bool     existe;         // false só para um fixo que não está no microSD
    bool     favorito;
    bool     pesado;
} App;

typedef enum { ABA_TODOS = 0, ABA_FAVORITOS, ABA_RECENTES, ABA_UPDATER, ABA_AJUSTES, ABA_N } Aba;   // ABA_AJUSTES: Relatório do teste e Nuvem do RH-Emu (D3-15)   // ABA_UPDATER: RH Updater (updater.c)

typedef struct {
    App  apps[RHL_MAX_APPS + RHL_N_FIXOS];
    int  n_apps;
    char favoritos[RHL_MAX_FAVORITOS][512];   // caminhos "rel"
    int  n_favoritos;
    char recentes[RHL_MAX_RECENTES][512];     // o mais novo primeiro
    int  n_recentes;
    char pesados[RHL_MAX_PESADOS][256];       // nomes de arquivo .nro
    int  n_pesados;
} Biblioteca;

// Lê pesados.txt (cria com o padrão se não existir), rhlauncher.ini e procura os .nro.
void biblioteca_carregar(Biblioteca *b);

// Monta a lista da aba (índices em b->apps). Devolve quantos.
int biblioteca_vista(const Biblioteca *b, Aba aba, int *indices, int max);

// Liga/desliga o favorito do app. Devolve false se o app é fixo (não muda nada).
bool biblioteca_favoritar(Biblioteca *b, int indice);

// Põe o app no topo dos recentes (máx. 10, sem repetir).
void biblioteca_abriu(Biblioteca *b, int indice);

// Grava rhlauncher.ini (cria a pasta se não existir). Devolve false se falhar.
bool biblioteca_salvar(const Biblioteca *b);

// Lê o JPEG do ícone do .nro. Devolve um buffer (free) ou NULL.
void *app_ler_icone(const App *a, size_t *tam);
