// RH Launcher — cópias dos .nro em switch/MeusApps/ (D3-32). Ver meusapps.h.
//
// Conferência de cada cópia: o original e a cópia são comparados pelo tamanho e pela data
// (stat) com o que ficou gravado em meusapps.ini na última conferência. Se nada mudou, pula.
// Se mudou: tamanho diferente = troca; tamanho igual = compara o conteúdo e troca se diferir.
// A cópia nova é gravada como <cópia>.rhtmp e só então toma o lugar da antiga.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "config.h"
#include "meusapps.h"
#include "registro.h"

typedef struct {
    const char *original;
    const char *copia;
} Par;

static const Par LISTA[] = RHL_MEUSAPPS_LISTA;
#define N_LISTA ((int)(sizeof LISTA / sizeof LISTA[0]))
static const char *TEXTO[] = RHL_MEUSAPPS_TEXTO;

typedef struct {
    long long o_tam, o_data, c_tam, c_data;
    bool tem;
} Marca;

static pthread_mutex_t g_trava = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thr;
static bool g_thr_ok = false;
static volatile bool g_parar = false;
static Marca g_marca[N_LISTA];
static bool g_marca_lida = false;
static bool g_marca_mudou = false;

#define BLOCO (512 * 1024)

static void sd(char *out, size_t tam, const char *rel)
{
    snprintf(out, tam, "%s%s%s", rhl_sd(), rel[0] == '/' ? "" : "/", rel);
}

static void caminho_copia(char *out, size_t tam, int i)
{
    snprintf(out, tam, "%s" RHL_MEUSAPPS "/%s", rhl_sd(), LISTA[i].copia);
}

static bool ver(const char *p, long long *tam, long long *data)
{
    struct stat st;
    if (stat(p, &st) != 0 || !S_ISREG(st.st_mode))
        return false;
    *tam = (long long)st.st_size;
    *data = (long long)st.st_mtime;
    return true;
}

static void criar_pasta(void)
{
    char p[512];
    sd(p, sizeof p, RHL_SWITCH);
    mkdir(p, 0777);
    sd(p, sizeof p, RHL_MEUSAPPS);
    mkdir(p, 0777);
}

// ------------------------------------------------------------------ meusapps.ini

static void ler_marcas(void)
{
    if (g_marca_lida)
        return;
    g_marca_lida = true;
    memset(g_marca, 0, sizeof g_marca);
    char p[512];
    sd(p, sizeof p, RHL_MEUSAPPS_ESTADO);
    FILE *f = fopen(p, "r");
    if (!f)
        return;
    char l[600];
    while (fgets(l, sizeof l, f)) {
        char *ig = strchr(l, '=');
        if (!ig || l[0] == ';' || l[0] == '#')
            continue;
        *ig = '\0';
        Marca m = { .tem = true };
        if (sscanf(ig + 1, "%lld %lld %lld %lld", &m.o_tam, &m.o_data, &m.c_tam, &m.c_data) != 4)
            continue;
        for (int i = 0; i < N_LISTA; i++)
            if (!strcasecmp(l, LISTA[i].copia))
                g_marca[i] = m;
    }
    fclose(f);
}

static void gravar_marcas(void)
{
    if (!g_marca_mudou)
        return;
    char p[512], tmp[520];
    sd(p, sizeof p, RHL_PASTA);
    mkdir(p, 0777);
    sd(p, sizeof p, RHL_MEUSAPPS_ESTADO);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "w");
    if (!f)
        return;
    fputs("; RH Launcher - última conferência das cópias em switch/MeusApps/ (gravado pelo app).\n"
          "; cópia=tamanho e data do original, tamanho e data da cópia. Apagar faz conferir tudo de novo.\n", f);
    for (int i = 0; i < N_LISTA; i++)
        if (g_marca[i].tem)
            fprintf(f, "%s=%lld %lld %lld %lld\n", LISTA[i].copia, g_marca[i].o_tam, g_marca[i].o_data,
                    g_marca[i].c_tam, g_marca[i].c_data);
    bool ok = fclose(f) == 0;
    remove(p);   // o FAT do Horizon não troca um arquivo que existe no rename
    if (ok && rename(tmp, p) == 0)
        g_marca_mudou = false;
    else
        remove(tmp);
}

static void marcar(int i, const char *orig, const char *copia)
{
    Marca m = { .tem = true };
    if (ver(orig, &m.o_tam, &m.o_data) && ver(copia, &m.c_tam, &m.c_data)) {
        g_marca[i] = m;
    } else {
        g_marca[i].tem = false;
    }
    g_marca_mudou = true;
}

// ------------------------------------------------------------------ cópia e comparação

