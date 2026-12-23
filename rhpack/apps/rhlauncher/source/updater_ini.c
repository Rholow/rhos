// RH Updater — leitura do updater.ini e do versoes.ini.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "registro.h"
#include "regras.h"
#include "updater_ini.h"
#include "util.h"

#ifdef RHL_TESTE_PC
// No PC os textos embutidos vêm dos arquivos do sd-overlay (RHL_UPDATER_INI_PADRAO e RHL_FONTE_RH_PADRAO).
static char *embutido(const char *var)
{
    const char *p = getenv(var);
    char *t = p ? util_ler(p, NULL, 1 << 20) : NULL;
    return t ? t : strdup("");
}
#define TEXTO_UPDATER() embutido("RHL_UPDATER_INI_PADRAO")
#define TEXTO_FONTE()   embutido("RHL_FONTE_RH_PADRAO")
#else
// Gerados do sd-overlay/switch/rh-launcher/ (Makefile).
#include "fonte_rh_ini_bin.h"
#include "updater_ini_bin.h"
static char *embutido(const void *dados, size_t tam)
{
    char *t = malloc(tam + 1);
    if (!t)
        return NULL;
    memcpy(t, dados, tam);
    t[tam] = '\0';
    return t;
}
#define TEXTO_UPDATER() embutido(updater_ini_bin, updater_ini_bin_size)
#define TEXTO_FONTE()   embutido(fonte_rh_ini_bin, fonte_rh_ini_bin_size)
#endif

// "a;b;c" -> lista
static int separar(const char *v, char (*lista)[128], int max)
{
    int n = 0;
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", v);
    for (char *s = strtok(buf, ";"); s && n < max; s = strtok(NULL, ";")) {
        util_aparar(s);
        if (*s)
            snprintf(lista[n++], 128, "%s", s);
    }
    return n;
}

static bool sim(const char *v)
{
    return !strcmp(v, "1") || !strcmp(v, "sim") || !strcmp(v, "true");
}

static void conferir(Componente *c)
{
    const char *m;
    if (c->rh)
        c->repo[0] = '\0';   // o repositório das partes do RH é o do fonte-rh.ini
    if ((!c->rh && (!c->repo[0] || !strchr(c->repo, '/'))) || !c->n_arquivos) {
        snprintf(c->recusa, sizeof c->recusa, "faltam repositorio= ou arquivo=");
        return;
    }
    if ((m = regras_item_proibido(c->repo)) || (m = regras_item_proibido(c->nome))) {
        snprintf(c->recusa, sizeof c->recusa, "o repositório %s", m);
        return;
    }
    for (int i = 0; i < c->n_arquivos; i++)
        if ((m = regras_item_proibido(c->arquivos[i]))) {
            snprintf(c->recusa, sizeof c->recusa, "o arquivo %s: %s", c->arquivos[i], m);
            return;
        }
    for (int i = 0; i < c->n_renomear; i++)
        if ((m = regras_item_proibido(c->ren_para[i]))) {
            snprintf(c->recusa, sizeof c->recusa, "o destino %s: %s", c->ren_para[i], m);
            return;
        }
    if (c->destino[0] && ((m = regras_item_proibido(c->destino)) || !regras_caminho_seguro(c->destino))) {
        snprintf(c->recusa, sizeof c->recusa, "o destino %s não é aceito", c->destino);
        return;
    }
    for (int i = 0; i < c->n_extra_destinos; i++)
        if ((m = regras_item_proibido(c->extra_rh_destino[i])) || !regras_caminho_seguro(c->extra_rh_destino[i])) {
            snprintf(c->recusa, sizeof c->recusa, "o destino %.120s não é aceito", c->extra_rh_destino[i]);
            return;
        }
    // O hekate oficial nunca vira o payload.bin nem o RH Boot (D1): só um item do RH grava ali.
    if (!c->rh) {
        for (int i = 0; i < c->n_renomear; i++)
            if (regras_protegido_rh(c->ren_para[i])) {
                snprintf(c->recusa, sizeof c->recusa, "%s é do RH Boot/RH Launcher", c->ren_para[i]);
                return;
            }
    }
}

