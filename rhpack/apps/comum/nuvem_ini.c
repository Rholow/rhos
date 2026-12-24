// RH Pack — o nuvem.ini do RH-Emu (ver nuvem_ini.h).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nuvem_ini.h"

void nuvem_limpar(NuvemCliente *c)
{
    volatile char *p = (volatile char *)c;
    for (size_t i = 0; i < sizeof *c; i++)
        p[i] = 0;
}

static bool borda(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '"' || c == '\'';
}

// Copia [a, b) sem as bordas (como o sem_bordas do RH-Emu). false se não coube.
static bool copiar_sem_bordas(const char *a, const char *b, char *sai, size_t tam)
{
    while (a < b && borda(*a))
        a++;
    while (b > a && borda(b[-1]))
        b--;
    size_t n = (size_t)(b - a);
    if (n >= tam)
        return false;
    memcpy(sai, a, n);
    sai[n] = '\0';
    return true;
}

static bool igual_sem_caixa(const char *a, size_t n, const char *b)
{
    if (strlen(b) != n)
        return false;
    for (size_t i = 0; i < n; i++) {
        char x = a[i];
        if (x >= 'A' && x <= 'Z')
            x = (char)(x + 32);
        if (x != b[i])
            return false;
    }
    return true;
}

// "chave": "valor" num .json (o do Google: {"installed":{"client_id":"...","client_secret":"..."}}).
static bool json_valor(const char *t, const char *fim, const char *chave, char *sai, size_t tam, bool *cabe)
{
    size_t n = strlen(chave);
    for (const char *p = t; p + n + 2 <= fim; p++) {
        if (*p != '"' || strncmp(p + 1, chave, n) != 0 || p[n + 1] != '"')
            continue;
        const char *q = p + n + 2;
        while (q < fim && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n'))
            q++;
        if (q >= fim || *q != ':')
            continue;
        q++;
        while (q < fim && (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n'))
            q++;
        if (q >= fim || *q != '"')
            return false;
        const char *ini = ++q;
        while (q < fim && *q != '"' && *q != '\\')
            q++;
        if (q >= fim || *q != '"')
            return false;   // escape ou sem fim: não é um valor do Google
        *cabe = copiar_sem_bordas(ini, q, sai, tam);
        return true;
    }
    return false;
}

static bool so_letras(const char *s, const char *extra)
{
    for (; *s; s++) {
        char c = *s;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr(extra, c);
        if (!ok || c == '\0')
            return false;
    }
    return true;
}

bool nuvem_conferir(const char *id, const char *seg, char *motivo, size_t tam)
{
    size_t ni = strlen(id), nf = strlen(NUVEM_FIM_ID), ns = strlen(seg), np = strlen(NUVEM_INICIO);
    if (!ni && !ns) {
        snprintf(motivo, tam, "Faltam o ID do cliente e a chave secreta.");
        return false;
    }
    if (!ni) {
        snprintf(motivo, tam, "Falta o ID do cliente.");
        return false;
    }
    if (!ns) {
        snprintf(motivo, tam, "Falta a chave secreta.");
        return false;
    }
    if (ni <= nf || strcmp(id + ni - nf, NUVEM_FIM_ID) != 0 || !so_letras(id, "-._")) {
        snprintf(motivo, tam, "O ID do cliente tem de terminar em %s.", NUVEM_FIM_ID);
        return false;
    }
    if (ns <= np + 8 || strncmp(seg, NUVEM_INICIO, np) != 0 || !so_letras(seg, "-_")) {
        snprintf(motivo, tam, "A chave secreta tem de começar com %s.", NUVEM_INICIO);
        return false;
    }
    return true;
}

bool nuvem_ler(const char *t, size_t n, NuvemCliente *c, char *motivo, size_t tam)
{
    memset(c, 0, sizeof *c);
    if (n > NUVEM_TEXTO_MAX) {
        snprintf(motivo, tam, "Texto grande demais para um nuvem.ini.");
        return false;
    }
    const char *fim = t + n;
    if (n >= 3 && (unsigned char)t[0] == 0xEF && (unsigned char)t[1] == 0xBB && (unsigned char)t[2] == 0xBF)
        t += 3;
    bool cabe_id = true, cabe_seg = true;
    if (memchr(t, '{', (size_t)(fim - t))) {
        json_valor(t, fim, "client_id", c->id, sizeof c->id, &cabe_id);
        json_valor(t, fim, "client_secret", c->segredo, sizeof c->segredo, &cabe_seg);
    } else {
        for (const char *l = t; l < fim;) {
            const char *f = memchr(l, '\n', (size_t)(fim - l));
            if (!f)
                f = fim;
            const char *a = l;
            l = f + 1;
            while (a < f && borda(*a))
                a++;
            if (a >= f || *a == ';' || *a == '#' || *a == '[')
                continue;
            const char *ig = memchr(a, '=', (size_t)(f - a));
            if (!ig)
                continue;
            const char *nb = ig;
            while (nb > a && borda(nb[-1]))
                nb--;
            if (igual_sem_caixa(a, (size_t)(nb - a), "identificador") || igual_sem_caixa(a, (size_t)(nb - a), "client_id"))
                cabe_id = copiar_sem_bordas(ig + 1, f, c->id, sizeof c->id);
            else if (igual_sem_caixa(a, (size_t)(nb - a), "segredo") || igual_sem_caixa(a, (size_t)(nb - a), "client_secret"))
                cabe_seg = copiar_sem_bordas(ig + 1, f, c->segredo, sizeof c->segredo);
        }
    }
    bool ok;
    if (!cabe_id || !cabe_seg) {
        snprintf(motivo, tam, "O ID ou a chave são grandes demais: confira o que foi colado.");
        ok = false;
    } else {
        ok = nuvem_conferir(c->id, c->segredo, motivo, tam);
    }
    if (!ok)
        nuvem_limpar(c);
    return ok;
}

void nuvem_final6(const NuvemCliente *c, char saida[8])
{
    saida[0] = '\0';
    size_t n = strlen(c->id), nf = strlen(NUVEM_FIM_ID);
    if (n <= nf + 6)
        return;
    memcpy(saida, c->id + n - nf - 6, 6);
    saida[6] = '\0';
}

size_t nuvem_texto(const NuvemCliente *c, char *s, size_t tam)
{
    int n = snprintf(s, tam,
        "; RH-Emu — saves no Google Drive (gravado pelo RH Pack). Não mande este arquivo para ninguém.\n"
        "identificador=%s\n"
        "segredo=%s\n", c->id, c->segredo);
    return n > 0 && (size_t)n < tam ? (size_t)n : 0;
}

NuvemEstado nuvem_estado(const char *caminho, NuvemCliente *saida)
{
    FILE *f = fopen(caminho, "rb");
    if (!f)
        return NUVEM_NAO_EXISTE;
    char *buf = malloc(NUVEM_TEXTO_MAX + 1);
    size_t n = buf ? fread(buf, 1, NUVEM_TEXTO_MAX + 1, f) : 0;
    fclose(f);
    if (!buf)
        return NUVEM_INCOMPLETO;
    NuvemCliente c;
    char motivo[160];
    bool ok = n <= NUVEM_TEXTO_MAX && nuvem_ler(buf, n, &c, motivo, sizeof motivo);
    memset(buf, 0, n);
    free(buf);
    if (ok && saida)
        *saida = c;
    nuvem_limpar(&c);
    return ok ? NUVEM_VALIDO : NUVEM_INCOMPLETO;
}

bool nuvem_gravar(const char *caminho, const NuvemCliente *c)
{
    char texto[NUVEM_ID_MAX + NUVEM_SEG_MAX + 256], novo[600];
    size_t n = nuvem_texto(c, texto, sizeof texto);
    bool ok = n > 0 && (size_t)snprintf(novo, sizeof novo, "%s.novo", caminho) < sizeof novo;
    if (ok) {
        FILE *f = fopen(novo, "wb");
        ok = f && fwrite(texto, 1, n, f) == n;
        if (f)
            ok = (fclose(f) == 0) && ok;
    }
    if (ok) {
        NuvemCliente lido;
        ok = nuvem_estado(novo, &lido) == NUVEM_VALIDO && !strcmp(lido.id, c->id) && !strcmp(lido.segredo, c->segredo);
        nuvem_limpar(&lido);
    }
    if (ok) {
        // O rename do FAT do Horizon não troca um arquivo que já existe: o antigo vira .antigo, o novo
        // entra no lugar e só então o antigo sai. Se a troca falhar, o antigo volta.
        char antigo[600];
        snprintf(antigo, sizeof antigo, "%s.antigo", caminho);
        remove(antigo);
        FILE *t = fopen(caminho, "rb");
        bool tinha = t != NULL;
        if (t)
            fclose(t);
        if (tinha && rename(caminho, antigo) != 0) {
            ok = false;
            remove(novo);
        } else if (rename(novo, caminho) != 0) {
            ok = false;
            remove(novo);
            if (tinha)
                rename(antigo, caminho);
        } else if (tinha) {
            remove(antigo);
        }
    } else if (n > 0) {
        remove(novo);
    }
    memset(texto, 0, sizeof texto);
    return ok;
}
