/* Loja silent install queue (src/sgo_store_queue.h) with a fake Android shell that plays pm:
 * install of base + split (copied into the container's /data/local/tmp, base first, Play Store as installer),
 * pm failure reported, removal, invalid queue names ignored, nothing left behind, queue emptied. */
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdlib.h>
#include "sgo_store_queue.h"

static char cmds[16][4096];
static int n_cmds;
static const char *android_data;
static int fails, passes;
#define CHECK(c, m) do { if (c) { printf("ok: %s\n", m); ++passes; } else { printf("FALHOU: %s\n", m); ++fails; } } while (0)

static void say(const char *fmt, ...) { va_list ap; va_start(ap, fmt); printf("  [log] "); vprintf(fmt, ap); printf("\n"); va_end(ap); }
static int exists(const char *p) { return access(p, F_OK) == 0; }
static int fake_sh(const char *cmd, char *out, size_t n)
{
    snprintf(cmds[n_cmds++ % 16], sizeof cmds[0], "%s", cmd);
    if (!strncmp(cmd, "pm install-multiple", 19)) {
        /* every path given must exist in the container's data at that moment (/data -> android_data) */
        char c[4096], *t, *save;
        snprintf(c, sizeof c, "%s", cmd);
        for (t = strtok_r(c, " ", &save); t; t = strtok_r(0, " ", &save))
            if (!strncmp(t, "/data/", 6)) {
                char p[700];
                snprintf(p, sizeof p, "%s/%s", android_data, t + 6);
                if (!exists(p)) { snprintf(out, n, "Failure [missing %s]\n", t); return 1; }
            }
        if (strstr(cmd, "com.quebrado")) { snprintf(out, n, "Failure [INSTALL_FAILED_NO_MATCHING_ABIS: Failed to extract native libraries]\n"); return 1; }
        snprintf(out, n, "Success\n"); return 0;
    }
    if (!strncmp(cmd, "pm uninstall", 12)) { snprintf(out, n, "Success\n"); return 0; }
    snprintf(out, n, "?\n"); return 1;
}
static void put(const char *p, const char *text) { FILE *f = fopen(p, "w"); if (f) { fputs(text, f); fclose(f); } }
static int file_has(const char *p, const char *s) { char b[400] = ""; FILE *f = fopen(p, "r"); if (!f) return 0; if (!fgets(b, sizeof b, f)) b[0] = 0; fclose(f); return strstr(b, s) != 0; }

int main(int argc, char **argv)
{
    char st[400], ad[400], p[600];
    if (argc < 2) return 2;
    snprintf(st, sizeof st, "%s/state", argv[1]); snprintf(ad, sizeof ad, "%s/android-data", argv[1]);
    android_data = ad;
    mkdir(st, 0755); mkdir(ad, 0755);
    snprintf(p, sizeof p, "%s/local", ad); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/local/tmp", ad); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/apk", st); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/pending", st); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/remove", st); mkdir(p, 0755);
    /* app 1: base + split, app 2: pm refuses it, removal of app 3, bad names in the queues */
    snprintf(p, sizeof p, "%s/apk/org.exemplo.app", st); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/apk/org.exemplo.app/split_config.arm64_v8a.apk", st); put(p, "SPLIT");
    snprintf(p, sizeof p, "%s/apk/org.exemplo.app/base.apk", st); put(p, "BASE");
    snprintf(p, sizeof p, "%s/apk/org.exemplo.app/notas.txt", st); put(p, "nao e apk");
    snprintf(p, sizeof p, "%s/pending/org.exemplo.app", st); put(p, "org.exemplo.app\t7\t2\n");
    snprintf(p, sizeof p, "%s/apk/com.quebrado.jogo", st); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/apk/com.quebrado.jogo/base.apk", st); put(p, "X");
    snprintf(p, sizeof p, "%s/pending/com.quebrado.jogo", st); put(p, "");
    snprintf(p, sizeof p, "%s/remove/com.velho.app", st); put(p, "");
    snprintf(p, sizeof p, "%s/pending/semponto", st); put(p, "");
    snprintf(p, sizeof p, "%s/remove/a..b", st); put(p, "");

    int changed = store_queue_run(st, ad, fake_sh, say);
    CHECK(changed == 2, "2 mudanças (1 instalado + 1 removido; o que falhou não conta)");
    {
        int found = 0;
        for (int i = 0; i < n_cmds; ++i)
            if (strstr(cmds[i], "org.exemplo.app") && strstr(cmds[i], "install-multiple")) {
                char *b = strstr(cmds[i], "/base.apk"), *s = strstr(cmds[i], "/split_config.arm64_v8a.apk");
                found = 1;
                CHECK(b && s && b < s, "base.apk antes do split no comando pm");
                CHECK(strstr(cmds[i], "-r -i com.android.vending") != 0, "instalador = Play Store (-i com.android.vending), substitui (-r)");
                CHECK(!strstr(cmds[i], "notas.txt"), "arquivo que não é APK fica de fora");
            }
        CHECK(found, "pm install-multiple chamado para org.exemplo.app");
    }
    snprintf(p, sizeof p, "%s/result/org.exemplo.app", st); CHECK(file_has(p, "instalado"), "resultado: instalado");
    snprintf(p, sizeof p, "%s/result/com.quebrado.jogo", st); CHECK(file_has(p, "erro: Failure [INSTALL_FAILED_NO_MATCHING_ABIS"), "falha do pm vira resultado legível");
    snprintf(p, sizeof p, "%s/result/com.velho.app", st); CHECK(file_has(p, "removido"), "remoção: pm uninstall + resultado removido");
    {
        int bad = 0;
        for (int i = 0; i < n_cmds; ++i) if (strstr(cmds[i], "semponto") || strstr(cmds[i], "a..b")) bad = 1;
        CHECK(!bad, "nomes inválidos na fila nunca chegam ao pm");
    }
    snprintf(p, sizeof p, "%s/pending/org.exemplo.app", st); CHECK(!exists(p), "fila de instalação esvaziada");
    snprintf(p, sizeof p, "%s/remove/com.velho.app", st); CHECK(!exists(p), "fila de remoção esvaziada");
    snprintf(p, sizeof p, "%s/local/tmp/rhos/org.exemplo.app", ad); CHECK(!exists(p), "cópia temporária no Android apagada");
    snprintf(p, sizeof p, "%s/apk/org.exemplo.app", st); CHECK(!exists(p), "APKs baixados apagados depois de instalar (libera espaço)");
    n_cmds = 0;
    CHECK(store_queue_run(st, ad, fake_sh, say) == 0 && n_cmds == 0, "segunda passada: nada a fazer, nenhum comando");
    printf("%d ok, %d falhas\n", passes, fails);
    return fails != 0;
}
