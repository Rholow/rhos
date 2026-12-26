// RH Transfer — destinos e nomes de arquivo (notas 4.6).
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "consoles_rhemu.h"
#include "destinos.h"

// As extensões de "Jogos do RH-Emu" saem da lista dos consoles (montada na primeira vez).
static char g_aceita_rhemu[256] = "";

static const Destino g_destinos[] = {
    { "jogos",    "Jogos para instalar", "/rhpack/instalar/",     ".nsp .nsz .xci .xcz", DESTINO_COMUM },
    { "homebrew", "Homebrew",            "/switch/",              ".nro",                DESTINO_COMUM },
    { "temas",    "Temas",               "/themes/",              ".nxtheme",            DESTINO_COMUM },
    { "rhemu",    "Jogos do RH-Emu",     "/switch/rhemu/jogos/",  g_aceita_rhemu,        DESTINO_RHEMU },
    { "bios",     "BIOS do RH-Emu",      "/switch/rhemu/bios/",   ".bin .rom .bios",     DESTINO_BIOS },
    { "nuvem",    "Nuvem do RH-Emu",     "/switch/rhemu/",        ".ini .json",          DESTINO_NUVEM },
};

static void montar_aceita(void)
{
    if (g_aceita_rhemu[0])
        return;
    size_t j = 0;
    for (int i = 0; i < N_CONSOLES_RHEMU; i++) {
        char lista[96];
        snprintf(lista, sizeof lista, "%s", g_consoles_rhemu[i].ext);
        for (char *t = strtok(lista, " "); t; t = strtok(NULL, " ")) {
            char com[24];
            snprintf(com, sizeof com, " %s ", t);
            char busca[sizeof g_aceita_rhemu + 2];
            snprintf(busca, sizeof busca, " %s ", g_aceita_rhemu);
            if (!strstr(busca, com) && j + strlen(t) + 2 < sizeof g_aceita_rhemu)
                j += (size_t)snprintf(g_aceita_rhemu + j, sizeof g_aceita_rhemu - j, "%s%s", j ? " " : "", t);
        }
    }
    // As faixas (.bin e .wav) vão junto com o .cue (PlayStation, Saturn).
    snprintf(g_aceita_rhemu + j, sizeof g_aceita_rhemu - j, "%s.bin .wav", j ? " " : "");
}
#define N_DESTINOS (int)(sizeof g_destinos / sizeof g_destinos[0])

const Destino *destino_por_chave(const char *chave)
{
    montar_aceita();
    for (int i = 0; i < N_DESTINOS; i++)
        if (strcmp(chave, g_destinos[i].chave) == 0)
            return &g_destinos[i];
    return NULL;
}

const Destino *destino_numero(int i)
{
    montar_aceita();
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
        char lista[256];
        snprintf(lista, sizeof lista, "%s", d->aceita);   // cabe: a maior lista tem menos de 256 bytes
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

// ---------------------------------------------------------------- Jogos do RH-Emu

const ConsoleRhemu *destino_console_numero(int i)
{
    return i >= 0 && i < N_CONSOLES_RHEMU ? &g_consoles_rhemu[i] : NULL;
}

const char *destino_consoles_json(void)
{
    return g_consoles_rhemu_json;
}

static bool aceita_ext(const ConsoleRhemu *c, const char *ext)
{
    char e[24];
    size_t n = strlen(ext);
    if (n + 3 > sizeof e)
        return false;
    e[0] = ' ';
    for (size_t i = 0; i < n; i++)
        e[i + 1] = (char)((ext[i] >= 'A' && ext[i] <= 'Z') ? ext[i] + 32 : ext[i]);
    e[n + 1] = ' ';
    e[n + 2] = '\0';
    return strstr(c->ext, e) != NULL;
}

// "PlayStation, PlayStation 2 ou PSP"
static void lista_nomes(const ConsoleRhemu **v, int n, char *s, size_t tam)
{
    size_t j = 0;
    s[0] = '\0';
    for (int i = 0; i < n && j < tam; i++)
        j += (size_t)snprintf(s + j, tam - j, "%s%s%s", i == 0 ? "" : i == n - 1 ? " ou " : ", ", v[i]->nome,
                              v[i]->pronto ? "" : " (em breve)");
}

int destino_console(const char *nome, const char *pedido, const ConsoleRhemu **saida, char *motivo, size_t tam)
{
    *saida = NULL;
    const char *ext = strrchr(nome, '.');
    if (!ext || ext == nome) {
        snprintf(motivo, tam, "Arquivo sem extensão.");
        return 415;
    }
    bool bin = strcasecmp(ext, ".bin") == 0 || strcasecmp(ext, ".wav") == 0;   // faixas de um .cue
    const ConsoleRhemu *cand[N_CONSOLES_RHEMU];
    int n = 0;
    for (int i = 0; i < N_CONSOLES_RHEMU; i++)
        if (aceita_ext(&g_consoles_rhemu[i], bin ? ".cue" : ext))
            cand[n++] = &g_consoles_rhemu[i];
    char nomes[300];
    lista_nomes(cand, n, nomes, sizeof nomes);
    if (n == 0) {
        snprintf(motivo, tam, "Nenhum console do RH-Emu abre %s.", ext);
        return 415;
    }
    if (pedido && pedido[0]) {
        for (int i = 0; i < n; i++)
            if (strcmp(cand[i]->id, pedido) == 0) {
                *saida = cand[i];
                return 0;
            }
        const ConsoleRhemu *outro = NULL;
        for (int i = 0; i < N_CONSOLES_RHEMU; i++)
            if (strcmp(g_consoles_rhemu[i].id, pedido) == 0)
                outro = &g_consoles_rhemu[i];
        if (!outro)
            snprintf(motivo, tam, "Console desconhecido.");
        else if (bin)
            snprintf(motivo, tam, "O %s vai junto com o .cue, e %s não usa .cue. Escolha: %s.", ext, outro->nome, nomes);
        else
            snprintf(motivo, tam, "%s não abre %s. Escolha: %s.", outro->nome, ext, nomes);
        return 415;
    }
    if (bin) {
        snprintf(motivo, tam, "O %s vai junto com o .cue: mande os dois juntos e escolha o console (%s).", ext, nomes);
        return 400;
    }
    if (n > 1) {
        snprintf(motivo, tam, "%s serve para mais de um console: escolha %s.", ext, nomes);
        return 400;
    }
    *saida = cand[0];
    return 0;
}
