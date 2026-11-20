/* SGO package manager: validates and installs ".sgo" schema 1 packages.
 * Rules mirror sgo/packages.py from SGO DevBase 0.7.0 (same limits and checks). */
#ifndef SGO_PKG_H
#define SGO_PKG_H
#include <stddef.h>
#include <stdint.h>

#define SGO_MAX_ARCHIVE (64u * 1024 * 1024)
#define SGO_MAX_FILE (32u * 1024 * 1024)
#define SGO_MAX_MANIFEST 65536u
#define SGO_MAX_MEMBERS 1024
#define SGO_ABI "linux-gnu-aarch64-experimental-v1"

typedef struct { char path[164]; char sha[65]; const uint8_t *data; uint32_t size; } SgoFile;
typedef struct {
    char id[104], version[32], name[404], entrypoint[164];
    char perms[4][24]; int nperms;
    SgoFile *files; int nfiles;
    uint8_t *raw; size_t raw_len;      /* whole archive, one immutable snapshot */
    const uint8_t *manifest; uint32_t manifest_len;
    char sha[65];
} SgoPkg;

typedef struct { char id[104], version[32], name[404], entry[512], dir[400], perms[112]; long bytes; int nfiles; } SgoApp;

int  sgo_pkg_load(const char *path, SgoPkg *p, char *err, size_t errn);
void sgo_pkg_free(SgoPkg *p);
int  sgo_pkg_install(const SgoPkg *p, const char *root, char *err, size_t errn);
int  sgo_app_list(const char *root, SgoApp *out, int max);
int  sgo_app_remove(const char *root, const char *id, char *err, size_t errn);
int  sgo_app_installed(const char *root, const char *id, char *version, size_t n);

void sgo_sha256(const uint8_t *data, size_t len, char hex[65]);
int  sgo_mkdirs(const char *path);
int  sgo_rmtree(const char *path);
#endif
