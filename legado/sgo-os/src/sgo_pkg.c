#include "sgo_pkg.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FAIL(...) do { snprintf(err, errn, __VA_ARGS__); return -1; } while (0)

/* ---------- SHA-256 ---------- */
static const uint32_t K[64] = {
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha_block(uint32_t h[8], const uint8_t *p)
{
    uint32_t w[64], a[8];
    for (int i = 0; i < 16; ++i) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
    for (int i = 16; i < 64; ++i) w[i] = w[i - 16] + (ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 7] + (ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10));
    memcpy(a, h, sizeof a);
    for (int i = 0; i < 64; ++i) {
        uint32_t t1 = a[7] + (ROR(a[4], 6) ^ ROR(a[4], 11) ^ ROR(a[4], 25)) + ((a[4] & a[5]) ^ (~a[4] & a[6])) + K[i] + w[i];
        uint32_t t2 = (ROR(a[0], 2) ^ ROR(a[0], 13) ^ ROR(a[0], 22)) + ((a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]));
        memmove(a + 1, a, 7 * sizeof a[0]); a[4] += t1; a[0] = t1 + t2;
    }
    for (int i = 0; i < 8; ++i) h[i] += a[i];
}
void sgo_sha256(const uint8_t *d, size_t len, char hex[65])
{
    uint32_t h[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    uint8_t tail[128] = { 0 };
    size_t full = len / 64 * 64, rem = len - full, tl = rem < 56 ? 64 : 128;
    uint64_t bits = (uint64_t)len * 8;
    for (size_t i = 0; i < full; i += 64) sha_block(h, d + i);
    if (rem) memcpy(tail, d + full, rem);
    tail[rem] = 0x80;
    for (int i = 0; i < 8; ++i) tail[tl - 1 - i] = (uint8_t)(bits >> (8 * i));
    sha_block(h, tail);
    if (tl == 128) sha_block(h, tail + 64);
    for (int i = 0; i < 8; ++i) sprintf(hex + i * 8, "%08x", h[i]);
}

static uint32_t crc32_of(const uint8_t *d, size_t n)
{
    static uint32_t t[256];
    uint32_t c = 0xFFFFFFFFu;
    if (!t[1]) for (uint32_t i = 0; i < 256; ++i) { uint32_t x = i; for (int k = 0; k < 8; ++k) x = x & 1 ? 0xEDB88320u ^ (x >> 1) : x >> 1; t[i] = x; }
    while (n--) c = t[(c ^ *d++) & 255] ^ (c >> 8);
    return ~c;
}

/* ---------- filesystem helpers ---------- */
int sgo_mkdirs(const char *path)
{
    char b[512];
    size_t n = strlen(path);
    if (n >= sizeof b) return -1;
    memcpy(b, path, n + 1);
    for (char *p = b + 1; *p; ++p) if (*p == '/') { *p = 0; if (mkdir(b, 0755) && errno != EEXIST) return -1; *p = '/'; }
    return mkdir(b, 0755) && errno != EEXIST ? -1 : 0;
}

int sgo_rmtree(const char *path)
{
    struct stat st;
    if (lstat(path, &st)) return errno == ENOENT ? 0 : -1;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        struct dirent *e;
        if (!d) return -1;
        while ((e = readdir(d))) {
            char sub[768];
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            snprintf(sub, sizeof sub, "%s/%s", path, e->d_name);
            if (sgo_rmtree(sub)) { closedir(d); return -1; }
        }
        closedir(d);
        return rmdir(path);
    }
    return unlink(path);
}

static int write_file(const char *path, const uint8_t *d, size_t n, mode_t mode)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, mode);
    if (fd < 0) return -1;
    while (n) { ssize_t w = write(fd, d, n); if (w < 0) { if (errno == EINTR) continue; close(fd); return -1; } d += w; n -= (size_t)w; }
    if (fsync(fd) && errno != EINVAL && errno != EROFS) { close(fd); return -1; }
    return close(fd);
}

static long read_small(const char *path, char *buf, size_t max)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t n;
    if (fd < 0) return -1;
    n = read(fd, buf, max - 1);
    close(fd);
    if (n < 0) return -1;
    buf[n] = 0;
    return n;
}

