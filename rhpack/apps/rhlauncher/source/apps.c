// RH Launcher — procura os .nro, lê o NACP e o ícone da seção de assets, guarda favoritos e
// recentes em rhlauncher.ini e lê a lista de apps pesados (pesados.txt).
//
// Formato do .nro (switchbrew.org/wiki/NRO): cabeçalho "NRO0" em 0x10, tamanho do NRO (u32) em
// 0x18. Logo depois do NRO vem a seção de assets: "ASET", versão (u32) e três pares
// (deslocamento u64, tamanho u64) — ícone JPEG, NACP e RomFS —, contados a partir do "ASET".
// NACP: 16 idiomas × (nome 0x200 + autor 0x100) e a versão de exibição em 0x3060 (0x10 bytes).
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#ifndef RHL_TESTE_PC
#include <switch.h>
#endif

#include "apps.h"
#include "meusapps.h"
#include "registro.h"

#define NACP_TAM        0x4000
#define NACP_IDIOMAS    16
#define NACP_ENTRADA    0x300
#define NACP_VERSAO_OFS 0x3060
#define NACP_PT_BR      15   // BrazilianPortuguese, usado no PC (no console vale o idioma do sistema)

static const char *FIXOS_ARQ[RHL_N_FIXOS]  = { RHL_FIXO_0_ARQ, RHL_FIXO_1_ARQ };
static const char *FIXOS_NOME[RHL_N_FIXOS] = { RHL_FIXO_0_NOME, RHL_FIXO_1_NOME };
static const char *NOMES_ARQ[RHL_N_NOMES]   = RHL_NOMES_ARQ;
static const char *NOMES_NOME[RHL_N_NOMES]  = RHL_NOMES_NOME;
static const char *PESADOS_PADRAO[RHL_N_PESADOS_PADRAO] = RHL_PESADOS_PADRAO;

static void caminho_sd(char *s, size_t tam, const char *rel)
{
    snprintf(s, tam, "%s%s", rhl_sd(), rel);
}

static bool termina_com_nro(const char *n)
{
    size_t l = strlen(n);
    return l > 4 && strcasecmp(n + l - 4, ".nro") == 0;
}

