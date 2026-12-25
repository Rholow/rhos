// RH Setup — arquivos e .ini (iguais no console e no PC).
#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "arquivos.h"
#include "config.h"
#include "registro.h"

#define ARQ_MAX (1024 * 1024)

void arq_sd(char *out, size_t tam, const char *rel)
{
    snprintf(out, tam, "%s%s%s", rhs_sd(), rel[0] == '/' ? "" : "/", rel);
}

bool arq_existe(const char *caminho)
{
    struct stat st;
    return stat(caminho, &st) == 0;
}

char *arq_ler(const char *caminho, size_t *tam)
{
    FILE *f = fopen(caminho, "rb");
    if (!f)
        return NULL;
    char *buf = NULL;
    size_t n = 0, cap = 0;
    for (;;) {
        if (cap - n < 4096) {
            cap = cap ? cap * 2 : 8192;
            if (cap > ARQ_MAX + 8192) {
                free(buf);
                fclose(f);
                return NULL;
            }
            char *novo = realloc(buf, cap + 1);
            if (!novo) {
                free(buf);
                fclose(f);
                return NULL;
            }
            buf = novo;
        }
        size_t r = fread(buf + n, 1, cap - n, f);
        n += r;
        if (r == 0)
            break;
    }
    fclose(f);
    if (!buf)
        buf = malloc(1);
    if (!buf)
        return NULL;
    buf[n] = '\0';
    if (tam)
        *tam = n;
    return buf;
}

static void criar_pastas_de(const char *arquivo)
{
    char p[600];
    snprintf(p, sizeof p, "%s", arquivo);
    // pula "sdmc:/" ou a primeira "/"
    char *ini = strstr(p, ":/");
    ini = ini ? ini + 2 : (p[0] == '/' ? p + 1 : p);
    for (char *s = strchr(ini, '/'); s; s = strchr(s + 1, '/')) {
        *s = '\0';
        mkdir(p, 0777);
        *s = '/';
    }
}

bool arq_gravar(const char *caminho, const char *dados, size_t tam)
{
    criar_pastas_de(caminho);
    char tmp[600];
    snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        registro("ERRO ao criar %s (errno %d)", tmp, errno);
        return false;
    }
    bool ok = fwrite(dados, 1, tam, f) == tam;
    ok = (fclose(f) == 0) && ok;
    if (!ok) {
        remove(tmp);
        registro("ERRO ao gravar %s", tmp);
        return false;
    }
    remove(caminho);
    if (rename(tmp, caminho) != 0) {
        registro("ERRO ao renomear %s (errno %d)", tmp, errno);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- ini

static char *aparar(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n'))
        s[--n] = '\0';
    return s;
}

// Se a linha é "[nome]", copia o nome e devolve true.
static bool cabecalho(const char *linha, char *nome, size_t tam)
{
    char tmp[300];
    snprintf(tmp, sizeof tmp, "%s", linha);
    char *s = aparar(tmp);
    size_t n = strlen(s);
    if (n < 2 || s[0] != '[' || s[n - 1] != ']')
        return false;
    s[n - 1] = '\0';
    snprintf(nome, tam, "%s", aparar(s + 1));
    return true;
}

int ini_ler_secao(const char *caminho, const char *secao, IniPar *pares, int max)
{
    char *txt = arq_ler(caminho, NULL);
    if (!txt)
        return -1;
    int n = 0;
    bool dentro = false;
    char *salvar = NULL;
    for (char *l = strtok_r(txt, "\n", &salvar); l; l = strtok_r(NULL, "\n", &salvar)) {
        char nome[256];
        if (cabecalho(l, nome, sizeof nome)) {
            dentro = strcasecmp(nome, secao) == 0;
            continue;
        }
        if (!dentro)
            continue;
        char *s = aparar(l);
        if (!*s || *s == ';' || *s == '#')
            continue;
        char *igual = strchr(s, '=');
        if (!igual)
            continue;
        *igual = '\0';
        char *k = aparar(s), *v = aparar(igual + 1);
        if (!*k || n >= max)
            continue;
        snprintf(pares[n].chave, sizeof pares[n].chave, "%s", k);
        snprintf(pares[n].valor, sizeof pares[n].valor, "%s", v);
        n++;
    }
    free(txt);
    return n;
}

const char *ini_valor(const IniPar *pares, int n, const char *chave)
{
    for (int i = 0; i < n; i++)
        if (strcasecmp(pares[i].chave, chave) == 0)
            return pares[i].valor;
    return NULL;
}

// Buffer que cresce.
typedef struct {
    char  *d;
    size_t n, cap;
    bool   erro;
} Buf;

static void buf_add(Buf *b, const char *s, size_t n)
{
    if (b->erro)
        return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 4096;
        while (b->n + n + 1 > cap)
            cap *= 2;
        char *novo = realloc(b->d, cap);
        if (!novo) {
            b->erro = true;
            return;
        }
        b->d = novo;
        b->cap = cap;
    }
    memcpy(b->d + b->n, s, n);
    b->n += n;
    b->d[b->n] = '\0';
}