/* ---------- validation rules ---------- */
static int portable_path(const char *s)
{
    static const char *reserved[] = { "CON", "PRN", "AUX", "NUL", 0 };
    size_t n = strlen(s), i = 0;
    if (n == 0 || n > 160) return 0;
    while (i <= n) {
        size_t j = i, stem;
        char up[8] = { 0 };
        while (s[j] && s[j] != '/') ++j;
        if (j == i) return 0;
        if (!(isalnum((unsigned char)s[i]) || s[i] == '_')) return 0;
        for (size_t k = i; k < j; ++k) if (!(isalnum((unsigned char)s[k]) || s[k] == '_' || s[k] == '.' || s[k] == '-') || (unsigned char)s[k] > 126) return 0;
        if (s[j - 1] == '.') return 0;
        for (stem = i; stem < j && s[stem] != '.'; ++stem) if (stem - i < 7) up[stem - i] = (char)toupper((unsigned char)s[stem]);
        if (stem - i <= 4) {
            for (int r = 0; reserved[r]; ++r) if (!strcmp(up, reserved[r])) return 0;
            if (stem - i == 4 && (!strncmp(up, "COM", 3) || !strncmp(up, "LPT", 3)) && up[3] >= '1' && up[3] <= '9') return 0;
        }
        i = j + 1;
    }
    return 1;
}

