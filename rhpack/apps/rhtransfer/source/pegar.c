// RH Transfer — "Pegar do console" (ver pegar.h).
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "gravar.h"
#include "pegar.h"

typedef struct {
    const char *grupo;
    const char *pasta;     // "switch/rhemu/" (com a barra no fim)
    const char *padrao;    // nome exato ou com um "*" ("comparacao-*.txt"); "*" nunca pega "/"
} Fonte;

static const Fonte g_fontes[] = {
    { "RH-Emu",                     "switch/rhemu/",               "log.txt" },
    { "RH-Emu",                     "switch/rhemu/",               "log-anterior.txt" },
    { "RH-Emu",                     "switch/rhemu/",               "comparacao-*.txt" },
    // v0.4 (D4-1): só números do jogo e do console, nada da conta.
    { "RH-Emu",                     "switch/rhemu/",               "medidas.txt" },
    { "RH-Emu",                     "switch/rhemu/",               "teste-velocidade.txt" },
    // Prompt S (D-541): os números do "Teste de som" e o som que ele tocou (nosso, uns 2 MB).
    { "RH-Emu",                     "switch/rhemu/",               "teste-som.txt" },
    { "RH-Emu",                     "switch/rhemu/",               "teste-som.wav" },
    { "RH Boot",                    "rhpack/logs/",                "rhboot-emunand.txt" },
    { "RH Boot",                    "rhpack/logs/",                "rhboot-emunand-anterior.txt" },
    { "Relatório do teste",         "rhpack/relatorio/",           "relatorio-*.txt" },
    // Os logs dos apps do RH (D3-18): só o registro deles, sem conta, chave nem o ID do Google (no máximo os 6
    // últimos caracteres).
    { "Apps do RH",                 "switch/rh-launcher/",         "log.txt" },
    { "Apps do RH",                 "switch/rhsetup/",             "log.txt" },
    { "Apps do RH",                 "switch/rh-transfer/",         "log.txt" },
    { "Atmosphère: erros",          "atmosphere/crash_reports/",   "*.log" },
    { "Atmosphère: erros",          "atmosphere/fatal_errors/",    "*.bin" },
    { "Atmosphère: erros",          "atmosphere/fatal_errors/",    "*.log" },
    { "Atmosphère: erros",          "atmosphere/fatal_reports/",   "*.log" },
};
#define N_FONTES (int)(sizeof g_fontes / sizeof g_fontes[0])

// Só um "*" no padrão; o nome não tem "/".
static bool casa(const char *padrao, const char *nome)
{
    if (strchr(nome, '/') || strchr(nome, '\\') || !nome[0] || nome[0] == '.')
        return false;
    const char *e = strchr(padrao, '*');
    if (!e)
        return strcasecmp(padrao, nome) == 0;
    size_t a = (size_t)(e - padrao), b = strlen(e + 1), n = strlen(nome);
    return n >= a + b && strncasecmp(padrao, nome, a) == 0 && strcasecmp(nome + n - b, e + 1) == 0;
}

static bool contem_sem_caixa(const char *s, const char *p)
{
    size_t n = strlen(p);
    for (; *s; s++)
        if (strncasecmp(s, p, n) == 0)
            return true;
    return false;
}

bool pegar_proibido(const char *rel)
{
    static const char *nunca[] = { "nuvem.ini", "nuvem/", "conquistas/", "conta.txt", ".keys", "prod.keys",
                                   "bios/", "emummc", "backup/", "prodinfo", "boot0", "boot1", NULL };
    for (int i = 0; nunca[i]; i++)
        if (contem_sem_caixa(rel, nunca[i]))
            return true;
    return strstr(rel, "..") != NULL;
}

static bool tamanho_de(const char *rel, uint64_t *bytes)
{
    char p[700], c[700];
    snprintf(c, sizeof c, "/%s", rel);
    gravar_stdio(c, p, sizeof p);
    struct stat st;
    if (stat(p, &st) != 0 || !S_ISREG(st.st_mode))
        return false;
    *bytes = (uint64_t)st.st_size;
    return true;
}