static void buf_str(Buf *b, const char *s)
{
    buf_add(b, s, strlen(s));
}

static void escrever_secao(Buf *b, const char *secao, const char *comentario, const IniPar *pares, int n)
{
    buf_str(b, "[");
    buf_str(b, secao);
    buf_str(b, "]\n");
    if (comentario)
        buf_str(b, comentario);
    for (int i = 0; i < n; i++) {
        buf_str(b, pares[i].chave);
        buf_str(b, "=");
        buf_str(b, pares[i].valor);
        buf_str(b, "\n");
    }
}

bool ini_trocar_secao(const char *caminho, const char *secao, const char *comentario,
                      const IniPar *pares, int n)
{
    bool apagar = n == 0 && !comentario;
    size_t tam = 0;
    char *txt = arq_ler(caminho, &tam);
    if (!txt) {
        if (apagar)
            return true;   // nada a apagar
        txt = calloc(1, 1);
        if (!txt)
            return false;
    }
    Buf b = { 0 };
    bool dentro = false, feito = false, mudou = false;
    char *p = txt;
    while (*p) {
        char *fim = strchr(p, '\n');
        size_t len = fim ? (size_t)(fim - p) + 1 : strlen(p);
        char linha[512];
        snprintf(linha, sizeof linha, "%.*s", (int)(len < sizeof linha ? len : sizeof linha - 1), p);
        char nome[256];
        if (cabecalho(linha, nome, sizeof nome)) {
            if (strcasecmp(nome, secao) == 0) {
                dentro = true;
                mudou = true;
                if (!feito && !apagar)
                    escrever_secao(&b, secao, comentario, pares, n);
                feito = true;
                p += len;
                continue;
            }
            if (dentro && b.n && !(b.n >= 2 && b.d[b.n - 1] == '\n' && b.d[b.n - 2] == '\n'))
                buf_str(&b, "\n");   // linha em branco antes da próxima seção
            dentro = false;
        }
        if (!dentro)
            buf_add(&b, p, len);
        p += len;
    }
    if (!feito && !apagar) {
        if (b.n && b.d[b.n - 1] != '\n')
            buf_str(&b, "\n");
        if (b.n)
            buf_str(&b, "\n");
        escrever_secao(&b, secao, comentario, pares, n);
        mudou = true;
    }
    free(txt);
    if (b.erro) {
        free(b.d);
        return false;
    }
    bool ok = true;
    if (mudou)
        ok = arq_gravar(caminho, b.d ? b.d : "", b.n);
    free(b.d);
    return ok;
}

// ---------------------------------------------------------------- Horizon OC

const char *const PERFIL_NOME[PERFIL_N] = { "Original", "Seguro", "Desempenho" };
static const char *const PERFIL_ARQ[PERFIL_N] = { NULL, "seguro", "desempenho" };