// Copia texto do NACP (pode não ter '\0' no fim do campo) e tira espaços das pontas.
static void copiar_campo(char *dst, size_t tam, const uint8_t *src, size_t max)
{
    size_t n = 0;
    while (n < max && src[n])
        n++;
    if (n >= tam)
        n = tam - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
    while (n > 0 && isspace((unsigned char)dst[n - 1]))
        dst[--n] = '\0';
    size_t ini = 0;
    while (dst[ini] && isspace((unsigned char)dst[ini]))
        ini++;
    if (ini)
        memmove(dst, dst + ini, n - ini + 1);
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t le64(const uint8_t *p)
{
    return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32;
}

// Escolhe o idioma do NACP: no console, o do sistema (nacpGetLanguageEntry, que cai no primeiro
// preenchido); no PC, português do Brasil e depois o primeiro preenchido.
static int idioma_nacp(uint8_t *nacp)
{
#ifndef RHL_TESTE_PC
    NacpLanguageEntry *e = NULL;
    if (R_SUCCEEDED(nacpGetLanguageEntry((NacpStruct *)nacp, &e)) && e)
        return (int)(((uint8_t *)e - nacp) / NACP_ENTRADA);
#endif
    if (nacp[NACP_PT_BR * NACP_ENTRADA])
        return NACP_PT_BR;
    for (int i = 0; i < NACP_IDIOMAS; i++)
        if (nacp[i * NACP_ENTRADA])
            return i;
    return -1;
}

// Lê nome, autor, versão e a posição do ícone. Sem assets/NACP fica o nome do arquivo.
static void ler_nro(App *a)
{
    snprintf(a->nome, sizeof a->nome, "%.*s", (int)(strlen(a->arquivo) - 4), a->arquivo);
    a->autor[0] = a->versao[0] = '\0';
    a->icone_ofs = a->icone_tam = 0;

    FILE *f = fopen(a->caminho, "rb");
    if (!f)
        return;
    uint8_t cab[0x20], aset[0x38];
    struct stat st;
    if (fstat(fileno(f), &st) != 0 || fread(cab, 1, sizeof cab, f) != sizeof cab ||
        memcmp(cab + 0x10, "NRO0", 4) != 0)
        goto fim;
    uint64_t tam_arq = (uint64_t)st.st_size;
    uint64_t base = le32(cab + 0x18);
    if (base + sizeof aset > tam_arq || fseek(f, (long)base, SEEK_SET) != 0 ||
        fread(aset, 1, sizeof aset, f) != sizeof aset || memcmp(aset, "ASET", 4) != 0)
        goto fim;
    uint64_t ico_ofs = le64(aset + 0x08), ico_tam = le64(aset + 0x10);
    uint64_t nacp_ofs = le64(aset + 0x18), nacp_tam = le64(aset + 0x20);
    if (ico_tam > 0 && ico_tam <= 512 * 1024 && base + ico_ofs + ico_tam <= tam_arq) {
        a->icone_ofs = base + ico_ofs;
        a->icone_tam = ico_tam;
    }
    if (nacp_tam >= NACP_TAM && base + nacp_ofs + NACP_TAM <= tam_arq) {
        static uint8_t nacp[NACP_TAM];
        if (fseek(f, (long)(base + nacp_ofs), SEEK_SET) == 0 && fread(nacp, 1, NACP_TAM, f) == NACP_TAM) {
            int i = idioma_nacp(nacp);
            if (i >= 0) {
                char nome[0x201];
                copiar_campo(nome, sizeof nome, nacp + i * NACP_ENTRADA, 0x200);
                if (nome[0])
                    snprintf(a->nome, sizeof a->nome, "%s", nome);
                copiar_campo(a->autor, sizeof a->autor, nacp + i * NACP_ENTRADA + 0x200, 0x100);
            }
            copiar_campo(a->versao, sizeof a->versao, nacp + NACP_VERSAO_OFS, 0x10);
        }
    }
fim:
    fclose(f);
}

void *app_ler_icone(const App *a, size_t *tam)
{
    if (!a->existe || !a->icone_tam)
        return NULL;
    FILE *f = fopen(a->caminho, "rb");
    if (!f)
        return NULL;
    void *buf = malloc((size_t)a->icone_tam);
    if (buf && (fseek(f, (long)a->icone_ofs, SEEK_SET) != 0 ||
                fread(buf, 1, (size_t)a->icone_tam, f) != (size_t)a->icone_tam)) {
        free(buf);
        buf = NULL;
    }
    fclose(f);
    if (buf)
        *tam = (size_t)a->icone_tam;
    return buf;
}

// ------------------------------------------------------------------ procura dos .nro

static void adicionar(Biblioteca *b, const char *rel, const char *arquivo)
{
    if (b->n_apps >= RHL_MAX_APPS + RHL_N_FIXOS)
        return;
    App *a = &b->apps[b->n_apps];
    memset(a, 0, sizeof *a);
    snprintf(a->rel, sizeof a->rel, "%s", rel);
    caminho_sd(a->caminho, sizeof a->caminho, rel);
    snprintf(a->arquivo, sizeof a->arquivo, "%s", arquivo);
    a->existe = true;
    a->fixo = -1;
    ler_nro(a);
    for (int k = 0; k < RHL_N_NOMES; k++)   // nome do RH no lugar do nome do NACP
        if (strcasecmp(arquivo, NOMES_ARQ[k]) == 0)
            snprintf(a->nome, sizeof a->nome, "%s", NOMES_NOME[k]);
    b->n_apps++;
}

static bool nome_valido(const char *n)
{
    return n[0] != '.';   // pula ocultos e os "._arquivo" que o macOS deixa
}

static bool eh_pasta(const char *caminho)
{
    struct stat st;
    return stat(caminho, &st) == 0 && S_ISDIR(st.st_mode);
}

// sdmc:/switch/*.nro e sdmc:/switch/<pasta>/*.nro (um nível abaixo, como o hbmenu), menos switch/MeusApps/.
static void procurar(Biblioteca *b)
{
    char base[512];
    caminho_sd(base, sizeof base, RHL_SWITCH);
    DIR *d = opendir(base);
    if (!d) {
        registro("sem a pasta /switch/");
        return;
    }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!nome_valido(e->d_name) || strcmp(e->d_name, "..") == 0)
            continue;
        char rel[512], completo[512];
        snprintf(rel, sizeof rel, RHL_SWITCH "/%s", e->d_name);
        caminho_sd(completo, sizeof completo, rel);
        if (termina_com_nro(e->d_name) && !eh_pasta(completo)) {
            if (strcasecmp(e->d_name, RHL_PROPRIO) != 0)
                adicionar(b, rel, e->d_name);
            continue;
        }
        if (!eh_pasta(completo))
            continue;
        if (strcasecmp(e->d_name, RHL_MEUSAPPS_PASTA) == 0)
            continue;   // switch/MeusApps/: só cópias dos .nro (D3-32), não aparecem duas vezes
        DIR *s = opendir(completo);
        if (!s)
            continue;
        struct dirent *e2;
        while ((e2 = readdir(s))) {
            if (!nome_valido(e2->d_name) || !termina_com_nro(e2->d_name) ||
                strcasecmp(e2->d_name, RHL_PROPRIO) == 0)
                continue;
            char rel2[512], comp2[512];
            snprintf(rel2, sizeof rel2, "%s/%s", rel, e2->d_name);
            caminho_sd(comp2, sizeof comp2, rel2);
            if (!eh_pasta(comp2))
                adicionar(b, rel2, e2->d_name);
        }
        closedir(s);
    }
    closedir(d);
}