static int valid_id(const char *s)
{
    int parts = 0;
    size_t n = strlen(s);
    if (n == 0 || n > 100) return 0;
    for (const char *p = s; ; ) {
        if (!(*p >= 'a' && *p <= 'z')) return 0;
        while ((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9')) ++p;
        ++parts;
        if (!*p) break;
        if (*p++ != '.') return 0;
    }
    return parts >= 3;
}

static int valid_version(const char *s)
{
    for (int part = 0; part < 3; ++part) {
        int digits = 0;
        if (*s == '0') { ++s; digits = 1; }
        else while (*s >= '0' && *s <= '9') { ++s; if (++digits > 9) return 0; }
        if (!digits) return 0;
        if (part < 2 && *s++ != '.') return 0;
    }
    return *s == 0;
}

static uint16_t r16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t r32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t r64(const uint8_t *p) { return r32(p) | (uint64_t)r32(p + 4) << 32; }

static int check_elf(const uint8_t *d, size_t n)
{
    uint64_t entry, phoff;
    unsigned phsize, phnum;
    int ok = 0;
    if (n < 64 || memcmp(d, "\x7f" "ELF\x02\x01\x01", 7) || (d[7] != 0 && d[7] != 3)) return 0;
    if ((r16(d + 16) != 2 && r16(d + 16) != 3) || r16(d + 18) != 183 || r32(d + 20) != 1 || r16(d + 52) != 64) return 0;
    entry = r64(d + 24); phoff = r64(d + 32); phsize = r16(d + 54); phnum = r16(d + 56);
    if (phsize != 56 || phnum == 0 || phnum > 128 || phoff < 64 || phoff > n || phoff + (uint64_t)phsize * phnum > n) return 0;
    for (unsigned i = 0; i < phnum; ++i) {
        const uint8_t *p = d + phoff + (size_t)i * 56;
        uint64_t off = r64(p + 8), va = r64(p + 16), fsz = r64(p + 32), msz = r64(p + 40), al = r64(p + 48);
        if (off > n || fsz > n - off) return 0;
        if (r32(p) == 1) {
            if (fsz > msz || va + msz < va) return 0;
            if (al > 1 && ((al & (al - 1)) || va % al != off % al)) return 0;
            if ((r32(p + 4) & 1) && entry >= va && entry < va + fsz) ok = 1;
        }
    }
    return entry != 0 && ok;
}

/* ---------- minimal strict JSON reader for the manifest ---------- */
typedef struct { const char *p, *end; int bad; } Js;
static void js_ws(Js *j) { while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) ++j->p; }
static int js_ch(Js *j, char c) { js_ws(j); if (j->p < j->end && *j->p == c) { ++j->p; return 1; } return 0; }
static int js_str(Js *j, char *out, size_t max)
{
    size_t n = 0;
    js_ws(j);
    if (j->p >= j->end || *j->p != '"') return j->bad = 1, -1;
    for (++j->p; j->p < j->end && *j->p != '"'; ) {
        unsigned c = (unsigned char)*j->p++;
        if (c < 32) return j->bad = 1, -1;
        if (c == '\\') {
            if (j->p >= j->end) return j->bad = 1, -1;
            c = (unsigned char)*j->p++;
            switch (c) {
            case 'n': c = '\n'; break; case 't': c = '\t'; break; case 'r': c = '\r'; break; case 'b': c = '\b'; break; case 'f': c = '\f'; break;
            case '"': case '\\': case '/': break;
            case 'u': {
                unsigned v = 0;
                if (j->end - j->p < 4) return j->bad = 1, -1;
                for (int k = 0; k < 4; ++k) { int h = *j->p++; v = v * 16 + (unsigned)(isdigit(h) ? h - '0' : (tolower(h) >= 'a' && tolower(h) <= 'f') ? tolower(h) - 'a' + 10 : 99); if (v > 0xFFFF) return j->bad = 1, -1; }
                if (v >= 0xD800 && v <= 0xDFFF) return j->bad = 1, -1;
                if (v < 0x80) c = v;
                else { char u[3]; int m = v < 0x800 ? 2 : 3;
                    if (m == 2) { u[0] = (char)(0xC0 | v >> 6); u[1] = (char)(0x80 | (v & 63)); }
                    else { u[0] = (char)(0xE0 | v >> 12); u[1] = (char)(0x80 | ((v >> 6) & 63)); u[2] = (char)(0x80 | (v & 63)); }
                    if (n + (size_t)m >= max) return j->bad = 1, -1;
                    memcpy(out + n, u, (size_t)m); n += (size_t)m; continue; }
                break; }
            default: return j->bad = 1, -1;
            }
        }
        if (n + 1 >= max) return j->bad = 1, -1;
        out[n++] = (char)c;
    }
    if (j->p >= j->end) return j->bad = 1, -1;
    ++j->p; out[n] = 0;
    return (int)n;
}

static int parse_manifest(const uint8_t *data, size_t len, SgoPkg *p, char *err, size_t errn)
{
    Js j = { (const char *)data, (const char *)data + len, 0 };
    unsigned seen = 0;
    char key[32], tmp[64];
    static const char *keys[] = { "schema", "id", "version", "name", "arch", "runtime", "abi", "entrypoint", "dependencies", "permissions", "files" };
    if (!js_ch(&j, '{')) FAIL("manifesto: JSON inválido");
    do {
        int k = -1;
        if (js_str(&j, key, sizeof key) < 0 || !js_ch(&j, ':')) FAIL("manifesto: JSON inválido");
        for (int i = 0; i < 11; ++i) if (!strcmp(key, keys[i])) k = i;
        if (k < 0) FAIL("manifesto: campo desconhecido '%s'", key);
        if (seen & (1u << k)) FAIL("manifesto: chave duplicada '%s'", key);
        seen |= 1u << k;
        switch (k) {
        case 0: js_ws(&j); if (j.p >= j.end || *j.p++ != '1' || (j.p < j.end && (isdigit((unsigned char)*j.p) || *j.p == '.' || *j.p == 'e' || *j.p == 'E'))) FAIL("schema não suportado"); break;
        case 1: if (js_str(&j, p->id, sizeof p->id) < 0 || !valid_id(p->id)) FAIL("id inválido (DNS reverso minúsculo)"); break;
        case 2: if (js_str(&j, p->version, sizeof p->version) < 0 || !valid_version(p->version)) FAIL("versão inválida"); break;
        case 3: { int n = js_str(&j, p->name, sizeof p->name), chars = 0;
                  if (n < 1) FAIL("nome inválido");
                  for (int i = 0; i < n; ++i) { unsigned char c = (unsigned char)p->name[i]; if (c < 32 || c == 127) FAIL("nome inválido"); if ((c & 0xC0) != 0x80) ++chars; }
                  if (chars > 100) FAIL("nome inválido"); break; }
        case 4: if (js_str(&j, tmp, sizeof tmp) < 0 || strcmp(tmp, "aarch64")) FAIL("arquitetura não suportada"); break;
        case 5: if (js_str(&j, tmp, sizeof tmp) < 0 || strcmp(tmp, "native-linux-aarch64")) FAIL("runtime não suportado"); break;
        case 6: if (js_str(&j, tmp, sizeof tmp) < 0 || strcmp(tmp, SGO_ABI)) FAIL("ABI não suportada"); break;
        case 7: if (js_str(&j, p->entrypoint, sizeof p->entrypoint) < 0) FAIL("entrypoint inválido"); break;
        case 8: if (!js_ch(&j, '[') || !js_ch(&j, ']')) FAIL("dependências devem ser lista vazia"); break;
        case 9:
            if (!js_ch(&j, '[')) FAIL("permissões inválidas");
            if (!js_ch(&j, ']')) do {
                static const char *ok[] = { "network.client", "audio.output", "input.controller", "input.touch" };
                int good = 0;
                if (p->nperms >= 4 || js_str(&j, p->perms[p->nperms], sizeof p->perms[0]) < 0) FAIL("permissões inválidas");
                for (int i = 0; i < 4; ++i) good |= !strcmp(p->perms[p->nperms], ok[i]);
                for (int i = 0; i < p->nperms; ++i) if (!strcmp(p->perms[i], p->perms[p->nperms])) good = 0;
                if (!good) FAIL("permissão desconhecida ou duplicada");
                ++p->nperms;
            } while (js_ch(&j, ','));
            else break;
            if (!js_ch(&j, ']')) FAIL("permissões inválidas");
            break;
        case 10:
            if (!js_ch(&j, '{')) FAIL("mapa de arquivos inválido");
            if (js_ch(&j, '}')) FAIL("mapa de arquivos vazio");
            do {
                SgoFile *f;
                if (p->nfiles >= SGO_MAX_MEMBERS - 1) FAIL("arquivos demais");
                p->files = realloc(p->files, (size_t)(p->nfiles + 1) * sizeof *p->files);
                if (!p->files) FAIL("sem memória");
                f = &p->files[p->nfiles]; memset(f, 0, sizeof *f);
                if (js_str(&j, f->path, sizeof f->path) < 0 || !js_ch(&j, ':') || js_str(&j, f->sha, sizeof f->sha) != 64) FAIL("mapa de arquivos inválido");
                if (!portable_path(f->path) || strncmp(f->path, "payload/", 8)) FAIL("caminho inválido: %.60s", f->path);
                for (int i = 0; i < 64; ++i) if (!(isdigit((unsigned char)f->sha[i]) || (f->sha[i] >= 'a' && f->sha[i] <= 'f'))) FAIL("digest inválido");
                for (int i = 0; i < p->nfiles; ++i) if (!strcmp(p->files[i].path, f->path)) FAIL("chave duplicada em files");
                ++p->nfiles;
            } while (js_ch(&j, ','));
            if (!js_ch(&j, '}')) FAIL("mapa de arquivos inválido");
            break;
        }
        if (j.bad) FAIL("manifesto: JSON inválido");
    } while (js_ch(&j, ','));
    if (!js_ch(&j, '}')) FAIL("manifesto: JSON inválido");
    js_ws(&j);
    if (j.p != j.end) FAIL("manifesto: dados após o objeto");
    if (seen != 0x7FF) FAIL("manifesto: campos obrigatórios ausentes");
    for (int i = 0; i < p->nfiles; ++i) if (!strcmp(p->files[i].path, p->entrypoint)) return 0;
    FAIL("entrypoint ausente de files");
}

/* ---------- archive ---------- */
void sgo_pkg_free(SgoPkg *p) { free(p->files); free(p->raw); memset(p, 0, sizeof *p); }

static int load(const char *path, SgoPkg *p, char *err, size_t errn)
{
    struct stat st;
    size_t n = strlen(path), got = 0, eocd, cd, total = 0;
    unsigned count;
    int fd, have_manifest = 0;
    if (n < 5 || strcmp(path + n - 4, ".sgo")) FAIL("extensão .sgo esperada");
    fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) FAIL("não foi possível abrir: %s", strerror(errno));
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { close(fd); FAIL("não é arquivo regular"); }
    if (st.st_size > (off_t)SGO_MAX_ARCHIVE) { close(fd); FAIL("pacote excede 64 MiB"); }
    p->raw = malloc((size_t)st.st_size + 1);
    if (!p->raw) { close(fd); FAIL("sem memória"); }
    while (got < (size_t)st.st_size) { ssize_t r = read(fd, p->raw + got, (size_t)st.st_size - got); if (r <= 0) break; got += (size_t)r; }
    close(fd);
    if (got != (size_t)st.st_size || got < 22) FAIL("leitura incompleta ou arquivo truncado");
    p->raw_len = got;
    for (eocd = got - 22; ; --eocd) {
        if (r32(p->raw + eocd) == 0x06054b50 && eocd + 22 + r16(p->raw + eocd + 20) == got) break;
        if (eocd == 0 || got - eocd > 65557) FAIL("ZIP inválido");
    }
    count = r16(p->raw + eocd + 10);
    cd = r32(p->raw + eocd + 16);
    if (r16(p->raw + eocd + 4) || r16(p->raw + eocd + 6) || r16(p->raw + eocd + 8) != count || count < 2 || count > SGO_MAX_MEMBERS || cd > eocd || r32(p->raw + eocd + 12) != eocd - cd) FAIL("ZIP inválido ou multi-volume");
    /* first pass: locate and parse the manifest */
    for (int pass = 0; pass < 2; ++pass) {
        size_t o = cd;
        int matched = 0;
        for (unsigned i = 0; i < count; ++i) {
            char name[164];
            const uint8_t *e = p->raw + o, *data;
            unsigned nl, el, cl, flags, method;
            uint32_t csize, usize, lho, mode;
            if (o + 46 > eocd || r32(e) != 0x02014b50) FAIL("diretório ZIP inválido");
            flags = r16(e + 8); method = r16(e + 10); csize = r32(e + 20); usize = r32(e + 24);
            nl = r16(e + 28); el = r16(e + 30); cl = r16(e + 32); lho = r32(e + 42); mode = r32(e + 38) >> 16;
            if (o + 46 + nl + el + cl > eocd || nl == 0 || nl > 160) FAIL("nome de membro inválido");
            memcpy(name, e + 46, nl); name[nl] = 0;
            if (strlen(name) != nl || !portable_path(name)) FAIL("caminho não portável no ZIP");
            if ((mode & S_IFMT) != 0 && (mode & S_IFMT) != S_IFREG) FAIL("membro não regular");
            if (method != 0 || (flags & 1) || csize != usize) FAIL("somente ZIP_STORED sem criptografia");
            if (usize > (strcmp(name, "manifest.json") ? SGO_MAX_FILE : SGO_MAX_MANIFEST)) FAIL("membro grande demais");
            if ((size_t)lho + 30 > cd || r32(p->raw + lho) != 0x04034b50) FAIL("cabeçalho local inválido");
            data = p->raw + lho + 30 + r16(p->raw + lho + 26) + r16(p->raw + lho + 28);
            if (data + usize > p->raw + cd) FAIL("dados fora do arquivo");
            if (pass == 0) {
                total += usize;
                if (!strcmp(name, "manifest.json")) {
                    if (have_manifest) FAIL("membro duplicado");
                    have_manifest = 1; p->manifest = data; p->manifest_len = usize;
                    if (crc32_of(data, usize) != r32(e + 16)) FAIL("CRC divergente: manifest.json");
                }
            } else if (strcmp(name, "manifest.json")) {
                int found = -1;
                for (int k = 0; k < p->nfiles; ++k) if (!strcmp(p->files[k].path, name)) found = k;
                if (found < 0) FAIL("membro não declarado: %.60s", name);
                if (p->files[found].data) FAIL("membro duplicado: %.60s", name);
                if (crc32_of(data, usize) != r32(e + 16)) FAIL("CRC divergente: %.60s", name);
                p->files[found].data = data; p->files[found].size = usize; ++matched;
            }
            o += 46 + nl + el + cl;
        }
        if (pass == 0) {
            if (total > SGO_MAX_ARCHIVE) FAIL("conteúdo excede o limite");
            if (!have_manifest) FAIL("manifest.json ausente");
            if (parse_manifest(p->manifest, p->manifest_len, p, err, errn)) return -1;
            if ((unsigned)p->nfiles + 1 != count) FAIL("conteúdo difere do manifesto");
        } else if (matched != p->nfiles) FAIL("arquivo declarado ausente");
    }
    for (int i = 0; i < p->nfiles; ++i) {
        char hex[65];
        for (int k = 0; k < i; ++k) if (!strcasecmp(p->files[k].path, p->files[i].path)) FAIL("nomes em conflito por maiúsculas");
        sgo_sha256(p->files[i].data, p->files[i].size, hex);
        if (strcmp(hex, p->files[i].sha)) FAIL("SHA-256 divergente: %.60s", p->files[i].path);
        if (!strcmp(p->files[i].path, p->entrypoint) && !check_elf(p->files[i].data, p->files[i].size)) FAIL("entrypoint não é ELF AArch64 válido");
    }
    sgo_sha256(p->raw, p->raw_len, p->sha);
    return 0;
}

