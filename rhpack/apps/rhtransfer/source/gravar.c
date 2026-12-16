// RH Transfer — gravação no microSD (notas 4.6).
// Usado só pela thread do servidor (e por servidor_iniciar antes dela existir).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gravar.h"

static char g_erro[48] = "";

const char *gravar_erro(void)
{
    return g_erro;
}

static bool termina_em(const char *s, const char *fim)
{
    size_t a = strlen(s), b = strlen(fim);
    return a >= b && strcmp(s + a - b, fim) == 0;
}

#define PARCIAIS_MAX 16   // por varredura; o resto fica para a próxima abertura

#ifndef RHT_TESTE_PC
// ================================================================ console (Horizon)
#include <switch.h>

#define GIB4 0x100000000ULL

struct Gravacao {
    FsFile f;
};

static FsFileSystem *sd(void)
{
    static FsFileSystem proprio;
    static bool aberto = false;
    FsFileSystem *fs = fsdevGetDeviceFileSystem("sdmc");
    if (fs)
        return fs;
    if (!aberto && R_SUCCEEDED(fsOpenSdCardFileSystem(&proprio)))
        aberto = true;
    return aberto ? &proprio : NULL;
}

// As funções do fs leem o caminho num buffer de FS_MAX_PATH bytes.
static bool caminho(char out[FS_MAX_PATH], const char *c)
{
    memset(out, 0, FS_MAX_PATH);
    return (size_t)snprintf(out, FS_MAX_PATH, "%s", c) < FS_MAX_PATH;
}

static bool falhou(Result rc)
{
    if (R_SUCCEEDED(rc))
        return false;
    snprintf(g_erro, sizeof g_erro, "rc 0x%X (módulo %u, código %u)", rc, R_MODULE(rc), R_DESCRIPTION(rc));
    return true;
}

int gravar_tipo(const char *c)
{
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    if (!fs || !caminho(p, c))
        return -1;
    FsDirEntryType t;
    Result rc = fsFsGetEntryType(fs, p, &t);
    if (R_FAILED(rc))
        return 0;   // não existe (Path not found)
    return t == FsDirEntryType_File ? 1 : 2;
}

bool gravar_criar_pasta(const char *pasta)
{
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    if (!fs || !caminho(p, pasta))
        return false;
    // Cria cada nível: "/rhpack", depois "/rhpack/instalar".
    for (char *b = strchr(p + 1, '/'); b; b = strchr(b + 1, '/')) {
        *b = '\0';
        if (gravar_tipo(p) == 0 && falhou(fsFsCreateDirectory(fs, p)))
            return false;
        bool ultimo = b[1] == '\0';
        *b = '/';
        if (ultimo) {
            *b = '\0';
            break;
        }
    }
    return gravar_tipo(p) == 2;
}

bool gravar_livre(uint64_t *livre)
{
    FsFileSystem *fs = sd();
    char p[FS_MAX_PATH];
    s64 v = 0;
    if (!fs || !caminho(p, "/") || falhou(fsFsGetFreeSpace(fs, p, &v)))
        return false;
    *livre = (uint64_t)v;
    return true;
}

Gravacao *gravar_abrir(const char *c, uint64_t tamanho)
{
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    if (!fs || !caminho(p, c)) {
        snprintf(g_erro, sizeof g_erro, "sem SD ou caminho longo");
        return NULL;
    }
    // ≥ 4 GiB: arquivo de concatenação do Horizon (partes de 4 GiB, lido como um arquivo só).
    u32 opcao = tamanho >= GIB4 ? FsCreateOption_BigFile : 0;
    if (falhou(fsFsCreateFile(fs, p, (s64)tamanho, opcao)))
        return NULL;
    Gravacao *g = calloc(1, sizeof *g);
    if (!g) {
        fsFsDeleteFile(fs, p);
        snprintf(g_erro, sizeof g_erro, "sem memória");
        return NULL;
    }
    if (falhou(fsFsOpenFile(fs, p, FsOpenMode_Write, &g->f))) {
        free(g);
        fsFsDeleteFile(fs, p);
        return NULL;
    }
    return g;
}

bool gravar_escrever(Gravacao *g, uint64_t pos, const void *dados, size_t n)
{
    return !falhou(fsFileWrite(&g->f, (s64)pos, dados, n, FsWriteOption_None));
}

bool gravar_fechar(Gravacao *g, bool confirmar)
{
    bool ok = true;
    if (confirmar)
        ok = !falhou(fsFileFlush(&g->f));
    fsFileClose(&g->f);
    free(g);
    return ok;
}

bool gravar_apagar(const char *c)
{
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    return fs && caminho(p, c) && !falhou(fsFsDeleteFile(fs, p));
}