// ------------------------------------------------------------------ pesados.txt

static void pesados_padrao(const char *arq)
{
    char pasta[512];
    caminho_sd(pasta, sizeof pasta, RHL_SWITCH);
    mkdir(pasta, 0777);
    caminho_sd(pasta, sizeof pasta, RHL_PASTA);   // a pasta pode não existir ainda
    mkdir(pasta, 0777);
    FILE *f = fopen(arq, "w");
    if (!f)
        return;
    fputs("# RH Launcher - apps pesados: um nome de arquivo .nro por linha.\n"
          "# Abertos pelo Album, estes mostram o aviso de que precisam de memoria cheia\n"
          "# (abrir segurando R em qualquer jogo, ou pelo app fixo do RH Setup). Linhas com # sao ignoradas.\n", f);
    for (int k = 0; k < RHL_N_PESADOS_PADRAO; k++)
        fprintf(f, "%s\n", PESADOS_PADRAO[k]);
    fclose(f);
    registro("pesados.txt criado com o padrão");
}

static void ler_pesados(Biblioteca *b)
{
    char arq[512];
    caminho_sd(arq, sizeof arq, RHL_PESADOS);
    FILE *f = fopen(arq, "r");
    if (!f) {
        pesados_padrao(arq);
        f = fopen(arq, "r");
    }
    if (!f) {   // sem SD gravável: usa o padrão só na memória
        for (int k = 0; k < RHL_N_PESADOS_PADRAO; k++)
            snprintf(b->pesados[k], sizeof b->pesados[0], "%s", PESADOS_PADRAO[k]);
        b->n_pesados = RHL_N_PESADOS_PADRAO;
        return;
    }
    char l[512];
    while (fgets(l, sizeof l, f) && b->n_pesados < RHL_MAX_PESADOS) {
        char nome[256];
        copiar_campo(nome, sizeof nome, (const uint8_t *)l, sizeof l);
        size_t n = strlen(nome);
        while (n && (nome[n - 1] == '\r' || nome[n - 1] == '\n'))
            nome[--n] = '\0';
        if (!n || nome[0] == '#' || nome[0] == ';')
            continue;
        // aceita com ou sem ".nro" e com caminho ("/switch/x/App.nro" vale como "App.nro")
        const char *barra = strrchr(nome, '/');
        const char *so = barra ? barra + 1 : nome;
        if (!*so)
            continue;
        snprintf(b->pesados[b->n_pesados], sizeof b->pesados[0], "%s%s", so,
                 termina_com_nro(so) ? "" : ".nro");
        b->n_pesados++;
    }
    fclose(f);
}

