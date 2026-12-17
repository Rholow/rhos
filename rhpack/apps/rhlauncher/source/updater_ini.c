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
// No PC o texto embutido vem do arquivo do sd-overlay (RHL_UPDATER_INI_PADRAO).
static const char *padrao_texto(void)
{
    static char *t;
    if (!t) {
        const char *p = getenv("RHL_UPDATER_INI_PADRAO");
        t = p ? util_ler(p, NULL, 1 << 20) : NULL;
        if (!t)
            t = strdup("");
    }
    return t;
}
#else
#include "updater_ini_bin.h"   // gerado do sd-overlay/switch/rh-launcher/updater.ini (Makefile)
static const char *padrao_texto(void)
{
    static char *t;
    if (!t) {
        t = malloc(updater_ini_bin_size + 1);
        if (!t)
            return "";
        memcpy(t, updater_ini_bin, updater_ini_bin_size);
        t[updater_ini_bin_size] = '\0';
    }
    return t;
}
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
    if (!c->repo[0] || !strchr(c->repo, '/') || !c->n_arquivos) {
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
    if (c->extra_rh[0] && ((m = regras_item_proibido(c->extra_rh_destino)) ||
                           !regras_caminho_seguro(c->extra_rh_destino))) {
        snprintf(c->recusa, sizeof c->recusa, "o destino %s não é aceito", c->extra_rh_destino);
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
                // aprovados=dono/repo:arquivo
                char *dp = strchr(v, ':');
                if (dp) {
                    *dp = '\0';
                    snprintf(u->aprovados_repo, sizeof u->aprovados_repo, "%s", v);
                    snprintf(u->aprovados_arquivo, sizeof u->aprovados_arquivo, "%s", dp + 1);
                }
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
                char *para = seta + 1;
                while (*para == '/')
                    para++;
                snprintf(c->extra_rh, sizeof c->extra_rh, "%s", v);
                snprintf(c->extra_rh_destino, sizeof c->extra_rh_destino, "%s", para);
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

void updini_carregar(UpdaterIni *u)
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
    const char *padrao = padrao_texto();
    updini_ler_texto(u, padrao);
    u->embutido = true;
    if (!t && util_gravar(p, padrao, strlen(padrao)))
        registro("updater.ini criado com a cópia embutida");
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
