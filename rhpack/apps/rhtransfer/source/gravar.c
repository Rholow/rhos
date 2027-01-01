// RH Transfer — gravação no microSD (notas 4.6; etapa 3.6: arquivos divididos no FAT32).
// Usado só pela thread do servidor (e por servidor_iniciar antes dela existir).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gravar.h"

static char g_erro[96] = "";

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

unsigned gravar_n_partes(uint64_t tamanho)
{
    uint64_t p = gravar_tamanho_parte();
    return tamanho == 0 ? 1 : (unsigned)((tamanho + p - 1) / p);
}

// Parte i de um arquivo dividido: tamanho dela.
static uint64_t tamanho_da_parte(uint64_t total, unsigned i)
{
    uint64_t p = gravar_tamanho_parte(), ini = (uint64_t)i * p;
    return total - ini < p ? total - ini : p;
}

// Prompt V (D42-3): as capas do RH-Emu (switch/rhemu/capas/) são do dono: o RH Transfer nunca apaga nada lá.
// Prompt 4 (D42-11): nem as trapaças (switch/rhemu/cheats/) e os patches de fã (switch/rhemu/patches/).
static bool capa_do_dono(const char *c)
{
    while (*c == '/')
        c++;
    return strncmp(c, "switch/rhemu/capas/", 19) == 0 || strncmp(c, "switch/rhemu/cheats/", 20) == 0 ||
           strncmp(c, "switch/rhemu/patches/", 21) == 0;
}

#ifndef RHT_TESTE_PC
// ================================================================ console (Horizon)
#include <switch.h>

#define GIB4      0x100000000ULL
#define TESTE_FS  "/switch/rh-transfer/.teste-fs.rht"   // arquivo vazio do teste FAT32/exFAT

struct Gravacao {
    FsFile   f;
    bool     aberto;            // f está aberto
    bool     dividida;          // pasta com partes 00, 01, ...
    int      parte;             // parte aberta em f (-1 = nenhuma ainda)
    uint64_t total;
    char     caminho[FS_MAX_PATH];
};

uint64_t gravar_limite_fat32(void)
{
    return GRAVAR_LIMITE_FAT32;
}

uint64_t gravar_tamanho_parte(void)
{
    return GRAVAR_PARTE;
}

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

// Erro de "sem espaço" do fs (módulo 2, códigos 30 a 45)?
static bool sem_espaco(Result rc)
{
    return R_MODULE(rc) == 2 && R_DESCRIPTION(rc) >= 30 && R_DESCRIPTION(rc) <= 45;
}