int sgo_pkg_load(const char *path, SgoPkg *p, char *err, size_t errn)
{
    memset(p, 0, sizeof *p);
    if (load(path, p, err, errn)) { sgo_pkg_free(p); return -1; }
    return 0;
}

/* ---------- installed applications ---------- */
int sgo_app_installed(const char *root, const char *id, char *version, size_t n)
{
    char path[512], v[40];
    long r;
    snprintf(path, sizeof path, "%s/apps/%s/current", root, id);
    r = read_small(path, v, sizeof v);
    if (r <= 0) return 0;
    while (r > 0 && (v[r - 1] == '\n' || v[r - 1] == ' ')) v[--r] = 0;
    if (!valid_version(v)) return 0;
    if (version) snprintf(version, n, "%s", v);
    return 1;
}

int sgo_pkg_install(const SgoPkg *p, const char *root, char *err, size_t errn)
{
    char base[400], stage[448], final[448], path[768], cur[448], tmp[448], old[40];
    int had = sgo_app_installed(root, p->id, old, sizeof old);
    snprintf(base, sizeof base, "%s/apps/%s", root, p->id);
    snprintf(stage, sizeof stage, "%s/.stage", base);
    snprintf(final, sizeof final, "%s/%s", base, p->version);
    if (sgo_mkdirs(base)) FAIL("não foi possível criar %s: %s", base, strerror(errno));
    if (sgo_rmtree(stage) || mkdir(stage, 0755)) FAIL("staging indisponível: %s", strerror(errno));
    for (int i = 0; i < p->nfiles; ++i) {
        char *slash;
        snprintf(path, sizeof path, "%s/%s", stage, p->files[i].path);
        slash = strrchr(path, '/'); *slash = 0;
        if (sgo_mkdirs(path)) { sgo_rmtree(stage); FAIL("falha ao criar diretório: %s", strerror(errno)); }
        *slash = '/';
        if (write_file(path, p->files[i].data, p->files[i].size, strcmp(p->files[i].path, p->entrypoint) ? 0644 : 0755)) { sgo_rmtree(stage); FAIL("falha de escrita (%s): %s", p->files[i].path, strerror(errno)); }
    }
    snprintf(path, sizeof path, "%s/manifest.json", stage);
    if (write_file(path, p->manifest, p->manifest_len, 0644)) { sgo_rmtree(stage); FAIL("falha ao gravar manifesto"); }
    /* read back and verify before activation */
    for (int i = 0; i < p->nfiles; ++i) {
        char hex[65];
        uint8_t *buf = malloc(p->files[i].size + 1);
        int fd, ok = 0;
        snprintf(path, sizeof path, "%s/%s", stage, p->files[i].path);
        fd = open(path, O_RDONLY | O_CLOEXEC);
        if (buf && fd >= 0) { size_t g = 0; ssize_t r; while (g < p->files[i].size && (r = read(fd, buf + g, p->files[i].size - g)) > 0) g += (size_t)r; if (g == p->files[i].size) { sgo_sha256(buf, g, hex); ok = !strcmp(hex, p->files[i].sha); } }
        if (fd >= 0) close(fd);
        free(buf);
        if (!ok) { sgo_rmtree(stage); FAIL("verificação pós-escrita falhou: %s", p->files[i].path); }
    }
    if (sgo_rmtree(final) || rename(stage, final)) { sgo_rmtree(stage); FAIL("ativação falhou: %s", strerror(errno)); }
    snprintf(cur, sizeof cur, "%s/current", base);
    snprintf(tmp, sizeof tmp, "%s/current.tmp", base);
    if (had && strcmp(old, p->version)) { snprintf(path, sizeof path, "%s/previous", base); write_file(path, (const uint8_t *)old, strlen(old), 0644); }
    if (write_file(tmp, (const uint8_t *)p->version, strlen(p->version), 0644) || rename(tmp, cur)) FAIL("ponteiro de versão falhou: %s", strerror(errno));
    sync();
    return 0;
}

