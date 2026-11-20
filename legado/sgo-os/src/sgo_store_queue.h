/* RhOS native store (the "Loja" tab), Android side: silent install and removal.
 *
 * The runtime backend (play-cli) downloads an app into <state>/apk/<pkg>/ (base.apk + split_*.apk, SHA-256 checked)
 * and queues it as <state>/pending/<pkg>; the interface queues removals as <state>/remove/<pkg>.
 * When the Android container has booted, sgo-android runs this queue through Android's own package manager:
 *   install:  the APKs are copied to the container's /data/local/tmp/rhos/<pkg>/ and installed with
 *             "pm install-multiple -r -i com.android.vending" (Play Store as installer, so it can update them later)
 *   remove:   "pm uninstall <pkg>"
 * Nothing is shown on the screen. Result per package in <state>/result/<pkg>: "instalado", "removido" or "erro: <msg>".
 * <state> = the runtime's /root/.rhos-play as seen from RhOS (<data>/home/linux/.rhos-play).
 * Header-only so tests/test_store_queue.c can drive it with a fake shell. */
#ifndef SGO_STORE_QUEUE_H
#define SGO_STORE_QUEUE_H
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef int (*store_sh_fn)(const char *cmd, char *out, size_t n);
typedef void (*store_log_fn)(const char *fmt, ...);

static int store_pkg_ok(const char *p)       /* Android package name: letters, digits, '_' and dots, no "..", no "/" */
{
    int dots = 0;
    if (!p[0] || p[0] == '.' || strlen(p) > 120) return 0;
    for (const char *c = p; *c; ++c) {
        if (*c == '.') { if (c[1] == '.' || !c[1]) return 0; ++dots; }
        else if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_')) return 0;
    }
    return dots > 0;
}
static int store_apk_name_ok(const char *n)  /* base.apk, split_<name>.apk */
{
    size_t l = strlen(n);
    if (l < 5 || l > 120 || strcmp(n + l - 4, ".apk") || n[0] == '.') return 0;
    for (const char *c = n; *c; ++c) if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_' || *c == '.' || *c == '-')) return 0;
    return 1;
}
static int store_copy(const char *src, const char *dst)
{
    int in = open(src, O_RDONLY | O_CLOEXEC), out, rc = 0;
    static char b[1 << 16];
    ssize_t n;
    if (in < 0) return -1;
    if ((out = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644)) < 0) { close(in); return -1; }
    while ((n = read(in, b, sizeof b)) > 0) if (write(out, b, (size_t)n) != n) { rc = -1; break; }
    if (n < 0) rc = -1;
    if (fsync(out)) rc = -1;
    close(in); close(out);
    return rc;
}
static void store_result(const char *state, const char *pkg, const char *text)
{
    char p[600];
    FILE *f;
    snprintf(p, sizeof p, "%s/result", state); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/result/%s", state, pkg);
    if ((f = fopen(p, "w"))) { fprintf(f, "%s\n", text); fclose(f); }
}
static void store_rmdir_files(const char *dir)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    char p[700];
    while (d && (e = readdir(d))) { if (e->d_name[0] == '.') continue; snprintf(p, sizeof p, "%s/%s", dir, e->d_name); unlink(p); }
    if (d) closedir(d);
    rmdir(dir);
}
/* first line of pm's answer, for the log and the interface */
static void store_first_line(const char *out, char *line, size_t n)
{
    size_t k = 0;
    while (*out == '\n' || *out == '\r' || *out == ' ') ++out;
    while (out[k] && out[k] != '\n' && out[k] != '\r' && k + 1 < n) { line[k] = out[k]; ++k; }
    line[k] = 0;
    if (!k) snprintf(line, n, "sem resposta do gerenciador de pacotes");
}

