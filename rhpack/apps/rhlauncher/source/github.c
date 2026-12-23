// RH Updater — releases do GitHub pela API v3 (sem login: 60 pedidos por hora por IP).
#include <ctype.h>
#include <jansson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "github.h"
#include "rede.h"
#include "registro.h"
#include "regras.h"
#include "util.h"

static const char *api_base(void)
{
#ifdef RHL_TESTE_PC
    const char *b = getenv("RHL_API");
    if (b)
        return b;
#endif
    return "https://api.github.com";
}

static void copiar(char *dst, size_t tam, json_t *v)
{
    const char *s = json_is_string(v) ? json_string_value(v) : "";
    snprintf(dst, tam, "%s", s);
}

static bool ler_obj(json_t *o, GhRelease *r)
{
    memset(r, 0, sizeof *r);
    if (!json_is_object(o) || !json_is_string(json_object_get(o, "tag_name")))
        return false;
    copiar(r->tag, sizeof r->tag, json_object_get(o, "tag_name"));
    copiar(r->publicada, sizeof r->publicada, json_object_get(o, "published_at"));
    r->pre = json_is_true(json_object_get(o, "prerelease"));
    r->rascunho = json_is_true(json_object_get(o, "draft"));
    json_t *b = json_object_get(o, "body");
    if (json_is_string(b))
        r->notas = strdup(json_string_value(b));
    json_t *as = json_object_get(o, "assets");
    size_t i;
    json_t *a;
    json_array_foreach(as, i, a) {
        if (r->n_assets >= GH_MAX_ASSETS)
            break;
        GhAsset *g = &r->assets[r->n_assets];
        copiar(g->nome, sizeof g->nome, json_object_get(a, "name"));
        copiar(g->url, sizeof g->url, json_object_get(a, "browser_download_url"));
        json_t *t = json_object_get(a, "size");
        g->tam = json_is_integer(t) ? (uint64_t)json_integer_value(t) : 0;
        char dig[80];
        copiar(dig, sizeof dig, json_object_get(a, "digest"));
        if (!strncmp(dig, "sha256:", 7) && strlen(dig + 7) == 64)
            snprintf(g->sha256, sizeof g->sha256, "%s", dig + 7);
        if (g->nome[0] && g->url[0])
            r->n_assets++;
    }
    return true;
}

bool gh_ler_json_release(const char *json, GhRelease *r)
{
    json_error_t e;
    json_t *o = json_loads(json, 0, &e);
    bool ok = o && ler_obj(o, r);
    json_decref(o);
    return ok;
}

static void erro_http(long http, const char *corpo, const char *repo, char *erro, int tam_erro)
{
    if (http == 404)
        snprintf(erro, (size_t)tam_erro, "Sem release estável (ou repositório privado)");
    else if (http == 403 || http == 429)
        snprintf(erro, (size_t)tam_erro, "Limite de pedidos do GitHub (60 por hora): tente mais tarde");
    else if (http)
        snprintf(erro, (size_t)tam_erro, "O GitHub respondeu %ld", http);
    registro("github: %s: http %ld %.120s", repo, http, corpo ? corpo : "");
}

static char *pedir(const char *url, const char *repo, char *erro, int tam_erro, long *codigo)
{
    long http = 0;
    char *corpo = rede_get(url, true, NULL, &http, erro, (size_t)tam_erro);
    if (codigo)
        *codigo = http;
    if (corpo && http != 200) {
        erro_http(http, corpo, repo, erro, tam_erro);
        free(corpo);
        return NULL;
    }
    return corpo;
}

bool gh_ultima(const char *repo, GhRelease *r, char *erro, int tam_erro, long *http)
{
    char url[256];
    snprintf(url, sizeof url, "%s/repos/%s/releases/latest", api_base(), repo);
    char *c = pedir(url, repo, erro, tam_erro, http);
    if (!c)
        return false;
    bool ok = gh_ler_json_release(c, r);
    free(c);
    if (ok && (r->pre || r->rascunho)) {
        // Não acontece com o /latest, mas o RH Updater nunca instala pre-release.
        gh_liberar(r);
        snprintf(erro, (size_t)tam_erro, "A última release é pre-release");
        return false;
    }
    if (!ok)
        snprintf(erro, (size_t)tam_erro, "Resposta do GitHub inválida");
    return ok;
}

bool gh_por_tag(const char *repo, const char *tag, GhRelease *r, char *erro, int tam_erro)
{
    char url[256];
    snprintf(url, sizeof url, "%s/repos/%s/releases/tags/%s", api_base(), repo, tag);
    char *c = pedir(url, repo, erro, tam_erro, NULL);
    if (!c)
        return false;
    bool ok = gh_ler_json_release(c, r);
    free(c);
    if (!ok)
        snprintf(erro, (size_t)tam_erro, "Resposta do GitHub inválida");
    return ok;
}

int gh_lista(const char *repo, GhRelease *out, int max, char *erro, int tam_erro)
{
    char url[256];
    snprintf(url, sizeof url, "%s/repos/%s/releases?per_page=%d", api_base(), repo, max > 100 ? 100 : max);
    char *c = pedir(url, repo, erro, tam_erro, NULL);
    if (!c)
        return -1;
    json_error_t e;
    json_t *arr = json_loads(c, 0, &e);
    free(c);
    if (!json_is_array(arr)) {
        json_decref(arr);
        snprintf(erro, (size_t)tam_erro, "Resposta do GitHub inválida");
        return -1;
    }
    int n = 0;
    size_t i;
    json_t *o;
    json_array_foreach(arr, i, o) {
        if (n >= max)
            break;
        if (ler_obj(o, &out[n]))
            n++;
    }
    json_decref(arr);
    return n;
}

void gh_liberar(GhRelease *r)
{
    free(r->notas);
    r->notas = NULL;
}

const GhAsset *gh_achar(const GhRelease *r, const char *padrao, int *achados)
{
    const GhAsset *a = NULL;
    *achados = 0;
    for (int i = 0; i < r->n_assets; i++)
        if (regras_casa(padrao, r->assets[i].nome)) {
            if (!a)
                a = &r->assets[i];
            (*achados)++;
        }
    return a;
}

uint32_t gh_fw_nas_notas(const char *notas)
{
    if (!notas)
        return 0;
    uint32_t maior = 0;
    size_t n = strlen(notas);
    char *baixo = malloc(n + 1);
    if (!baixo)
        return 0;
    for (size_t i = 0; i <= n; i++)
        baixo[i] = (char)tolower((unsigned char)notas[i]);
    for (char *p = strstr(baixo, "support"); p; p = strstr(p + 1, "support")) {
        // "support was added for 23.6.0", "basic support was added for 21.0.0"
        char *q = p + 7;
        char *add = strstr(q, "added for");
        if (!add || add - q > 12)
            continue;
        q = add + 9;
        while (*q == ' ' || *q == '\t' || *q == '*' || *q == '`')
            q++;
        if (!isdigit((unsigned char)*q))
            continue;
        char v[24];
        int k = 0;
        while (k < 23 && (isdigit((unsigned char)q[k]) || (q[k] == '.' && isdigit((unsigned char)q[k + 1])))) {
            v[k] = q[k];
            k++;
        }
        v[k] = '\0';
        uint32_t f = util_fw_num(v);
        if (f > maior)
            maior = f;
    }
    free(baixo);
    return maior;
}
