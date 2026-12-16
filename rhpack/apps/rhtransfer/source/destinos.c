// RH Transfer — destinos e nomes de arquivo (notas 4.6).
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "destinos.h"

static const Destino g_destinos[] = {
    { "jogos",    "Jogos para instalar", "/rhpack/instalar/", ".nsp .nsz .xci .xcz" },
    { "homebrew", "Homebrew",            "/switch/",          ".nro" },
    { "temas",    "Temas",               "/themes/",          ".nxtheme" },
};
#define N_DESTINOS (int)(sizeof g_destinos / sizeof g_destinos[0])

const Destino *destino_por_chave(const char *chave)
{
    for (int i = 0; i < N_DESTINOS; i++)
        if (strcmp(chave, g_destinos[i].chave) == 0)
            return &g_destinos[i];
    return NULL;
}

const Destino *destino_numero(int i)
{
    return i >= 0 && i < N_DESTINOS ? &g_destinos[i] : NULL;
}

static int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool destino_decodificar(const char *ent, char *sai, size_t tam)
{
    size_t j = 0;
    for (const char *p = ent; *p; p++) {
        if (j + 1 >= tam)
            return false;
        if (*p == '%') {
            int a = hex(p[1]), b = a < 0 ? -1 : hex(p[2]);
            if (a < 0 || b < 0)
                return false;
            sai[j++] = (char)(a * 16 + b);
            p += 2;
        } else {
            sai[j++] = *p;   // "+" fica "+": a página usa encodeURIComponent (espaço = %20)
        }
    }
    sai[j] = '\0';
    return true;
}

// UTF-8 válido (sem sequências longas demais nem substitutos).
static bool utf8_valido(const unsigned char *s)
{
    while (*s) {
        unsigned c = *s;
        int n;
        uint32_t cp;
        if (c < 0x80) { s++; continue; }
        else if ((c & 0xE0) == 0xC0) { n = 1; cp = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { n = 2; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { n = 3; cp = c & 0x07; }
        else return false;
        for (int i = 1; i <= n; i++) {
            if ((s[i] & 0xC0) != 0x80)
                return false;
            cp = (cp << 6) | (s[i] & 0x3F);
        }
        if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) ||
            cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        s += n + 1;
    }
    return true;
}

int destino_conferir_nome(const Destino *d, const char *nome, char *motivo, size_t tam)
{
    size_t n = strlen(nome);
    if (n == 0 || n > DESTINO_NOME_MAX) {
        snprintf(motivo, tam, n ? "Nome grande demais (máximo %d bytes)." : "Arquivo sem nome.",
                 DESTINO_NOME_MAX);
        return 400;
    }
    if (strcmp(nome, ".") == 0 || strcmp(nome, "..") == 0 || strstr(nome, "..")) {
        snprintf(motivo, tam, "Nome com \"..\" não é aceito.");
        return 400;
    }
    for (const unsigned char *p = (const unsigned char *)nome; *p; p++) {
        if (*p < 0x20 || *p == 0x7F || strchr("\\/:*?\"<>|", *p)) {
            snprintf(motivo, tam, "O nome não pode ter \\ / : * ? \" < > | nem caracteres de controle.");
            return 400;
        }
    }
    if (nome[0] == ' ' || nome[n - 1] == ' ' || nome[n - 1] == '.') {
        snprintf(motivo, tam, "O nome não pode começar com espaço nem terminar com espaço ou ponto.");
        return 400;
    }
    if (!utf8_valido((const unsigned char *)nome)) {
        snprintf(motivo, tam, "Nome com letras inválidas.");
        return 400;
    }

    // Extensão: conferida sem diferenciar maiúsculas, contra a lista do destino.
    const char *ext = strrchr(nome, '.');
    if (ext && ext != nome) {
        char lista[64];
        snprintf(lista, sizeof lista, "%s", d->aceita);
        for (char *t = strtok(lista, " "); t; t = strtok(NULL, " "))
            if (strcasecmp(ext, t) == 0)
                return 0;
    }
    if (ext && strcasecmp(ext, ".szs") == 0)
        snprintf(motivo, tam, "Temas .szs não são aceitos no RH Pack. %s aceita só %s.",
                 d->rotulo, d->aceita);
    else
        snprintf(motivo, tam, "%s aceita só %s.", d->rotulo, d->aceita);
    return 415;
}