int hoc_ler_perfil(Perfil p, const char *modelo, IniPar *pares, int max)
{
    if (p <= PERFIL_ORIGINAL || p >= PERFIL_N || !modelo)
        return p == PERFIL_ORIGINAL ? 0 : -1;
    char rel[256], c[600];
    snprintf(rel, sizeof rel, "%s/%s-%s.ini", RHS_HOC_PERFIS, PERFIL_ARQ[p], modelo);
    arq_sd(c, sizeof c, rel);
    return ini_ler_secao(c, "values", pares, max);
}

bool hoc_aplicar(Perfil p, const char *modelo)
{
    char c[600];
    arq_sd(c, sizeof c, RHS_HOC_INI);
    if (p == PERFIL_ORIGINAL) {
        bool ok = ini_trocar_secao(c, RHS_HOC_SECAO, NULL, NULL, 0);
        registro("perfil Original: seção %s apagada (%s)", RHS_HOC_SECAO, ok ? "ok" : "ERRO");
        return ok;
    }
    IniPar pares[32];
    int n = hoc_ler_perfil(p, modelo, pares, 32);
    if (n <= 0) {
        registro("ERRO: arquivo do perfil %s (%s) não encontrado ou vazio", PERFIL_NOME[p], modelo);
        return false;
    }
    bool ok = ini_trocar_secao(c, RHS_HOC_SECAO, NULL, pares, n);
    registro("perfil %s (%s): %d chaves em [%s] (%s)", PERFIL_NOME[p], modelo, n, RHS_HOC_SECAO, ok ? "ok" : "ERRO");
    return ok;
}

static bool mesmos_pares(const IniPar *a, int na, const IniPar *b, int nb)
{
    if (na != nb)
        return false;
    for (int i = 0; i < na; i++) {
        const char *v = ini_valor(b, nb, a[i].chave);
        if (!v || strcmp(v, a[i].valor) != 0)
            return false;
    }
    return true;
}

Perfil hoc_atual(const char *modelo)
{
    char c[600];
    arq_sd(c, sizeof c, RHS_HOC_INI);
    IniPar agora[64];
    int n = ini_ler_secao(c, RHS_HOC_SECAO, agora, 64);
    if (n <= 0)
        return PERFIL_ORIGINAL;
    for (Perfil p = PERFIL_SEGURO; p < PERFIL_N; p++) {
        IniPar arq[32];
        int m = hoc_ler_perfil(p, modelo, arq, 32);
        if (m > 0 && mesmos_pares(agora, n, arq, m))
            return p;
    }
    return PERFIL_PERSONALIZADO;
}

// ---------------------------------------------------------------- app fixo

static const char *const COMENTARIO_OVERRIDE =
    "; Gravado pelo RH Setup (tela \"App fixo\"). Menu de homebrew = RH Launcher (sdmc:/hbmenu.nro).\n"
    ";\n"
    "; program_id_0: o app fixo (um jogo ou demo instalado). Abrir ele abre o RH Launcher com a\n"
    "; memória cheia (para apps pesados); SEGURANDO R abre o jogo normal. Sem app fixo: o Álbum.\n"
    "; program_id_1: o Álbum (010000000000100D). Abrir o Álbum abre o RH Launcher com memória\n"
    "; limitada; segurando R abre o Álbum de verdade.\n"
    "; override_any_app=true e override_any_app_key=R: qualquer outro jogo ou demo aberto SEGURANDO R\n"
    "; abre o RH Launcher com a memória cheia; sem segurar R, o jogo abre normal.\n"
    "; Chaves do modelo oficial: github.com/Atmosphere-NX/Atmosphere, config_templates/override_config.ini\n";

static bool chave_do_rh(const char *k)
{
    static const char *const nossas[] = { "program_id", "program_id_0", "program_id_1", "override_key",
                                          "override_key_0", "override_key_1" };
    for (size_t i = 0; i < sizeof nossas / sizeof nossas[0]; i++)
        if (strcasecmp(k, nossas[i]) == 0)
            return true;
    return false;
}

// "program_id_N" / "override_key_N" / "override_address_space_N" -> N (0 a 7); -1 se não for.
static int indice_programa(const char *k)
{
    static const char *const pref[] = { "program_id_", "override_key_", "override_address_space_" };
    for (size_t i = 0; i < sizeof pref / sizeof pref[0]; i++) {
        size_t l = strlen(pref[i]);
        if (strncasecmp(k, pref[i], l) == 0 && k[l] >= '0' && k[l] <= '7' && k[l + 1] == '\0')
            return k[l] - '0';
    }
    return -1;
}