// ------------------------------------------------------------------ rhlauncher.ini
//
//   [favoritos]
//   app=/switch/DBI/DBI.nro
//   [recentes]
//   app=/switch/rh-transfer/rh-transfer.nro      (o mais novo primeiro)

static void ler_ini(Biblioteca *b)
{
    char arq[512];
    caminho_sd(arq, sizeof arq, RHL_INI);
    FILE *f = fopen(arq, "r");
    if (!f)
        return;
    char l[600];
    int secao = 0;   // 1 = favoritos, 2 = recentes
    while (fgets(l, sizeof l, f)) {
        char t[600];
        copiar_campo(t, sizeof t, (const uint8_t *)l, sizeof l);
        if (!t[0] || t[0] == ';' || t[0] == '#')
            continue;
        if (t[0] == '[') {
            secao = strncasecmp(t, "[favoritos]", 11) == 0 ? 1 : strncasecmp(t, "[recentes]", 10) == 0 ? 2 : 0;
            continue;
        }
        if (strncasecmp(t, "app=", 4) != 0 || !t[4])
            continue;
        const char *v = t + 4;
        if (strncmp(v, "sdmc:", 5) == 0)
            v += 5;
        if (secao == 1 && b->n_favoritos < RHL_MAX_FAVORITOS)
            snprintf(b->favoritos[b->n_favoritos++], 512, "%s", v);
        else if (secao == 2 && b->n_recentes < RHL_MAX_RECENTES)
            snprintf(b->recentes[b->n_recentes++], 512, "%s", v);
    }
    fclose(f);
}

bool biblioteca_salvar(const Biblioteca *b)
{
    char pasta[512], arq[512], tmp[520];
    caminho_sd(pasta, sizeof pasta, RHL_SWITCH);
    mkdir(pasta, 0777);
    caminho_sd(pasta, sizeof pasta, RHL_PASTA);
    mkdir(pasta, 0777);
    caminho_sd(arq, sizeof arq, RHL_INI);
    snprintf(tmp, sizeof tmp, "%s.tmp", arq);
    FILE *f = fopen(tmp, "w");
    if (!f) {
        registro("ERRO: não deu para gravar %s", tmp);
        return false;
    }
    fputs("; RH Launcher - favoritos e recentes (gravado pelo app).\n", f);
    fputs("[favoritos]\n", f);
    for (int i = 0; i < b->n_favoritos; i++)
        fprintf(f, "app=%s\n", b->favoritos[i]);
    fputs("[recentes]\n", f);
    for (int i = 0; i < b->n_recentes; i++)
        fprintf(f, "app=%s\n", b->recentes[i]);
    bool ok = fflush(f) == 0;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        remove(tmp);
        return false;
    }
    remove(arq);   // o FAT do Horizon não troca um arquivo que existe no rename
    if (rename(tmp, arq) != 0) {
        registro("ERRO: não deu para renomear %s", tmp);
        return false;
    }
    return true;
}

// ------------------------------------------------------------------ montagem

static int achar_rel(const Biblioteca *b, const char *rel)
{
    for (int i = 0; i < b->n_apps; i++)
        if (b->apps[i].existe && strcasecmp(b->apps[i].rel, rel) == 0)
            return i;
    return -1;
}

static bool lista_tem(char (*l)[512], int n, const char *rel)
{
    for (int i = 0; i < n; i++)
        if (strcasecmp(l[i], rel) == 0)
            return true;
    return false;
}

static int compara_nome(const void *x, const void *y)
{
    const App *a = x, *c = y;
    int r = strcasecmp(a->nome, c->nome);
    return r ? r : strcasecmp(a->rel, c->rel);
}