void updini_ler_texto(UpdaterIni *u, const char *texto)
{
    memset(u, 0, sizeof *u);
    char *copia = strdup(texto ? texto : "");
    char secao[96] = "";
    Componente *c = NULL;
    char *salvo = NULL;
    for (char *l = strtok_r(copia, "\n", &salvo); l; l = strtok_r(NULL, "\n", &salvo)) {
        char antes[96];
        snprintf(antes, sizeof antes, "%s", secao);
        char *k, *v;
        bool kv = util_ini_linha(l, &k, &v, secao, sizeof secao);
        if (strcmp(antes, secao) != 0) {
            // seção nova
            if (c)
                conferir(c);
            c = NULL;
            if (strcmp(secao, "geral") != 0 && u->n < UPD_MAX_COMP) {
                c = &u->c[u->n++];
                memset(c, 0, sizeof *c);
                snprintf(c->nome, sizeof c->nome, "%s", secao);
            }
        }
        if (!kv)
            continue;
        if (!strcmp(secao, "geral")) {
            if (!strcmp(k, "preservar"))
                u->n_preservar = separar(v, u->preservar, UPD_MAX_LISTA);
            else if (!strcmp(k, "aprovados")) {
                // aprovados=arquivo (o formato antigo, dono/repo:arquivo, ainda vale; o repo é o do fonte-rh.ini)
                char *dp = strchr(v, ':');
                snprintf(u->aprovados_arquivo, sizeof u->aprovados_arquivo, "%s", dp ? dp + 1 : v);
            }
            continue;
        }
        if (!c)
            continue;
        char lista[UPD_MAX_LISTA][128];
        if (!strcmp(k, "repositorio"))
            snprintf(c->repo, sizeof c->repo, "%s", v);
        else if (!strcmp(k, "arquivo")) {
            int n = separar(v, lista, 4);
            for (int i = 0; i < n; i++)
                snprintf(c->arquivos[i], sizeof c->arquivos[i], "%s", lista[i]);
            c->n_arquivos = n;
        } else if (!strcmp(k, "destino")) {
            while (*v == '/')
                v++;
            snprintf(c->destino, sizeof c->destino, "%s", v);
            size_t n = strlen(c->destino);
            while (n && c->destino[n - 1] == '/')
                c->destino[--n] = '\0';
        } else if (!strcmp(k, "somente"))
            c->n_somente = separar(v, c->somente, 4);
        else if (!strcmp(k, "excluir"))
            c->n_excluir = separar(v, c->excluir, UPD_MAX_LISTA);
        else if (!strcmp(k, "renomear")) {
            int n = separar(v, lista, 4);
            c->n_renomear = 0;
            for (int i = 0; i < n; i++) {
                char *seta = strchr(lista[i], '>');
                if (!seta)
                    continue;
                *seta = '\0';
                char *para = seta + 1;
                while (*para == '/')
                    para++;
                snprintf(c->ren_de[c->n_renomear], sizeof c->ren_de[0], "%s", lista[i]);
                snprintf(c->ren_para[c->n_renomear], sizeof c->ren_para[0], "%s", para);
                c->n_renomear++;
            }
        } else if (!strcmp(k, "extra_rh")) {
            char *seta = strchr(v, '>');
            if (seta) {
                *seta = '\0';
                snprintf(c->extra_rh, sizeof c->extra_rh, "%s", v);
                int n = separar(seta + 1, lista, 2);
                for (int i = 0; i < n; i++) {
                    const char *para = lista[i];
                    while (*para == '/')
                        para++;
                    snprintf(c->extra_rh_destino[i], sizeof c->extra_rh_destino[i], "%s", para);
                }
                c->n_extra_destinos = n;
            }
        } else if (!strcmp(k, "grupo"))
            snprintf(c->grupo, sizeof c->grupo, "%s", v);
        else if (!strcmp(k, "versao"))
            c->modo = !strcmp(v, "aprovada") ? VERSAO_APROVADA : VERSAO_ULTIMA;
        else if (!strcmp(k, "reiniciar"))
            c->reiniciar = sim(v);
        else if (!strcmp(k, "firmware"))
            c->firmware = sim(v);
        else if (!strcmp(k, "rh"))
            c->rh = sim(v);
        else if (!strcmp(k, "launcher"))
            c->launcher = sim(v);
    }
    if (c)
        conferir(c);
    free(copia);
    for (int i = 0; i < u->n; i++)
        if (u->c[i].recusa[0])
            registro("updater.ini: [%s] recusado: %s", u->c[i].nome, u->c[i].recusa);
}

bool updini_repo(const char *txt, char *out, size_t tam)
{
    char b[256];
    snprintf(b, sizeof b, "%s", txt);
    char *p = b;
    if (!strncmp(p, "https://", 8))
        p += 8;
    else if (!strncmp(p, "http://", 7))
        p += 7;
    if (!strncmp(p, "www.", 4))
        p += 4;
    if (!strncmp(p, "github.com/", 11))
        p += 11;
    char *barra = strchr(p, '/');
    if (!barra || barra == p)
        return false;
    char *fim = strchr(barra + 1, '/');   // .../releases ou "/" no fim
    if (fim)
        *fim = '\0';
    size_t n = strlen(p);
    if (n > 4 && !strcmp(p + n - 4, ".git"))
        p[n - 4] = '\0';
    if (!barra[1] || barra[1] == '.' || strlen(p) >= tam || regras_item_proibido(p))
        return false;
    for (const char *c = p; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr("/-_.", *c)))
            return false;
    snprintf(out, tam, "%s", p);
    return true;
}

