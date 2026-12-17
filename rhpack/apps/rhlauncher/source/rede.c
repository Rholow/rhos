// RH Updater — HTTPS com a libcurl (switch-curl dos portlibs do devkitPro).
// O User-Agent é genérico (nada do usuário vai nas requisições).
#include <curl/curl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef RHL_TESTE_PC
#include <switch.h>
#endif

#include "rede.h"
#include "registro.h"
#include "util.h"

#define UA       "RH-Launcher-Updater"
#define MAX_MEM  (8u << 20)

static bool g_ok;

bool rede_iniciar(void)
{
    if (g_ok)
        return true;
#ifndef RHL_TESTE_PC
    Result rc = socketInitializeDefault();
    if (R_FAILED(rc)) {
        registro_erro("socketInitializeDefault", rc);
        return false;
    }
#endif
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        registro("ERRO curl_global_init");
#ifndef RHL_TESTE_PC
        socketExit();
#endif
        return false;
    }
    g_ok = true;
    return true;
}

void rede_fechar(void)
{
    if (!g_ok)
        return;
    curl_global_cleanup();
#ifndef RHL_TESTE_PC
    socketExit();
#endif
    g_ok = false;
}

static void opcoes(CURL *c, const char *url, bool api, struct curl_slist **cab)
{
    curl_easy_setopt(c, CURLOPT_URL, url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, UA);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 8L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 512L);   // menos de 512 B/s por 45 s = erro
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 45L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 0L);
    if (api) {
        *cab = curl_slist_append(*cab, "Accept: application/vnd.github+json");
        *cab = curl_slist_append(*cab, "X-GitHub-Api-Version: 2022-11-28");
    } else {
        *cab = curl_slist_append(*cab, "Accept: application/octet-stream");
    }
    curl_easy_setopt(c, CURLOPT_HTTPHEADER, *cab);
}

typedef struct {
    char  *buf;
    size_t n, cap;
    bool   grande;
} Mem;

static size_t gravar_mem(char *p, size_t t, size_t n, void *ud)
{
    Mem *m = ud;
    size_t k = t * n;
    if (m->n + k + 1 > MAX_MEM) {
        m->grande = true;
        return 0;
    }
    if (m->n + k + 1 > m->cap) {
        size_t cap = m->cap ? m->cap * 2 : 64 * 1024;
        while (cap < m->n + k + 1)
            cap *= 2;
        char *nb = realloc(m->buf, cap);
        if (!nb)
            return 0;
        m->buf = nb;
        m->cap = cap;
    }
    memcpy(m->buf + m->n, p, k);
    m->n += k;
    m->buf[m->n] = '\0';
    return k;
}

char *rede_get(const char *url, bool api, size_t *tam, long *http, char *erro, size_t tam_erro)
{
    *http = 0;
    erro[0] = '\0';
    CURL *c = curl_easy_init();
    if (!c) {
        snprintf(erro, tam_erro, "Sem memória para a internet");
        return NULL;
    }
    struct curl_slist *cab = NULL;
    Mem m = { 0 };
    opcoes(c, url, api, &cab);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, gravar_mem);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &m);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 60L);
    CURLcode r = curl_easy_perform(c);
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, http);
    curl_slist_free_all(cab);
    curl_easy_cleanup(c);
    if (r != CURLE_OK) {
        snprintf(erro, tam_erro, "%s", m.grande ? "Resposta grande demais" : curl_easy_strerror(r));
        registro("rede: GET %s: %s", url, erro);
        free(m.buf);
        return NULL;
    }
    if (!m.buf) {
        m.buf = calloc(1, 1);
        m.n = 0;
    }
    if (tam)
        *tam = m.n;
    return m.buf;
}

typedef struct {
    FILE         *f;
    RedeProgresso cb;
    void         *ctx;
    bool          cancelou;
    bool          erro_disco;
} Arq;

static size_t gravar_arq(char *p, size_t t, size_t n, void *ud)
{
    Arq *a = ud;
    size_t k = fwrite(p, t, n, a->f);
    if (k != n)
        a->erro_disco = true;
    return k * t;
}

static int progresso(void *ud, curl_off_t total, curl_off_t feito, curl_off_t ut, curl_off_t un)
{
    (void)ut;
    (void)un;
    Arq *a = ud;
    if (a->cb && a->cb(a->ctx, (uint64_t)feito, (uint64_t)total)) {
        a->cancelou = true;
        return 1;
    }
    return 0;
}

bool rede_baixar(const char *url, const char *arquivo, RedeProgresso cb, void *ctx, char *erro, size_t tam_erro)
{
    erro[0] = '\0';
    char parcial[800];
    snprintf(parcial, sizeof parcial, "%s.parcial", arquivo);
    util_criar_pastas_de(arquivo);
    Arq a = { .f = fopen(parcial, "wb"), .cb = cb, .ctx = ctx };
    if (!a.f) {
        snprintf(erro, tam_erro, "Não consegui criar o arquivo no microSD");
        return false;
    }
    setvbuf(a.f, NULL, _IOFBF, 256 * 1024);
    CURL *c = curl_easy_init();
    if (!c) {
        fclose(a.f);
        remove(parcial);
        snprintf(erro, tam_erro, "Sem memória para a internet");
        return false;
    }
    struct curl_slist *cab = NULL;
    opcoes(c, url, false, &cab);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, gravar_arq);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, &a);
    curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, progresso);
    curl_easy_setopt(c, CURLOPT_XFERINFODATA, &a);
    curl_easy_setopt(c, CURLOPT_BUFFERSIZE, 128L * 1024L);
    CURLcode r = curl_easy_perform(c);
    long http = 0;
    curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &http);
    curl_slist_free_all(cab);
    curl_easy_cleanup(c);
    bool fechou = fclose(a.f) == 0;
    bool ok = r == CURLE_OK && http >= 200 && http < 300 && fechou && !a.erro_disco;
    if (!ok) {
        if (a.cancelou)
            snprintf(erro, tam_erro, "Cancelado");
        else if (a.erro_disco || !fechou)
            snprintf(erro, tam_erro, "Erro ao gravar no microSD (cheio?)");
        else if (r != CURLE_OK)
            snprintf(erro, tam_erro, "%s", curl_easy_strerror(r));
        else
            snprintf(erro, tam_erro, "O GitHub respondeu %ld", http);
        registro("rede: download %s: %s", url, erro);
        remove(parcial);
        return false;
    }
    remove(arquivo);
    if (rename(parcial, arquivo) != 0) {
        snprintf(erro, tam_erro, "Não consegui renomear o download");
        remove(parcial);
        return false;
    }
    return true;
}
