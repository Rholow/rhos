// RH Updater — utilidades de arquivo, texto, versões e SHA-256.
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "config.h"
#include "util.h"

void util_sd(char *out, size_t tam, const char *rel)
{
    snprintf(out, tam, "%s%s%s", rhl_sd(), rel[0] == '/' ? "" : "/", rel);
}

static bool rhemu_com(const char *args, char *nro, size_t tam_nro, char *argv, size_t tam_argv)
{
    util_sd(nro, tam_nro, RHL_RHEMU_NRO);
    snprintf(argv, tam_argv, strchr(nro, ' ') ? "\"%s\" %s" : "%s %s", nro, args);
    return util_existe(nro);
}

bool util_nuvem_rhemu(char *nro, size_t tam_nro, char *argv, size_t tam_argv)
{
    return rhemu_com(RHL_RHEMU_NUVEM, nro, tam_nro, argv, tam_argv);
}

bool util_conquistas_rhemu(char *nro, size_t tam_nro, char *argv, size_t tam_argv)
{
    return rhemu_com(RHL_RHEMU_CONQUISTAS, nro, tam_nro, argv, tam_argv);
}

bool util_criar_pasta(const char *pasta)
{
    char p[768];
    snprintf(p, sizeof p, "%s", pasta);
    size_t n = strlen(p);
    while (n > 1 && p[n - 1] == '/')
        p[--n] = '\0';
    // Pula o "sdmc:/" (ou a raiz do teste no PC) ao criar as de cima.
    size_t ini = strlen(rhl_sd());
    if (strncmp(p, rhl_sd(), ini) != 0)
        ini = 0;
    for (size_t i = ini + 1; i < n; i++) {
        if (p[i] == '/') {
            p[i] = '\0';
            mkdir(p, 0777);
            p[i] = '/';
        }
    }
    if (mkdir(p, 0777) == 0 || errno == EEXIST)
        return true;
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

bool util_criar_pastas_de(const char *arquivo)
{
    char p[768];
    snprintf(p, sizeof p, "%s", arquivo);
    char *b = strrchr(p, '/');
    if (!b)
        return true;
    *b = '\0';
    if (!p[0] || (b > p && b[-1] == ':'))
        return true;
    return util_criar_pasta(p);
}

bool util_existe(const char *caminho)
{
    struct stat st;
    return stat(caminho, &st) == 0;
}

long long util_tamanho(const char *caminho)
{
    struct stat st;
    if (stat(caminho, &st) != 0)
        return -1;
    return (long long)st.st_size;
}

bool util_apagar_tudo(const char *caminho)
{
    struct stat st;
    if (stat(caminho, &st) != 0)
        return true;
    if (!S_ISDIR(st.st_mode))
        return remove(caminho) == 0;
    DIR *d = opendir(caminho);
    bool ok = true;
    if (d) {
        struct dirent *e;
        char filho[1024];
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
                continue;
            snprintf(filho, sizeof filho, "%s/%s", caminho, e->d_name);
            ok &= util_apagar_tudo(filho);
        }
        closedir(d);
    }
    return rmdir(caminho) == 0 && ok;
}

char *util_ler(const char *caminho, size_t *tam, size_t max)
{
    FILE *f = fopen(caminho, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0 || (size_t)n > max) {
        fclose(f);
        return NULL;
    }
    char *b = malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    if (!b)
        return NULL;
    b[n] = '\0';
    if (tam)
        *tam = (size_t)n;
    return b;
}

bool util_gravar(const char *caminho, const void *dados, size_t tam)
{
    char tmp[800];
    snprintf(tmp, sizeof tmp, "%s.tmp", caminho);
    util_criar_pastas_de(caminho);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return false;
    bool ok = fwrite(dados, 1, tam, f) == tam;
    ok &= fclose(f) == 0;
    if (!ok) {
        remove(tmp);
        return false;
    }
    remove(caminho);
    return rename(tmp, caminho) == 0;
}

void util_aparar(char *s)
{
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t'))
        s[--n] = '\0';
    size_t i = 0;
    while (s[i] == ' ' || s[i] == '\t')
        i++;
    if (i)
        memmove(s, s + i, n - i + 1);
}