static int store_install_one(const char *state, const char *android_data, const char *pkg, store_sh_fn sh, store_log_fn say)
{
    char src[600], tmp[600], dst[700], from[700], cmd[4096], out[2048], line[300];
    DIR *d;
    struct dirent *e;
    int files = 0, ok;
    size_t len;
    snprintf(src, sizeof src, "%s/apk/%s", state, pkg);
    snprintf(tmp, sizeof tmp, "%s/local/tmp/rhos", android_data); mkdir(tmp, 0771);
    snprintf(tmp, sizeof tmp, "%s/local/tmp/rhos/%s", android_data, pkg); store_rmdir_files(tmp);
    if (mkdir(tmp, 0755)) { say("loja: não criou %s", tmp); store_result(state, pkg, "erro: pasta temporária do Android"); return -1; }
    len = (size_t)snprintf(cmd, sizeof cmd, "pm install-multiple -r -i com.android.vending");
    if (!(d = opendir(src))) { say("loja: %s sem arquivos baixados", pkg); store_result(state, pkg, "erro: arquivos do download não encontrados"); store_rmdir_files(tmp); return -1; }
    /* base.apk first (pm accepts any order, but the log reads better) */
    for (int pass = 0; pass < 2; ++pass) {
        rewinddir(d);
        while ((e = readdir(d))) {
            if (!store_apk_name_ok(e->d_name) || (pass == 0) != !strcmp(e->d_name, "base.apk")) continue;
            snprintf(from, sizeof from, "%s/%s", src, e->d_name);
            snprintf(dst, sizeof dst, "%s/%s", tmp, e->d_name);
            if (store_copy(from, dst)) { closedir(d); say("loja: cópia de %s falhou", e->d_name); store_result(state, pkg, "erro: cópia do APK"); store_rmdir_files(tmp); return -1; }
            if (len + strlen(pkg) + strlen(e->d_name) + 40 >= sizeof cmd) break;
            len += (size_t)snprintf(cmd + len, sizeof cmd - len, " /data/local/tmp/rhos/%s/%s", pkg, e->d_name);
            ++files;
        }
    }
    closedir(d);
    if (!files) { store_result(state, pkg, "erro: download sem APK"); store_rmdir_files(tmp); return -1; }
    sh(cmd, out, sizeof out);
    ok = strstr(out, "Success") != 0;
    store_first_line(out, line, sizeof line);
    say("loja: instalar %s (%d arquivo(s)): %s", pkg, files, ok ? "ok" : line);
    if (ok) store_result(state, pkg, "instalado");
    else { char r[340]; snprintf(r, sizeof r, "erro: %s", line); store_result(state, pkg, r); }
    store_rmdir_files(tmp);
    store_rmdir_files(src);              /* the APKs are inside Android now (or failed: a new Instalar downloads again) */
    return ok ? 0 : -1;
}

/* Runs every queued install and removal. Returns how many packages changed (0 = nothing queued or all failed). */
static int store_queue_run(const char *state, const char *android_data, store_sh_fn sh, store_log_fn say)
{
    char dir[600], p[700], out[2048], line[300], cmd[200];
    static const char *q[] = { "pending", "remove" };
    int changed = 0;
    for (int k = 0; k < 2; ++k) {
        DIR *d;
        struct dirent *e;
        char names[64][128];
        int n = 0;
        snprintf(dir, sizeof dir, "%s/%s", state, q[k]);
        if (!(d = opendir(dir))) continue;
        while ((e = readdir(d)) && n < 64) if (e->d_name[0] != '.' && strlen(e->d_name) < 128) snprintf(names[n++], sizeof names[0], "%s", e->d_name);
        closedir(d);
        for (int i = 0; i < n; ++i) {
            snprintf(p, sizeof p, "%s/%s", dir, names[i]);
            unlink(p);                           /* taken off the queue first: a failing package never loops */
            if (!store_pkg_ok(names[i])) { say("loja: nome inválido na fila: %s", names[i]); continue; }
            if (k == 0) { if (!store_install_one(state, android_data, names[i], sh, say)) ++changed; continue; }
            snprintf(cmd, sizeof cmd, "pm uninstall %s", names[i]);
            sh(cmd, out, sizeof out);
            store_first_line(out, line, sizeof line);
            say("loja: remover %s: %s", names[i], strstr(out, "Success") ? "ok" : line);
            if (strstr(out, "Success")) { store_result(state, names[i], "removido"); ++changed; }
            else { char r[340]; snprintf(r, sizeof r, "erro: %s", line); store_result(state, names[i], r); }
        }
    }
    return changed;
}
#endif