// Conteúdo igual? Lê os dois em blocos. false também se não der para ler.
static bool iguais(const char *a, const char *b, unsigned char *buf)
{
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    bool igual = fa && fb;
    while (igual && !g_parar) {
        size_t na = fread(buf, 1, BLOCO, fa);
        size_t nb = fread(buf + BLOCO, 1, BLOCO, fb);
        if (na != nb || memcmp(buf, buf + BLOCO, na) != 0)
            igual = false;
        else if (na < BLOCO)
            break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return igual && !g_parar;
}

// Grava a cópia (via .rhtmp). false = não deu (a antiga, se havia, fica).
static bool copiar(const char *orig, const char *copia, unsigned char *buf)
{
    char tmp[600];
    snprintf(tmp, sizeof tmp, "%s.rhtmp", copia);
    criar_pasta();
    FILE *de = fopen(orig, "rb");
    if (!de)
        return false;
    FILE *para = fopen(tmp, "wb");
    if (!para) {
        fclose(de);
        return false;
    }
    bool ok = true;
    long long total = 0;
    size_t n;
    while (ok && !g_parar && (n = fread(buf, 1, BLOCO, de)) > 0) {
        ok = fwrite(buf, 1, n, para) == n;
        total += (long long)n;
    }
    ok = ok && !ferror(de) && !g_parar;
    fclose(de);
    ok = (fclose(para) == 0) && ok;
    long long t, d;
    ok = ok && ver(orig, &t, &d) && t == total;   // o original mudou no meio: tenta na próxima
    if (!ok) {
        remove(tmp);
        return false;
    }
    remove(copia);
    if (rename(tmp, copia) != 0) {
        remove(tmp);
        return false;
    }
    return true;
}

static void leia_me(void)
{
    char p[600];
    snprintf(p, sizeof p, "%s" RHL_MEUSAPPS "/" RHL_MEUSAPPS_LEIA, rhl_sd());
    FILE *f = fopen(p, "r");
    if (f) {   // nunca troca o que já existe (pode ter sido mudado pelo dono)
        fclose(f);
        return;
    }
    f = fopen(p, "wb");
    if (!f)
        return;
    for (size_t k = 0; k < sizeof TEXTO / sizeof TEXTO[0]; k++)
        fprintf(f, "%s\r\n", TEXTO[k]);
    for (int i = 0; i < N_LISTA; i++)
        fprintf(f, "%s  <-  %s\r\n", LISTA[i].copia, LISTA[i].original + 1);
    fclose(f);
    registro("MeusApps: %s criado", RHL_MEUSAPPS_LEIA);
}

// Confere a cópia i (com a trava). forcar = o RH Updater acabou de gravar o original. true = trocou.
static bool conferir_um(int i, bool forcar, unsigned char *buf)
{
    char orig[600], copia[600];
    sd(orig, sizeof orig, LISTA[i].original);
    caminho_copia(copia, sizeof copia, i);
    long long ot, od, ct, cd;
    if (!ver(orig, &ot, &od))
        return false;   // o app não está no microSD: a cópia (se houver) fica como está
    const char *motivo = NULL;
    if (!ver(copia, &ct, &cd)) {
        motivo = "faltava";
    } else if (!forcar && g_marca[i].tem && g_marca[i].o_tam == ot && g_marca[i].o_data == od &&
               g_marca[i].c_tam == ct && g_marca[i].c_data == cd) {
        return false;   // nada mudou desde a última conferência
    } else if (ot != ct) {
        motivo = "diferente do original";
    } else if (!iguais(orig, copia, buf)) {
        if (g_parar)
            return false;
        motivo = "diferente do original";
    } else {
        marcar(i, orig, copia);   // igual: só guarda o tamanho e a data
        return false;
    }
    if (!copiar(orig, copia, buf)) {
        if (!g_parar)
            registro("MeusApps: ERRO ao trocar %s (de %s)", LISTA[i].copia, LISTA[i].original);
        return false;
    }
    marcar(i, orig, copia);
    registro("MeusApps: %s trocada (%s; original %s, %lld bytes)", LISTA[i].copia, motivo,
             LISTA[i].original, ot);
    return true;
}

// ------------------------------------------------------------------ entrada

int meusapps_conferir(void)
{
    unsigned char *buf = malloc(2 * BLOCO);
    if (!buf)
        return 0;
    int trocadas = 0;
    pthread_mutex_lock(&g_trava);
    ler_marcas();
    criar_pasta();
    leia_me();
    pthread_mutex_unlock(&g_trava);
    for (int i = 0; i < N_LISTA && !g_parar; i++) {
        pthread_mutex_lock(&g_trava);
        trocadas += conferir_um(i, false, buf);
        pthread_mutex_unlock(&g_trava);
    }
    pthread_mutex_lock(&g_trava);
    gravar_marcas();
    pthread_mutex_unlock(&g_trava);
    free(buf);
    if (trocadas || g_parar)
        registro("MeusApps: %d cópia(s) trocada(s)%s", trocadas,
                 g_parar ? " (conferência parada ao abrir um app; continua na próxima)" : "");
    return trocadas;
}

bool meusapps_trocar(const char *rel)
{
    while (rel[0] == '/')
        rel++;
    for (int i = 0; i < N_LISTA; i++) {
        if (strcasecmp(rel, LISTA[i].original + 1) != 0)
            continue;
        unsigned char *buf = malloc(2 * BLOCO);
        if (!buf)
            return true;
        pthread_mutex_lock(&g_trava);
        ler_marcas();
        conferir_um(i, true, buf);
        gravar_marcas();
        pthread_mutex_unlock(&g_trava);
        free(buf);
        return true;
    }
    return false;
}

static void *trabalho(void *arg)
{
    (void)arg;
    meusapps_conferir();
    return NULL;
}

void meusapps_iniciar(void)
{
    if (g_thr_ok)
        return;
    g_parar = false;
    g_thr_ok = pthread_create(&g_thr, NULL, trabalho, NULL) == 0;
    if (!g_thr_ok) {
        registro("MeusApps: thread não iniciou; conferindo agora");
        meusapps_conferir();
    }
}

void meusapps_fechar(void)
{
    if (!g_thr_ok)
        return;
    g_parar = true;
    pthread_join(g_thr, NULL);
    g_thr_ok = false;
    g_parar = false;
}