bool util_ini_linha(char *linha, char **chave, char **valor, char *secao, size_t tam_secao)
{
    util_aparar(linha);
    // BOM do UTF-8 no começo do arquivo
    if ((unsigned char)linha[0] == 0xEF && (unsigned char)linha[1] == 0xBB && (unsigned char)linha[2] == 0xBF)
        memmove(linha, linha + 3, strlen(linha + 3) + 1);
    if (!linha[0] || linha[0] == '#' || linha[0] == ';')
        return false;
    if (linha[0] == '[') {
        char *f = strchr(linha, ']');
        if (f && secao) {
            *f = '\0';
            snprintf(secao, tam_secao, "%s", linha + 1);
            util_aparar(secao);
        }
        return false;
    }
    char *eq = strchr(linha, '=');
    if (!eq)
        return false;
    *eq = '\0';
    *chave = linha;
    *valor = eq + 1;
    util_aparar(*chave);
    util_aparar(*valor);
    return true;
}

// Números da versão: "v1.12.3-master" -> {1,12,3}; "nxt-3.0.2" -> {3,0,2}.
static int numeros(const char *v, long out[6])
{
    int n = 0;
    const char *p = v;
    while (*p && !isdigit((unsigned char)*p))
        p++;
    while (*p && n < 6) {
        if (!isdigit((unsigned char)*p))
            break;
        out[n++] = strtol(p, (char **)&p, 10);
        if (*p == '.' && isdigit((unsigned char)p[1]))
            p++;
        else
            break;
    }
    return n;
}

int util_versao_cmp(const char *a, const char *b)
{
    long na[6] = { 0 }, nb[6] = { 0 };
    int ka = numeros(a, na), kb = numeros(b, nb);
    if (ka && kb) {
        int k = ka > kb ? ka : kb;
        for (int i = 0; i < k; i++)
            if (na[i] != nb[i])
                return na[i] < nb[i] ? -1 : 1;
        return 0;
    }
    return strcmp(a, b);
}

uint32_t util_fw_num(const char *txt)
{
    long n[6] = { 0 };
    if (!txt || numeros(txt, n) < 2)
        return 0;
    if (n[0] <= 0 || n[0] > 63 || n[1] < 0 || n[1] > 63 || n[2] < 0 || n[2] > 15)
        return 0;
    return (uint32_t)n[0] << 26 | (uint32_t)n[1] << 20 | (uint32_t)n[2] << 16;
}

void util_fw_txt(uint32_t num, char *out, size_t tam)
{
    snprintf(out, tam, "%u.%u.%u", (num >> 26) & 0x3F, (num >> 20) & 0x3F, (num >> 16) & 0xF);
}

void util_mb(uint64_t bytes, char *out, size_t tam)
{
    double mb = (double)bytes / (1024.0 * 1024.0);
    if (mb >= 1024.0)
        snprintf(out, tam, "%.1f GB", mb / 1024.0);
    else
        snprintf(out, tam, "%.1f MB", mb);
    for (char *p = out; *p; p++)
        if (*p == '.')
            *p = ',';
}

// ------------------------------------------------------------------ SHA-256 (FIPS 180-4)

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void bloco(Sha256 *s, const uint8_t *p)
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3];
    uint32_t e = s->h[4], f = s->h[5], g = s->h[6], h = s->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d;
    s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

void sha256_iniciar(Sha256 *s)
{
    static const uint32_t h0[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    memcpy(s->h, h0, sizeof h0);
    s->n = 0;
    s->usados = 0;
}

void sha256_somar(Sha256 *s, const void *dados, size_t tam)
{
    const uint8_t *p = dados;
    s->n += tam;
    while (tam) {
        size_t k = 64 - s->usados;
        if (k > tam)
            k = tam;
        memcpy(s->buf + s->usados, p, k);
        s->usados += k;
        p += k;
        tam -= k;
        if (s->usados == 64) {
            bloco(s, s->buf);
            s->usados = 0;
        }
    }
}

void sha256_fim(Sha256 *s, uint8_t out[32])
{
    uint64_t bits = s->n * 8;
    uint8_t um = 0x80, zero = 0;
    sha256_somar(s, &um, 1);
    while (s->usados != 56)
        sha256_somar(s, &zero, 1);
    uint8_t tam[8];
    for (int i = 0; i < 8; i++)
        tam[i] = (uint8_t)(bits >> (56 - 8 * i));
    sha256_somar(s, tam, 8);
    for (int i = 0; i < 8; i++) {
        out[i * 4] = (uint8_t)(s->h[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(s->h[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(s->h[i] >> 8);
        out[i * 4 + 3] = (uint8_t)s->h[i];
    }
}

void sha256_hex(const uint8_t h[32], char out[65])
{
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = hx[h[i] >> 4];
        out[i * 2 + 1] = hx[h[i] & 15];
    }
    out[64] = '\0';
}