bool gravar_renomear(const char *de, const char *para)
{
    char a[FS_MAX_PATH], b[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    return fs && caminho(a, de) && caminho(b, para) && !falhou(fsFsRenameFile(fs, a, b));
}

int gravar_limpar_parciais(const char *pasta)
{
    static FsDirectoryEntry ent[32];
    static char achados[PARCIAIS_MAX][FS_MAX_PATH];
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    FsDir d;
    if (!fs || !caminho(p, pasta) || R_FAILED(fsFsOpenDirectory(fs, p, FsDirOpenMode_ReadFiles, &d)))
        return 0;   // pasta não existe: nada a limpar
    int n = 0;
    for (;;) {
        s64 lidos = 0;
        if (R_FAILED(fsDirRead(&d, &lidos, sizeof ent / sizeof ent[0], ent)) || lidos <= 0)
            break;
        for (s64 i = 0; i < lidos && n < PARCIAIS_MAX; i++)
            if (termina_em(ent[i].name, GRAVAR_PARCIAL))
                snprintf(achados[n++], FS_MAX_PATH, "%.64s%.700s", pasta, ent[i].name);
    }
    fsDirClose(&d);
    int apagados = 0;
    for (int i = 0; i < n; i++)
        if (gravar_apagar(achados[i]))
            apagados++;
    return apagados;
}

#else
// ================================================================ teste no PC
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

struct Gravacao {
    int fd;
};

#define CAM 4096   // caminhos no PC: raiz do teste + caminho do SD

static bool falhou_errno(void)
{
    snprintf(g_erro, sizeof g_erro, "errno %d", errno);
    return true;
}

static const char *real(const char *c, char *buf, size_t tam)
{
    const char *raiz = getenv("RHT_SD");
    snprintf(buf, tam, "%.2000s%.2000s", raiz ? raiz : ".", c);
    return buf;
}

int gravar_tipo(const char *c)
{
    char b[CAM];
    struct stat st;
    if (stat(real(c, b, sizeof b), &st) != 0)
        return errno == ENOENT ? 0 : -1;
    return S_ISDIR(st.st_mode) ? 2 : 1;
}

bool gravar_criar_pasta(const char *pasta)
{
    char p[CAM];
    snprintf(p, sizeof p, "%s", pasta);
    for (char *b = strchr(p + 1, '/'); b; b = strchr(b + 1, '/')) {
        *b = '\0';
        char r[CAM];
        if (gravar_tipo(p) == 0 && mkdir(real(p, r, sizeof r), 0755) != 0)
            return !falhou_errno();
        *b = '/';
    }
    return gravar_tipo(pasta) == 2;
}

bool gravar_livre(uint64_t *livre)
{
    const char *falso = getenv("RHT_LIVRE");   // o teste simula SD cheio
    if (falso) {
        *livre = strtoull(falso, NULL, 10);
        return true;
    }
    char r[CAM];
    struct statvfs s;
    if (statvfs(real("/", r, sizeof r), &s) != 0)
        return !falhou_errno();
    *livre = (uint64_t)s.f_bavail * s.f_frsize;
    return true;
}

Gravacao *gravar_abrir(const char *c, uint64_t tamanho)
{
    char r[CAM];
    int fd = open(real(c, r, sizeof r), O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) {
        falhou_errno();
        return NULL;
    }
    if (ftruncate(fd, (off_t)tamanho) != 0) {
        falhou_errno();
        close(fd);
        unlink(r);
        return NULL;
    }
    Gravacao *g = malloc(sizeof *g);
    g->fd = fd;
    return g;
}

bool gravar_escrever(Gravacao *g, uint64_t pos, const void *dados, size_t n)
{
    const char *p = dados;
    while (n > 0) {
        ssize_t w = pwrite(g->fd, p, n, (off_t)pos);
        if (w <= 0)
            return !falhou_errno();
        p += w;
        pos += (uint64_t)w;
        n -= (size_t)w;
    }
    return true;
}

bool gravar_fechar(Gravacao *g, bool confirmar)
{
    bool ok = !confirmar || fsync(g->fd) == 0 || !falhou_errno();
    close(g->fd);
    free(g);
    return ok;
}

bool gravar_apagar(const char *c)
{
    char r[CAM];
    return unlink(real(c, r, sizeof r)) == 0 || !falhou_errno();
}

bool gravar_renomear(const char *de, const char *para)
{
    char a[CAM], b[CAM];
    return rename(real(de, a, sizeof a), real(para, b, sizeof b)) == 0 || !falhou_errno();
}

int gravar_limpar_parciais(const char *pasta)
{
    char r[CAM], achados[PARCIAIS_MAX][CAM];
    DIR *d = opendir(real(pasta, r, sizeof r));
    if (!d)
        return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < PARCIAIS_MAX)
        if (termina_em(e->d_name, GRAVAR_PARCIAL))
            snprintf(achados[n++], sizeof achados[0], "%.1000s%.1000s", pasta, e->d_name);
    closedir(d);
    int apagados = 0;
    for (int i = 0; i < n; i++)
        if (gravar_apagar(achados[i]))
            apagados++;
    return apagados;
}
#endif
