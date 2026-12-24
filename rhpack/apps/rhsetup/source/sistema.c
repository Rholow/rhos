// RH Setup — modelo, apps instalados, temas e abrir outro .nro.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifndef RHS_TESTE_PC
#include <switch.h>
#endif

#include "arquivos.h"
#include "registro.h"
#include "sistema.h"

const char *modelo_nome(Modelo m)
{
    switch (m) {
    case MOD_OLED:   return "Switch OLED";
    case MOD_LITE:   return "Switch Lite";
    case MOD_V2:     return "Switch (V2)";
    case MOD_ERISTA: return "Switch (V1)";
    default:         return "modelo desconhecido";
    }
}

// O Horizon OC 2.6.2 só trata o Lite (Hoag) diferente; o Switch V2 (Iowa) usa os limites do OLED.
const char *modelo_arquivo(Modelo m)
{
    switch (m) {
    case MOD_OLED:
    case MOD_V2:   return "oled";
    case MOD_LITE: return "lite";
    default:       return NULL;
    }
}

static int cmp_app(const void *a, const void *b)
{
    const AppInstalado *x = a, *y = b;
    if (x->demo != y->demo)
        return x->demo ? -1 : 1;
    int c = strcasecmp(x->nome, y->nome);
    return c ? c : (x->id < y->id ? -1 : x->id > y->id);
}

static int cmp_tema(const void *a, const void *b)
{
    return strcasecmp(((const Tema *)a)->nome, ((const Tema *)b)->nome);
}

static bool termina_com(const char *s, const char *fim)
{
    size_t a = strlen(s), b = strlen(fim);
    return a >= b && strcasecmp(s + a - b, fim) == 0;
}

static void temas_da_pasta(const char *pasta, const char *prefixo, Tema *v, int *n, int max, int nivel)
{
    DIR *d = opendir(pasta);
    if (!d)
        return;
    struct dirent *e;
    while ((e = readdir(d)) && *n < max) {
        if (e->d_name[0] == '.')
            continue;
        char c[512];
        snprintf(c, sizeof c, "%s/%s", pasta, e->d_name);
        struct stat st;
        if (stat(c, &st) != 0)
            continue;
        if (S_ISDIR(st.st_mode)) {
            if (nivel == 0)
                temas_da_pasta(c, e->d_name, v, n, max, 1);
            continue;
        }
        if (!termina_com(e->d_name, ".nxtheme"))
            continue;
        Tema *t = &v[(*n)++];
        snprintf(t->caminho, sizeof t->caminho, "%s", c);
        size_t sem = strlen(e->d_name) - strlen(".nxtheme");
        if (prefixo)
            snprintf(t->nome, sizeof t->nome, "%s/%.*s", prefixo, (int)sem, e->d_name);
        else
            snprintf(t->nome, sizeof t->nome, "%.*s", (int)sem, e->d_name);
    }
    closedir(d);
}

int listar_temas(Tema *v, int max)
{
    char pasta[512];
    arq_sd(pasta, sizeof pasta, RHS_TEMAS);
    int n = 0;
    temas_da_pasta(pasta, NULL, v, &n, max, 0);
    qsort(v, (size_t)n, sizeof *v, cmp_tema);
    return n;
}

bool achar_nro(const char *arquivo, char *caminho, size_t tam)
{
    char pasta[512], c[600];
    arq_sd(pasta, sizeof pasta, "/switch");
    snprintf(c, sizeof c, "%s/%s", pasta, arquivo);
    if (arq_existe(c)) {
        snprintf(caminho, tam, "%s", c);
        return true;
    }
    DIR *d = opendir(pasta);
    if (!d)
        return false;
    struct dirent *e;
    bool achou = false;
    while (!achou && (e = readdir(d))) {
        if (e->d_name[0] == '.')
            continue;
        snprintf(c, sizeof c, "%s/%s/%s", pasta, e->d_name, arquivo);
        if (arq_existe(c)) {
            snprintf(caminho, tam, "%s", c);
            achou = true;
        }
    }
    closedir(d);
    return achou;
}

#ifdef RHS_TESTE_PC
// ---------------------------------------------------------------- PC (testes)

bool sistema_iniciar(void) { return true; }
void sistema_fechar(void) {}

// No PC: $RHS_IP ("" = sem Wi-Fi; padrão 127.0.0.1) e /dev/urandom.
bool sistema_rede_iniciar(void) { return true; }
void sistema_rede_fechar(void) {}

bool sistema_ip(char *saida, size_t tam)
{
    const char *ip = getenv("RHS_IP");
    snprintf(saida, tam, "%s", ip ? ip : "127.0.0.1");
    return saida[0] != '\0';
}

void sistema_aleatorio(void *saida, size_t tam)
{
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f || fread(saida, 1, tam, f) != tam)
        memset(saida, 7, tam);
    if (f)
        fclose(f);
}

Modelo sistema_modelo(void)
{
    const char *m = getenv("RHS_MODELO");
    if (!m) return MOD_OLED;
    if (!strcmp(m, "lite")) return MOD_LITE;
    if (!strcmp(m, "v2")) return MOD_V2;
    if (!strcmp(m, "erista")) return MOD_ERISTA;
    if (!strcmp(m, "oled")) return MOD_OLED;
    return MOD_DESCONHECIDO;
}

// $RHS_APPS: arquivo com linhas "ID;nome;demo(0/1)".
int sistema_listar_apps(AppInstalado *v, int max)
{
    const char *arq = getenv("RHS_APPS");
    FILE *f = arq ? fopen(arq, "r") : NULL;
    if (!f)
        return 0;
    char l[700];
    int n = 0;
    while (n < max && fgets(l, sizeof l, f)) {
        char *a = strtok(l, ";\n"), *b = strtok(NULL, ";\n"), *c = strtok(NULL, ";\n");
        if (!a || !b)
            continue;
        v[n].id = strtoull(a, NULL, 16);
        snprintf(v[n].nome, sizeof v[n].nome, "%s", b);
        v[n].demo = c && atoi(c) == 1;
        n++;
    }
    fclose(f);
    qsort(v, (size_t)n, sizeof *v, cmp_app);
    return n;
}