static void par(IniPar *p, const char *k, const char *v)
{
    snprintf(p->chave, sizeof p->chave, "%s", k);
    snprintf(p->valor, sizeof p->valor, "%s", v);
}

bool override_gravar(uint64_t app_id)
{
    char c[600];
    arq_sd(c, sizeof c, RHS_OVERRIDE);
    IniPar antes[48], novos[56];
    int na = ini_ler_secao(c, "hbl_config", antes, 48);
    if (na < 0)
        na = 0;
    int n = 0;
    char id[32];
    if (app_id && app_id != RHS_ALBUM_ID) {
        snprintf(id, sizeof id, "%016" PRIX64, app_id);
        par(&novos[n++], "program_id_0", id);
        par(&novos[n++], "override_key_0", "!R");
        snprintf(id, sizeof id, "%016llX", RHS_ALBUM_ID);
        par(&novos[n++], "program_id_1", id);
        par(&novos[n++], "override_key_1", "!R");
    } else {
        snprintf(id, sizeof id, "%016llX", RHS_ALBUM_ID);
        par(&novos[n++], "program_id_0", id);
        par(&novos[n++], "override_key_0", "!R");
    }
    // Outros slots (2 a 7) que já apontam para o Álbum saem: o Álbum é regravado acima, uma vez só.
    bool album_em[8] = { false };
    for (int i = 0; i < na; i++) {
        int k = indice_programa(antes[i].chave);
        if (k >= 2 && strncasecmp(antes[i].chave, "program_id_", 11) == 0 &&
            strtoull(antes[i].valor, NULL, 16) == RHS_ALBUM_ID)
            album_em[k] = true;
    }
    // override_any_app e override_any_app_key ficam como estão; se faltarem, entram com o padrão
    // do pack (true e R: segurar R em qualquer jogo abre o RH Launcher com a memória cheia).
    bool tem_any = false, tem_any_key = false;
    for (int i = 0; i < na && n < 56; i++) {
        if (chave_do_rh(antes[i].chave))
            continue;
        int k = indice_programa(antes[i].chave);
        if (k >= 0 && album_em[k])
            continue;
        if (strcasecmp(antes[i].chave, "override_any_app") == 0)
            tem_any = true;
        if (strcasecmp(antes[i].chave, "override_any_app_key") == 0)
            tem_any_key = true;
        novos[n++] = antes[i];
    }
    if (!tem_any && n < 56)
        par(&novos[n++], "override_any_app", "true");
    if (!tem_any_key && n < 56)
        par(&novos[n++], "override_any_app_key", "R");
    bool ok = ini_trocar_secao(c, "hbl_config", COMENTARIO_OVERRIDE, novos, n);
    registro("override_config.ini: app fixo %016" PRIX64 " (%s)", app_id, ok ? "ok" : "ERRO");
    return ok;
}

uint64_t override_atual(void)
{
    char c[600];
    arq_sd(c, sizeof c, RHS_OVERRIDE);
    IniPar pares[48];
    int n = ini_ler_secao(c, "hbl_config", pares, 48);
    if (n <= 0)
        return 0;
    const char *v = ini_valor(pares, n, "program_id_0");
    if (!v)
        v = ini_valor(pares, n, "program_id");
    if (!v || !*v)
        return 0;
    uint64_t id = strtoull(v, NULL, 16);
    return id == RHS_ALBUM_ID ? 0 : id;
}

// ---------------------------------------------------------------- firma (D3-84)

