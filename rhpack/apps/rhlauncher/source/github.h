// RH Updater — releases do GitHub (API v3, jansson).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define GH_MAX_ASSETS 40

typedef struct {
    char     nome[128];
    char     url[512];
    uint64_t tam;
    char     sha256[65];     // "" se o GitHub não informou
} GhAsset;

typedef struct {
    char    tag[48];
    char    publicada[32];   // ISO 8601 (compara como texto)
    bool    pre;
    bool    rascunho;
    char   *notas;           // malloc (pode ser NULL)
    GhAsset assets[GH_MAX_ASSETS];
    int     n_assets;
} GhRelease;

// Erros: http 404 (sem release ou repositório privado), 403 (limite da API) etc.
// Última release estável (o /releases/latest do GitHub já pula pre-release e rascunho).
// http recebe o código da resposta (0 = nem chegou no GitHub); pode ser NULL.
bool gh_ultima(const char *repo, GhRelease *r, char *erro, int tam_erro, long *http);
bool gh_por_tag(const char *repo, const char *tag, GhRelease *r, char *erro, int tam_erro);
// Até max releases (mais nova primeiro), com pre-releases. Devolve quantas (-1 = erro).
int  gh_lista(const char *repo, GhRelease *out, int max, char *erro, int tam_erro);
void gh_liberar(GhRelease *r);

// Lê o JSON de uma release (exposto para os testes).
bool gh_ler_json_release(const char *json, GhRelease *r);

// Arquivo da release pelo padrão (* e ?). achados recebe quantos casaram.
const GhAsset *gh_achar(const GhRelease *r, const char *padrao, int *achados);

// Maior firmware citado nas notas em "support was added for X.Y.Z" / "Basic support was added
// for X.Y.Z" (o jeito das notas do Atmosphère). 0 se nenhum.
uint32_t gh_fw_nas_notas(const char *notas);