bool sistema_abrir_nro(const char *caminho, const char *argv)
{
    registro("(PC) abrir %s com argv: %s", caminho, argv);
    const char *saida = getenv("RHS_ABRIR");
    if (saida) {
        FILE *f = fopen(saida, "w");
        if (f) {
            fprintf(f, "%s\n%s\n", caminho, argv);
            fclose(f);
        }
    }
    return true;
}

#else
// ---------------------------------------------------------------- console

static bool g_ns = false, g_set = false;

bool sistema_iniciar(void)
{
    Result rc = nsInitialize();
    g_ns = R_SUCCEEDED(rc);
    if (!g_ns)
        registro_erro("nsInitialize", rc);
    rc = setsysInitialize();
    g_set = R_SUCCEEDED(rc);
    if (!g_set)
        registro_erro("setsysInitialize", rc);
    return true;
}

static bool g_socket, g_nifm;

bool sistema_rede_iniciar(void)
{
    if (!g_socket) {
        Result rc = socketInitializeDefault();
        g_socket = R_SUCCEEDED(rc);
        if (!g_socket)
            registro_erro("socketInitializeDefault", rc);
    }
    if (!g_nifm) {
        Result rc = nifmInitialize(NifmServiceType_User);
        g_nifm = R_SUCCEEDED(rc);
        if (!g_nifm)
            registro_erro("nifmInitialize", rc);
    }
    return g_socket && g_nifm;
}

void sistema_rede_fechar(void)
{
    if (g_nifm) nifmExit();
    if (g_socket) socketExit();
    g_nifm = g_socket = false;
}

bool sistema_ip(char *saida, size_t tam)
{
    if (!g_nifm)
        return false;
    NifmInternetConnectionType tipo;
    NifmInternetConnectionStatus estado;
    u32 sinal = 0, ip = 0;
    if (R_FAILED(nifmGetInternetConnectionStatus(&tipo, &sinal, &estado)))
        return false;
    if (R_FAILED(nifmGetCurrentIpAddress(&ip)) || ip == 0)
        return false;
    snprintf(saida, tam, "%u.%u.%u.%u", ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF, (ip >> 24) & 0xFF);
    return true;
}

void sistema_aleatorio(void *saida, size_t tam)
{
    randomGet(saida, tam);
}

void sistema_fechar(void)
{
    sistema_rede_fechar();
    if (g_ns) nsExit();
    if (g_set) setsysExit();
    g_ns = g_set = false;
}

Modelo sistema_modelo(void)
{
    if (!g_set)
        return MOD_DESCONHECIDO;
    SetSysProductModel m = SetSysProductModel_Invalid;
    Result rc = setsysGetProductModel(&m);
    if (R_FAILED(rc)) {
        registro_erro("setsysGetProductModel", rc);
        return MOD_DESCONHECIDO;
    }
    registro("modelo do console: %d", (int)m);
    switch (m) {
    case SetSysProductModel_Aula:   return MOD_OLED;
    case SetSysProductModel_Hoag:   return MOD_LITE;
    case SetSysProductModel_Iowa:   return MOD_V2;
    case SetSysProductModel_Nx:
    case SetSysProductModel_Copper: return MOD_ERISTA;
    default:                        return MOD_DESCONHECIDO;
    }
}

int sistema_listar_apps(AppInstalado *v, int max)
{
    if (!g_ns)
        return -1;
    NsApplicationControlData *cd = malloc(sizeof *cd);
    if (!cd)
        return -1;
    NsApplicationRecord rec[32];
    int n = 0;
    s32 ofs = 0, qtd = 0;
    while (n < max) {
        Result rc = nsListApplicationRecord(rec, 32, ofs, &qtd);
        if (R_FAILED(rc)) {
            registro_erro("nsListApplicationRecord", rc);
            break;
        }
        if (qtd <= 0)
            break;
        for (s32 i = 0; i < qtd && n < max; i++) {
            AppInstalado *a = &v[n];
            memset(a, 0, sizeof *a);
            a->id = rec[i].application_id;
            u64 tam = 0;
            rc = nsGetApplicationControlData(NsApplicationControlSource_Storage, a->id, cd, sizeof *cd, &tam);
            NacpLanguageEntry *le = NULL;
            if (R_SUCCEEDED(rc) && tam >= sizeof cd->nacp && R_SUCCEEDED(nacpGetLanguageEntry(&cd->nacp, &le)) && le &&
                le->name[0]) {
                snprintf(a->nome, sizeof a->nome, "%s", le->name);
                a->demo = cd->nacp.attribute_flag & 1;
            } else {
                snprintf(a->nome, sizeof a->nome, "(sem nome)");
            }
            n++;
        }
        ofs += qtd;
    }
    free(cd);
    qsort(v, (size_t)n, sizeof *v, cmp_app);
    registro("%d apps instalados", n);
    return n;
}

bool sistema_abrir_nro(const char *caminho, const char *argv)
{
    if (!envHasNextLoad()) {
        registro("ERRO: envHasNextLoad() = false (não veio do hbloader)");
        return false;
    }
    Result rc = envSetNextLoad(caminho, argv);
    if (R_FAILED(rc)) {
        registro_erro("envSetNextLoad", rc);
        return false;
    }
    registro("abrindo %s (argv: %s)", caminho, argv);
    return true;
}
#endif