void biblioteca_carregar(Biblioteca *b)
{
    memset(b, 0, sizeof *b);
    ler_pesados(b);
    ler_ini(b);
    procurar(b);
    qsort(b->apps, (size_t)b->n_apps, sizeof b->apps[0], compara_nome);

    // Fixos: o primeiro .nro com o nome certo (na /switch/ ou numa subpasta). Se faltar no
    // microSD, entra um lugar vazio, para o fixo aparecer sempre (com o aviso "não encontrado").
    for (int k = 0; k < RHL_N_FIXOS; k++) {
        int achou = -1;
        for (int i = 0; i < b->n_apps && achou < 0; i++)
            if (b->apps[i].existe && b->apps[i].fixo < 0 && strcasecmp(b->apps[i].arquivo, FIXOS_ARQ[k]) == 0)
                achou = i;
        if (achou >= 0) {
            b->apps[achou].fixo = k;
        } else if (b->n_apps < RHL_MAX_APPS + RHL_N_FIXOS) {
            App *a = &b->apps[b->n_apps++];
            memset(a, 0, sizeof *a);
            snprintf(a->nome, sizeof a->nome, "%s", FIXOS_NOME[k]);
            snprintf(a->arquivo, sizeof a->arquivo, "%s", FIXOS_ARQ[k]);
            a->fixo = k;
            a->existe = false;
        }
    }
    for (int i = 0; i < b->n_apps; i++) {
        App *a = &b->apps[i];
        a->favorito = a->existe && a->fixo < 0 && lista_tem(b->favoritos, b->n_favoritos, a->rel);
        a->pesado = false;
        for (int k = 0; k < b->n_pesados; k++)
            if (strcasecmp(a->arquivo, b->pesados[k]) == 0)
                a->pesado = true;
    }
    registro("%d apps em /switch/ (favoritos: %d, recentes: %d, pesados na lista: %d)",
             b->n_apps, b->n_favoritos, b->n_recentes, b->n_pesados);
}

int biblioteca_vista(const Biblioteca *b, Aba aba, int *ind, int max)
{
    int n = 0;
    if (aba == ABA_UPDATER || aba == ABA_AJUSTES)   // as abas do RH Updater e de Ajustes não têm apps
        return 0;
    if (aba == ABA_RECENTES) {
        for (int r = 0; r < b->n_recentes && n < max; r++) {
            int i = achar_rel(b, b->recentes[r]);
            if (i >= 0)
                ind[n++] = i;
        }
        return n;
    }
    // Fixos sempre no topo, depois os favoritos (por nome); em "Todos", o resto por nome.
    for (int k = 0; k < RHL_N_FIXOS; k++)
        for (int i = 0; i < b->n_apps && n < max; i++)
            if (b->apps[i].fixo == k) {
                ind[n++] = i;
                break;
            }
    for (int i = 0; i < b->n_apps && n < max; i++)
        if (b->apps[i].favorito)
            ind[n++] = i;
    if (aba == ABA_TODOS)
        for (int i = 0; i < b->n_apps && n < max; i++)
            if (b->apps[i].fixo < 0 && !b->apps[i].favorito)
                ind[n++] = i;
    return n;
}

bool biblioteca_favoritar(Biblioteca *b, int indice)
{
    App *a = &b->apps[indice];
    if (a->fixo >= 0 || !a->existe)
        return false;
    if (a->favorito) {
        for (int i = 0; i < b->n_favoritos; i++)
            if (strcasecmp(b->favoritos[i], a->rel) == 0) {
                memmove(b->favoritos[i], b->favoritos[i + 1], (size_t)(b->n_favoritos - i - 1) * 512);
                b->n_favoritos--;
                i--;
            }
        a->favorito = false;
    } else {
        if (b->n_favoritos >= RHL_MAX_FAVORITOS)
            return false;
        memcpy(b->favoritos[b->n_favoritos++], a->rel, sizeof a->rel);   // mesmo tamanho (512)
        a->favorito = true;
    }
    return true;
}

void biblioteca_abriu(Biblioteca *b, int indice)
{
    const App *a = &b->apps[indice];
    if (!a->existe)
        return;
    char novo[RHL_MAX_RECENTES][512];
    int n = 0;
    snprintf(novo[n++], 512, "%s", a->rel);
    for (int i = 0; i < b->n_recentes && n < RHL_MAX_RECENTES; i++)
        if (strcasecmp(b->recentes[i], a->rel) != 0)
            snprintf(novo[n++], 512, "%s", b->recentes[i]);
    memcpy(b->recentes, novo, sizeof novo);
    b->n_recentes = n;
}