GravarFs gravar_descobrir_fs(char *det, size_t tam)
{
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    if (!fs || !caminho(p, TESTE_FS)) {
        snprintf(det, tam, "sem acesso ao microSD");
        return GRAVAR_FS_DESCONHECIDO;
    }
    fsFsDeleteFile(fs, p);   // sobra de uma vez anterior
    Result rc = fsFsCreateFile(fs, p, 0, 0);
    if (R_FAILED(rc)) {
        snprintf(det, tam, "não criou o arquivo de teste (rc 0x%X)", rc);
        return GRAVAR_FS_DESCONHECIDO;
    }
    FsFile f;
    rc = fsFsOpenFile(fs, p, FsOpenMode_Write | FsOpenMode_Append, &f);
    if (R_FAILED(rc)) {
        fsFsDeleteFile(fs, p);
        snprintf(det, tam, "não abriu o arquivo de teste (rc 0x%X)", rc);
        return GRAVAR_FS_DESCONHECIDO;
    }
    GravarFs r;
    u64 t0 = armGetSystemTick();
    Result rc4 = fsFileSetSize(&f, (s64)GIB4);   // 4 GiB: 1 byte acima do limite do FAT32
    double ms = (double)armTicksToNs(armGetSystemTick() - t0) / 1e6;
    if (R_SUCCEEDED(rc4)) {
        r = GRAVAR_FS_EXFAT;
        snprintf(det, tam, "arquivo de teste de 4 GiB aceito (%.0f ms)", ms);
    } else if (sem_espaco(rc4)) {
        r = GRAVAR_FS_DESCONHECIDO;
        snprintf(det, tam, "pouco espaço livre para o teste de 4 GiB (rc 0x%X); confere de novo "
                 "quando chegar um arquivo acima de 4 GB", rc4);
    } else {
        // Confere que o arquivo aceita crescer: a recusa foi pelo tamanho, não por outro erro.
        Result rc1 = fsFileSetSize(&f, 1024 * 1024);
        if (R_SUCCEEDED(rc1)) {
            r = GRAVAR_FS_FAT32;
            snprintf(det, tam, "4 GiB recusado (rc 0x%X), 1 MiB aceito", rc4);
        } else {
            r = GRAVAR_FS_DESCONHECIDO;
            snprintf(det, tam, "4 GiB recusado (rc 0x%X) e 1 MiB também (rc 0x%X)", rc4, rc1);
        }
    }
    fsFileClose(&f);
    fsFsDeleteFile(fs, p);
    return r;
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
    return t == FsDirEntryType_File ? 1 : 2;   // arquivo dividido marcado conta como arquivo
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

Gravacao *gravar_abrir(const char *c, uint64_t tamanho, bool dividir)
{
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    if (!fs || !caminho(p, c)) {
        snprintf(g_erro, sizeof g_erro, "sem SD ou caminho longo");
        return NULL;
    }
    Gravacao *g = calloc(1, sizeof *g);
    if (!g) {
        snprintf(g_erro, sizeof g_erro, "sem memória");
        return NULL;
    }
    memcpy(g->caminho, p, FS_MAX_PATH);
    g->total = tamanho;
    g->parte = -1;
    if (dividir) {
        // Pasta comum por enquanto; vira "arquivo" (atributo de concatenação) no fim, em gravar_fechar.
        if (falhou(fsFsCreateDirectory(fs, p))) {
            free(g);
            return NULL;
        }
        g->dividida = true;
        return g;
    }
    // Arquivo comum (no exFAT também acima de 4 GiB).
    if (falhou(fsFsCreateFile(fs, p, (s64)tamanho, 0))) {
        free(g);
        return NULL;
    }
    if (falhou(fsFsOpenFile(fs, p, FsOpenMode_Write, &g->f))) {
        free(g);
        fsFsDeleteFile(fs, p);
        return NULL;
    }
    g->aberto = true;
    return g;
}

// Fecha a parte aberta (com flush) e cria/abre a parte i, já com o tamanho final dela.
static bool abrir_parte(Gravacao *g, int i)
{
    FsFileSystem *fs = sd();
    if (g->aberto) {
        bool ok = !falhou(fsFileFlush(&g->f));
        fsFileClose(&g->f);
        g->aberto = false;
        if (!ok)
            return false;
    }
    char p[FS_MAX_PATH];
    memset(p, 0, sizeof p);
    if ((size_t)snprintf(p, sizeof p, "%s/%02d", g->caminho, i) >= sizeof p) {
        snprintf(g_erro, sizeof g_erro, "caminho longo");
        return false;
    }
    if (gravar_tipo(p) != 1 && falhou(fsFsCreateFile(fs, p, (s64)tamanho_da_parte(g->total, (unsigned)i), 0)))
        return false;
    if (falhou(fsFsOpenFile(fs, p, FsOpenMode_Write, &g->f)))
        return false;
    g->aberto = true;
    g->parte = i;
    return true;
}

bool gravar_escrever(Gravacao *g, uint64_t pos, const void *dados, size_t n)
{
    if (!g->dividida)
        return !falhou(fsFileWrite(&g->f, (s64)pos, dados, n, FsWriteOption_None));
    const uint8_t *d = dados;
    uint64_t tp = gravar_tamanho_parte();
    while (n > 0) {
        int i = (int)(pos / tp);
        uint64_t dentro = pos % tp;
        size_t k = (uint64_t)n < tp - dentro ? n : (size_t)(tp - dentro);
        if (i != g->parte && !abrir_parte(g, i))
            return false;
        if (falhou(fsFileWrite(&g->f, (s64)dentro, d, k, FsWriteOption_None)))
            return false;
        pos += k;
        d += k;
        n -= k;
    }
    return true;
}

bool gravar_fechar(Gravacao *g, bool confirmar)
{
    bool ok = true;
    if (g->aberto) {
        if (confirmar)
            ok = !falhou(fsFileFlush(&g->f));
        fsFileClose(&g->f);
    }
    if (ok && confirmar && g->dividida) {
        if (g->parte != (int)gravar_n_partes(g->total) - 1) {
            snprintf(g_erro, sizeof g_erro, "faltam partes (%d de %u)", g->parte + 1, gravar_n_partes(g->total));
            ok = false;
        } else if (fsdevGetDeviceFileSystem("sdmc")) {
            char sdmc[FS_MAX_PATH + 8];
            snprintf(sdmc, sizeof sdmc, "sdmc:%s", g->caminho);
            ok = !falhou(fsdevSetConcatenationFileAttribute(sdmc));
        } else {
            ok = !falhou(fsFsSetConcatenationFileAttribute(sd(), g->caminho));
        }
    }
    free(g);
    return ok;
}

bool gravar_apagar(const char *c)
{
    if (capa_do_dono(c)) {
        snprintf(g_erro, sizeof g_erro, "capas, trapaças e patches do RH-Emu: não apaga");
        return false;
    }
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    return fs && caminho(p, c) && !falhou(fsFsDeleteFile(fs, p));
}

bool gravar_apagar_parcial(const char *c)
{
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    if (!termina_em(c, GRAVAR_PARCIAL) || !fs || !caminho(p, c))
        return false;
    int t = gravar_tipo(c);
    if (t == 0)
        return true;
    if (t == 1)
        return !falhou(fsFsDeleteFile(fs, p));
    return !falhou(fsFsDeleteDirectoryRecursively(fs, p));   // pasta de partes sem o atributo
}

bool gravar_renomear(const char *de, const char *para)
{
    char a[FS_MAX_PATH], b[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    if (!fs || !caminho(a, de) || !caminho(b, para))
        return false;
    if (!falhou(fsFsRenameFile(fs, a, b)))
        return true;
    // Arquivo dividido: se o renomear de arquivo não aceitar, renomeia a pasta (o atributo vai junto).
    char erro[sizeof g_erro];
    snprintf(erro, sizeof erro, "%s", g_erro);
    if (R_SUCCEEDED(fsFsRenameDirectory(fs, a, b)))
        return true;
    snprintf(g_erro, sizeof g_erro, "%s", erro);
    return false;
}

int gravar_limpar_parciais(const char *pasta)
{
    static FsDirectoryEntry ent[32];
    static char achados[PARCIAIS_MAX][FS_MAX_PATH];
    char p[FS_MAX_PATH];
    FsFileSystem *fs = sd();
    FsDir d;
    if (!fs || !caminho(p, pasta) ||
        R_FAILED(fsFsOpenDirectory(fs, p, FsDirOpenMode_ReadFiles | FsDirOpenMode_ReadDirs, &d)))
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
        if (gravar_apagar_parcial(achados[i]))
            apagados++;
    return apagados;
}


void gravar_stdio(const char *c, char *saida, size_t tam)
{
    snprintf(saida, tam, "sdmc:%s", c);
}

#else
// ================================================================ teste no PC
// O arquivo dividido é uma pasta com as partes; o "atributo de concatenação" é simulado por um
// arquivo MARCA dentro dela (a pasta marcada conta como arquivo, como no Horizon).
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#define CAM   4096   // caminhos no PC: raiz do teste + caminho do SD
#define MARCA ".rht-concatenacao"

struct Gravacao {
    int      fd;                // -1 = nenhum aberto
    bool     dividida;
    int      parte;
    uint64_t total;
    char     caminho[CAM];      // caminho real no PC
};

static uint64_t de_env(const char *nome, uint64_t padrao)
{
    const char *v = getenv(nome);
    return v && *v ? strtoull(v, NULL, 10) : padrao;
}

uint64_t gravar_limite_fat32(void)
{
    return de_env("RHT_LIMITE", GRAVAR_LIMITE_FAT32);
}

uint64_t gravar_tamanho_parte(void)
{
    return de_env("RHT_PARTE", GRAVAR_PARTE);
}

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

void gravar_stdio(const char *c, char *saida, size_t tam)
{
    real(c, saida, tam);
}

GravarFs gravar_descobrir_fs(char *det, size_t tam)
{
    const char *v = getenv("RHT_FS");   // "fat32", "exfat" ou nada (desconhecido)
    snprintf(det, tam, "simulado no PC (RHT_FS=%s)", v ? v : "");
    if (v && strcmp(v, "fat32") == 0)
        return GRAVAR_FS_FAT32;
    if (v && strcmp(v, "exfat") == 0)
        return GRAVAR_FS_EXFAT;
    return GRAVAR_FS_DESCONHECIDO;
}

static bool marcada(const char *r)
{
    char m[CAM + 32];
    snprintf(m, sizeof m, "%s/%s", r, MARCA);
    return access(m, F_OK) == 0;
}

int gravar_tipo(const char *c)
{
    char b[CAM];
    struct stat st;
    if (stat(real(c, b, sizeof b), &st) != 0)
        return errno == ENOENT ? 0 : -1;
    if (S_ISDIR(st.st_mode))
        return marcada(b) ? 1 : 2;
    return 1;
}

// Apaga uma pasta de partes (só arquivos dentro).
static bool apagar_pasta(const char *r)
{
    DIR *d = opendir(r);
    if (!d)
        return !falhou_errno();
    struct dirent *e;
    while ((e = readdir(d))) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        char f[CAM + 300];
        snprintf(f, sizeof f, "%s/%s", r, e->d_name);
        unlink(f);
    }
    closedir(d);
    return rmdir(r) == 0 || !falhou_errno();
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

// Cria o arquivo `r` com `tamanho` bytes e abre para escrita (-1 se falhou).
static int criar(const char *r, uint64_t tamanho)
{
    int fd = open(r, O_WRONLY | O_CREAT | O_EXCL, 0644);
    if (fd < 0) {
        falhou_errno();
        return -1;
    }
    if (ftruncate(fd, (off_t)tamanho) != 0) {
        falhou_errno();
        close(fd);
        unlink(r);
        return -1;
    }
    return fd;
}

Gravacao *gravar_abrir(const char *c, uint64_t tamanho, bool dividir)
{
    Gravacao *g = calloc(1, sizeof *g);
    real(c, g->caminho, sizeof g->caminho);
    g->total = tamanho;
    g->parte = -1;
    g->fd = -1;
    if (getenv("RHT_FALHA_COMUM") && !dividir && tamanho > gravar_limite_fat32()) {
        errno = EFBIG;   // o teste simula o Horizon recusando o arquivo comum grande
        falhou_errno();
        free(g);
        return NULL;
    }
    if (dividir) {
        if (mkdir(g->caminho, 0755) != 0) {
            falhou_errno();
            free(g);
            return NULL;
        }
        g->dividida = true;
        return g;
    }
    g->fd = criar(g->caminho, tamanho);
    if (g->fd < 0) {
        free(g);
        return NULL;
    }
    return g;
}

static bool abrir_parte(Gravacao *g, int i)
{
    if (g->fd >= 0) {
        bool ok = fsync(g->fd) == 0 || !falhou_errno();
        close(g->fd);
        g->fd = -1;
        if (!ok)
            return false;
    }
    char p[CAM + 8];
    snprintf(p, sizeof p, "%s/%02d", g->caminho, i);
    g->fd = access(p, F_OK) == 0 ? open(p, O_WRONLY) : criar(p, tamanho_da_parte(g->total, (unsigned)i));
    if (g->fd < 0)
        return !falhou_errno();
    g->parte = i;
    return true;
}

// Cartão de mentira lento (teste de velocidade, Prompt T): RHT_CARTAO_MBS = MB/s de gravação simulados.
static void atraso_cartao(size_t n)
{
    static double mbs = -1;
    if (mbs < 0) {
        const char *v = getenv("RHT_CARTAO_MBS");
        mbs = v && *v ? atof(v) : 0;
    }
    if (mbs > 0)
        usleep((useconds_t)((double)n / (mbs * 1024 * 1024) * 1e6));
}

static bool escrever_fd(int fd, uint64_t pos, const char *p, size_t n)
{
    atraso_cartao(n);
    while (n > 0) {
        ssize_t w = pwrite(fd, p, n, (off_t)pos);
        if (w <= 0)
            return !falhou_errno();
        p += w;
        pos += (uint64_t)w;
        n -= (size_t)w;
    }
    return true;
}

bool gravar_escrever(Gravacao *g, uint64_t pos, const void *dados, size_t n)
{
    const char *falha = getenv("RHT_FALHA_GRAVAR");   // o teste simula o cartão falhando a partir deste byte
    if (falha && *falha && pos + n > strtoull(falha, NULL, 10)) {
        errno = EIO;
        return !falhou_errno();
    }
    if (!g->dividida)
        return escrever_fd(g->fd, pos, dados, n);
    const char *d = dados;
    uint64_t tp = gravar_tamanho_parte();
    while (n > 0) {
        int i = (int)(pos / tp);
        uint64_t dentro = pos % tp;
        size_t k = (uint64_t)n < tp - dentro ? n : (size_t)(tp - dentro);
        if (i != g->parte && !abrir_parte(g, i))
            return false;
        if (!escrever_fd(g->fd, dentro, d, k))
            return false;
        pos += k;
        d += k;
        n -= k;
    }
    return true;
}

bool gravar_fechar(Gravacao *g, bool confirmar)
{
    bool ok = true;
    if (g->fd >= 0) {
        ok = !confirmar || fsync(g->fd) == 0 || !falhou_errno();
        close(g->fd);
    }
    if (ok && confirmar && g->dividida) {
        if (g->parte != (int)gravar_n_partes(g->total) - 1) {
            snprintf(g_erro, sizeof g_erro, "faltam partes (%d de %u)", g->parte + 1, gravar_n_partes(g->total));
            ok = false;
        } else {
            char m[CAM + 32];
            snprintf(m, sizeof m, "%s/%s", g->caminho, MARCA);
            int fd = open(m, O_WRONLY | O_CREAT, 0644);
            ok = fd >= 0 || !falhou_errno();
            if (fd >= 0)
                close(fd);
        }
    }
    free(g);
    return ok;
}

bool gravar_apagar(const char *c)
{
    if (capa_do_dono(c)) {
        snprintf(g_erro, sizeof g_erro, "capas, trapaças e patches do RH-Emu: não apaga");
        return false;
    }
    char r[CAM];
    real(c, r, sizeof r);
    struct stat st;
    if (stat(r, &st) == 0 && S_ISDIR(st.st_mode)) {
        if (!marcada(r)) {   // pasta comum não é apagada por aqui
            errno = EISDIR;
            return !falhou_errno();
        }
        return apagar_pasta(r);
    }
    return unlink(r) == 0 || !falhou_errno();
}

bool gravar_apagar_parcial(const char *c)
{
    if (!termina_em(c, GRAVAR_PARCIAL))
        return false;
    char r[CAM];
    real(c, r, sizeof r);
    struct stat st;
    if (stat(r, &st) != 0)
        return errno == ENOENT || !falhou_errno();
    if (S_ISDIR(st.st_mode))
        return apagar_pasta(r);
    return unlink(r) == 0 || !falhou_errno();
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
        if (gravar_apagar_parcial(achados[i]))
            apagados++;
    return apagados;
}
#endif