bool pegar_permitido(const char *rel)
{
    if (!rel || pegar_proibido(rel))
        return false;
    bool lista = false;
    for (int i = 0; i < N_FONTES && !lista; i++) {
        size_t n = strlen(g_fontes[i].pasta);
        lista = strncmp(rel, g_fontes[i].pasta, n) == 0 && casa(g_fontes[i].padrao, rel + n);
    }
    uint64_t b;
    return lista && tamanho_de(rel, &b) && b <= PEGAR_MAX_ARQUIVO;
}

void pegar_nome_download(const char *rel, char *s, size_t tam)
{
    const char *base = strrchr(rel, '/');
    base = base ? base + 1 : rel;
    // Vários se chamam log.txt: o download leva o nome do app na frente ("rhemu-log.txt", "rhsetup-log.txt").
    static const char *pref[][2] = { { "switch/rhemu/", "rhemu-" }, { "switch/rh-launcher/", "rh-launcher-" },
                                     { "switch/rhsetup/", "rhsetup-" }, { "switch/rh-transfer/", "rh-transfer-" } };
    const char *p = "";
    for (size_t i = 0; i < sizeof pref / sizeof pref[0]; i++)
        if (strncmp(rel, pref[i][0], strlen(pref[i][0])) == 0)
            p = pref[i][1];
    snprintf(s, tam, "%s%s", p, base);
}

// Texto para dentro de uma string JSON (o nome vem do microSD).
static size_t json_texto(char *s, size_t tam, const char *t)
{
    size_t j = 0;
    for (const unsigned char *p = (const unsigned char *)t; *p && j + 7 < tam; p++) {
        if (*p == '"' || *p == '\\') {
            s[j++] = '\\';
            s[j++] = (char)*p;
        } else if (*p < 0x20) {
            j += (size_t)snprintf(s + j, tam - j, "\\u%04x", *p);
        } else {
            s[j++] = (char)*p;
        }
    }
    s[j] = '\0';
    return j;
}

size_t pegar_listar(char *json, size_t tam)
{
    size_t j = (size_t)snprintf(json, tam, "{\"ok\":true,\"arquivos\":[");
    int total = 0;
    for (int i = 0; i < N_FONTES; i++) {
        const Fonte *f = &g_fontes[i];
        char pasta[600], c[600];
        snprintf(c, sizeof c, "/%s", f->pasta);
        gravar_stdio(c, pasta, sizeof pasta);
        DIR *d = opendir(pasta);
        if (!d)
            continue;
        int n = 0;
        struct dirent *e;
        while ((e = readdir(d)) && n < PEGAR_MAX_POR_PASTA) {
            if (!casa(f->padrao, e->d_name))
                continue;
            char rel[600];
            snprintf(rel, sizeof rel, "%s%s", f->pasta, e->d_name);
            uint64_t b = 0;
            if (pegar_proibido(rel) || !tamanho_de(rel, &b) || b > PEGAR_MAX_ARQUIVO)
                continue;
            char a[1300], nome[700], g[120];
            json_texto(a, sizeof a, rel);
            json_texto(nome, sizeof nome, e->d_name);
            json_texto(g, sizeof g, f->grupo);
            int k = snprintf(json + j, tam - j, "%s{\"grupo\":\"%s\",\"a\":\"%s\",\"nome\":\"%s\",\"bytes\":%llu}",
                             total ? "," : "", g, a, nome, (unsigned long long)b);
            if (k < 0 || (size_t)k >= tam - j - 4) {
                closedir(d);
                return 0;
            }
            j += (size_t)k;
            n++;
            total++;
        }
        closedir(d);
    }
    int k = snprintf(json + j, tam - j, "]}");
    return k > 0 && (size_t)k < tam - j ? j + (size_t)k : 0;
}