void arq_firma(const char *rel, char *sai, size_t tam)
{
    char c[600];
    arq_sd(c, sizeof c, rel);
    struct stat st;
    FILE *f = stat(c, &st) == 0 && S_ISREG(st.st_mode) ? fopen(c, "rb") : NULL;
    if (!f) {
        snprintf(sai, tam, "-");
        return;
    }
    uint32_t crc = 0xFFFFFFFFu;
    unsigned char b[4096];
    size_t lidos;
    while ((lidos = fread(b, 1, sizeof b, f)) > 0)
        for (size_t i = 0; i < lidos; i++) {
            crc ^= b[i];
            for (int k = 0; k < 8; k++)
                crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    fclose(f);
    snprintf(sai, tam, "%llx.%llx.%08" PRIx32, (unsigned long long)st.st_size, (unsigned long long)st.st_mtime,
             crc ^ 0xFFFFFFFFu);
}

// ---------------------------------------------------------------- estado

void estado_ler(Estado *e)
{
    memset(e, 0, sizeof *e);
    e->tela = 1;
    e->perfil = -2;
    char c[600];
    arq_sd(c, sizeof c, RHS_ESTADO);
    IniPar p[16];
    int n = ini_ler_secao(c, "rhsetup", p, 16);
    if (n <= 0)
        return;
    const char *v;
    if ((v = ini_valor(p, n, "tela"))) e->tela = atoi(v);
    if (e->tela < 1 || e->tela > 5) e->tela = 1;
    if ((v = ini_valor(p, n, "concluido"))) e->concluido = atoi(v) == 1;
    if ((v = ini_valor(p, n, "tema"))) snprintf(e->tema, sizeof e->tema, "%s", v);
    if ((v = ini_valor(p, n, "perfil")) && *v) e->perfil = atoi(v);
    if (e->perfil < -2 || e->perfil >= PERFIL_N) e->perfil = -2;
    if ((v = ini_valor(p, n, "app_id")) && *v) e->app_id = strtoull(v, NULL, 16);
    if ((v = ini_valor(p, n, "app_mudou"))) e->app_mudou = atoi(v) == 1;
    if ((v = ini_valor(p, n, "app_nome"))) snprintf(e->app_nome, sizeof e->app_nome, "%s", v);
    if ((v = ini_valor(p, n, "todos_n"))) e->todos_n = atoi(v);
    if (e->todos_n < 0 || e->todos_n > RHS_TODOS_N) e->todos_n = 0;
    if ((v = ini_valor(p, n, "todos_antes"))) snprintf(e->todos_antes, sizeof e->todos_antes, "%s", v);
    if ((v = ini_valor(p, n, "todos_ok"))) e->todos_ok = atoi(v);
    if (e->todos_ok < 0 || e->todos_ok > e->todos_n) e->todos_ok = 0;
    if ((v = ini_valor(p, n, "todos_falhou"))) snprintf(e->todos_falhou, sizeof e->todos_falhou, "%s", v);
}

bool estado_gravar(const Estado *e)
{
    char c[600];
    arq_sd(c, sizeof c, RHS_ESTADO);
    IniPar p[12];
    int n = 0;
    char num[32];
    snprintf(num, sizeof num, "%d", e->tela);
    par(&p[n++], "tela", num);
    par(&p[n++], "concluido", e->concluido ? "1" : "0");
    par(&p[n++], "tema", e->tema);
    snprintf(num, sizeof num, "%d", e->perfil);
    par(&p[n++], "perfil", num);
    snprintf(num, sizeof num, "%016" PRIX64, e->app_id);
    par(&p[n++], "app_id", e->app_id ? num : "");
    par(&p[n++], "app_mudou", e->app_mudou ? "1" : "0");
    par(&p[n++], "app_nome", e->app_nome);
    snprintf(num, sizeof num, "%d", e->todos_n);
    par(&p[n++], "todos_n", num);
    par(&p[n++], "todos_antes", e->todos_antes);
    snprintf(num, sizeof num, "%d", e->todos_ok);
    par(&p[n++], "todos_ok", num);
    par(&p[n++], "todos_falhou", e->todos_falhou);
    return ini_trocar_secao(c, "rhsetup",
                            "; Estado do RH Setup. concluido=1: o RH Launcher não abre mais o RH Setup sozinho.\n"
                            "; Para ver o assistente de novo na próxima abertura do RH Launcher, ponha concluido=0.\n",
                            p, n);
}