static long tree_bytes(const char *path, int *files)
{
    struct stat st;
    long total = 0;
    if (lstat(path, &st)) return 0;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        struct dirent *e;
        if (!d) return 0;
        while ((e = readdir(d))) { char sub[768]; if (e->d_name[0] == '.' && (!e->d_name[1] || (e->d_name[1] == '.' && !e->d_name[2]))) continue; snprintf(sub, sizeof sub, "%s/%s", path, e->d_name); total += tree_bytes(sub, files); }
        closedir(d);
        return total;
    }
    if (files) ++*files;
    return (long)st.st_size;
}

static int cmp_app(const void *a, const void *b) { return strcasecmp(((const SgoApp *)a)->name, ((const SgoApp *)b)->name); }

int sgo_app_list(const char *root, SgoApp *out, int max)
{
    char dir[400], path[768], err[96];
    DIR *d;
    struct dirent *e;
    int n = 0;
    snprintf(dir, sizeof dir, "%s/apps", root);
    d = opendir(dir);
    if (!d) return 0;
    while (n < max && (e = readdir(d))) {
        SgoApp *a = &out[n];
        SgoPkg p;
        static char mbuf[SGO_MAX_MANIFEST];
        long len;
        if (e->d_name[0] == '.' || !valid_id(e->d_name)) continue;
        memset(a, 0, sizeof *a); memset(&p, 0, sizeof p);
        if (!sgo_app_installed(root, e->d_name, a->version, sizeof a->version)) continue;
        snprintf(a->dir, sizeof a->dir, "%s/%s/%s", dir, e->d_name, a->version);
        snprintf(path, sizeof path, "%s/manifest.json", a->dir);
        len = read_small(path, mbuf, sizeof mbuf);
        if (len <= 0 || parse_manifest((const uint8_t *)mbuf, (size_t)len, &p, err, sizeof err) || strcmp(p.id, e->d_name)) { free(p.files); continue; }
        snprintf(a->id, sizeof a->id, "%s", p.id);
        snprintf(a->name, sizeof a->name, "%s", p.name);
        snprintf(a->entry, sizeof a->entry, "%s/%s", a->dir, p.entrypoint);
        for (int i = 0; i < p.nperms; ++i) { if (i) strcat(a->perms, ", "); strcat(a->perms, p.perms[i]); }
        a->bytes = tree_bytes(a->dir, &a->nfiles);
        free(p.files);
        ++n;
    }
    closedir(d);
    qsort(out, (size_t)n, sizeof *out, cmp_app);
    return n;
}

int sgo_app_remove(const char *root, const char *id, char *err, size_t errn)
{
    char path[512];
    if (!valid_id(id)) FAIL("id inválido");
    snprintf(path, sizeof path, "%s/apps/%s", root, id);
    if (sgo_rmtree(path)) FAIL("remoção falhou: %s", strerror(errno));
    sync();
    return 0;
}