// fonte-rh.ini: de onde vêm as partes do RH Pack. Sem o arquivo, cria com o endereço embutido.
static void ler_fonte(UpdaterIni *u)
{
    char p[512];
    util_sd(p, sizeof p, RHL_FONTE_RH);
    u->fonte[0] = u->fonte_erro[0] = '\0';
    char *t = util_ler(p, NULL, 64 * 1024);
    if (!t) {
        t = TEXTO_FONTE();
        if (t && util_gravar(p, t, strlen(t)))
            registro("fonte-rh.ini criado com o endereço embutido");
    }
    char secao[64] = "", valor[256] = "";
    char *salvo = NULL;
    for (char *l = t ? strtok_r(t, "\n", &salvo) : NULL; l; l = strtok_r(NULL, "\n", &salvo)) {
        char *k, *v;
        if (util_ini_linha(l, &k, &v, secao, sizeof secao) && !strcmp(secao, "fonte") && !strcmp(k, "repositorio"))
            snprintf(valor, sizeof valor, "%s", v);
    }
    free(t);
    if (valor[0] && !updini_repo(valor, u->fonte, sizeof u->fonte))
        snprintf(u->fonte_erro, sizeof u->fonte_erro, "%.80s não é um endereço dono/nome do GitHub", valor);
    for (int i = 0; i < u->n; i++)
        if (u->c[i].rh)
            snprintf(u->c[i].repo, sizeof u->c[i].repo, "%s", u->fonte);
    registro("fonte-rh.ini: %s", u->fonte_erro[0] ? u->fonte_erro : u->fonte[0] ? u->fonte : "vazio (só pelo zip)");
}

static void ler_componentes(UpdaterIni *u)
{
    char p[512];
    util_sd(p, sizeof p, RHL_UPDATER_INI);
    char *t = util_ler(p, NULL, 256 * 1024);
    if (t) {
        updini_ler_texto(u, t);
        free(t);
        if (u->n)
            return;
        registro("updater.ini sem componentes: usando a cópia embutida");
    }
    char *padrao = TEXTO_UPDATER();
    updini_ler_texto(u, padrao);
    u->embutido = true;
    if (!t && padrao && util_gravar(p, padrao, strlen(padrao)))
        registro("updater.ini criado com a cópia embutida");
    free(padrao);
}

void updini_carregar(UpdaterIni *u)
{
    ler_componentes(u);
    ler_fonte(u);
}

const Componente *updini_achar(const UpdaterIni *u, const char *nome)
{
    for (int i = 0; i < u->n; i++)
        if (!strcmp(u->c[i].nome, nome))
            return &u->c[i];
    return NULL;
}

// ------------------------------------------------------------------ versoes.ini

void versoes_carregar(Versoes *v)
{
    memset(v, 0, sizeof *v);
    char p[512];
    util_sd(p, sizeof p, RHL_VERSOES);
    char *t = util_ler(p, NULL, 64 * 1024);
    if (!t)
        return;
    char secao[64] = "";
    char *salvo = NULL;
    for (char *l = strtok_r(t, "\n", &salvo); l; l = strtok_r(NULL, "\n", &salvo)) {
        char *k, *val;
        if (!util_ini_linha(l, &k, &val, secao, sizeof secao))
            continue;
        if (!strcmp(secao, "versoes"))
            versoes_por(v, k, val);
        else if (!strcmp(secao, "estado") && !strcmp(k, "preparado"))
            v->preparado = !strcmp(val, "1");
    }
    free(t);
}

bool versoes_salvar(const Versoes *v)
{
    char p[512];
    util_sd(p, sizeof p, RHL_VERSOES);
    size_t cap = 4096 + (size_t)v->n * 128;
    char *t = malloc(cap);
    if (!t)
        return false;
    size_t n = (size_t)snprintf(t, cap,
        "# Versões instaladas de cada componente (tag da release no GitHub).\n"
        "# O build do RH Pack cria este arquivo e o RH Updater atualiza depois de cada instalação.\n"
        "[versoes]\n");
    for (int i = 0; i < v->n && n < cap; i++)
        n += (size_t)snprintf(t + n, cap - n, "%s=%s\n", v->nome[i], v->tag[i]);
    if (n < cap)
        n += (size_t)snprintf(t + n, cap - n, "\n[estado]\npreparado=%d\n", v->preparado ? 1 : 0);
    if (n > cap)
        n = cap;
    bool ok = util_gravar(p, t, n);
    free(t);
    return ok;
}

const char *versoes_de(const Versoes *v, const char *nome)
{
    for (int i = 0; i < v->n; i++)
        if (!strcmp(v->nome[i], nome))
            return v->tag[i];
    return "";
}

void versoes_por(Versoes *v, const char *nome, const char *tag)
{
    for (int i = 0; i < v->n; i++)
        if (!strcmp(v->nome[i], nome)) {
            snprintf(v->tag[i], sizeof v->tag[i], "%s", tag);
            return;
        }
    if (v->n < UPD_MAX_COMP * 2) {
        snprintf(v->nome[v->n], sizeof v->nome[0], "%s", nome);
        snprintf(v->tag[v->n], sizeof v->tag[0], "%s", tag);
        v->n++;
    }
}
