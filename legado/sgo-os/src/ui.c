/* RhOS (Rholow OS) interface - console shell for the Nintendo Switch OLED.
 * Visual language "Linha" (original to RhOS): black canvas, one turquoise accent, text tabs with a gliding
 * underline, a "stage" card that shows the focused game with procedural artwork, a shelf of games below,
 * glass shortcut tiles, a quick panel (Y), on-screen keyboard, volume indicator and interface sounds.
 * Everything shown is read from the running system; nothing is mocked.
 * POWER: short press = sleep, hold = power options. VOL +/-: system volume. */
#define _GNU_SOURCE
#include "sgo_gfx.h"
#include "sgo_input.h"
#include "sgo_pkg.h"
#include "sgo_qr.h"
#include "sgo_sfx.h"
#include "sgo_audio.h"
#include <ctype.h>
#include <dirent.h>
#include <linux/input.h>
#include <poll.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define OS_NAME "RhOS"
#define OS_LONG "Rholow OS"
#define SGO_VERSION "2.6.0"
enum { P_HOME, P_LIB, P_ANDROID, P_STEAM, P_SYSTEM, P_CONFIG, P_POWER, P_COUNT };
enum { M_NONE, M_APP, M_PKG, M_CONFIRM, M_POWER, M_GAME, M_CERT, M_UPDATE, M_KEYBOARD, M_QUICK, M_STORE };
enum { A_NONE, A_PAGE, A_ITEM, A_MODAL_BTN, A_BUTTON, A_KEY, A_QUICK, A_CAT, A_ROW, A_STATUS, A_SHORT };
enum { IC_HOME, IC_GRID, IC_ANDROID, IC_PAD, IC_CHIP, IC_GEAR, IC_POWER, IC_WIFI, IC_BT, IC_SPEAKER, IC_SUN, IC_LOCK,
       IC_HEADPHONES, IC_KEYBOARD, IC_REFRESH, IC_PLAY, IC_DOWNLOAD, IC_CHECK, IC_MOON, IC_RESTART, IC_INFO, IC_STORE,
       IC_TV, IC_MUTE, IC_SCREEN, IC_UPDATE, IC_MOUSE, IC_X };
#define X0 48
#define CW (LW - 2 * X0)
static const char *page_name[P_COUNT] = { "Início", "Biblioteca", "Loja", "Steam", "Sistema", "Configurações", "Energia" };
enum { CAT_WIFI, CAT_BT, CAT_SOUND, CAT_SCREEN, CAT_INPUT, CAT_UPDATE, CAT_ABOUT, CAT_COUNT };
static const char *cat_name[CAT_COUNT] = { "Wi-Fi", "Bluetooth", "Som", "Tela", "Controles e toque", "Atualizações", "Sobre" };
static const int cat_icon[CAT_COUNT] = { IC_WIFI, IC_BT, IC_SPEAKER, IC_SCREEN, IC_PAD, IC_UPDATE, IC_INFO };

typedef struct { char path[400], id[104], version[32], name[404]; long bytes; } Avail;
typedef struct { int x, y, w, h, act, arg; } Hit;
typedef struct { char pkg[128], label[96]; int res; } DroidApp;   /* res: index in the Loja search results, or -1 */
typedef struct { char pkg[128], title[96], dev[80], price[24], ver[40], rating[8], dl[28]; long size; } StoreApp;
typedef struct { unsigned appid; char name[120], oslist[40], win[200], lin[200], dev[80], year[8], ctrl[16], review[8]; } Game;
typedef struct { int dbm, secure, saved; char ssid[96]; } Net;
typedef struct { char addr[24], name[96], kind[16]; int paired, connected; } BtDev;

static const char *root;
static SgoApp apps[64];
static int n_apps;
static Avail avail[32];
static int n_avail;
static DroidApp droid[64];
static int n_droid;
static Game games[3000];          /* big Steam accounts: 1069 games in the 2.0.3 test (the old cap was 256) */
static int n_games;
static char recent[8][104];
static int page, sel[P_COUNT], modal, modal_sel, modal_item, confirm_act, home_zone, home_short;
static int cat, cat_focus, cat_row;            /* settings: category, 0 = list / 1 = detail, row in detail */
static char toast[200];
static long toast_t0;
static Hit hits[160];
static int n_hits, brightness = -1, bright_max, rot_cfg = -1, touch_cfg = -1, sounds_on = 1, sfx_vol = 70, anim_on = 1;
static char bl_path[300];
static int touch_hx = -1, touch_hy;

/* ---------- time & animation ---------- */
static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }
static long page_t0, modal_t0, osd_t0 = -100000, quick_t0;
static int animating, no_anim, page_dir;
static float approach(float cur, float target, float k)
{
    float d = target - cur;
    if (no_anim || !anim_on) return target;
    if (d > -0.4f && d < 0.4f) return target;
    animating = 1;
    return cur + d * k;
}
static int ease(long t0, long dur)      /* 0..255, ease-out cubic */
{
    long t = now_ms() - t0;
    if (t >= dur || no_anim || !anim_on) return 255;
    animating = 1;
    float x = (float)t / dur, e = 1 - (1 - x) * (1 - x) * (1 - x);
    return (int)(e * 255);
}

/* ---------- small helpers ---------- */
static long file_long(const char *p, long def) { FILE *f = fopen(p, "r"); long v = def; if (f) { if (fscanf(f, "%ld", &v) != 1) v = def; fclose(f); } return v; }
static int file_line(const char *p, char *out, size_t n)
{
    FILE *f = fopen(p, "r");
    size_t len;
    out[0] = 0;
    if (!f) return 0;
    len = fread(out, 1, n - 1, f); fclose(f);
    out[len] = 0;
    while (len && (out[len - 1] == '\n' || out[len - 1] == ' ' || out[len - 1] == 0)) out[--len] = 0;
    return len > 0;
}
static int write_file(const char *p, const char *text)
{
    FILE *f = fopen(p, "w");
    if (!f) return -1;
    if (text) fputs(text, f);
    return fclose(f);
}
static long meminfo(const char *key)
{
    FILE *f = fopen("/proc/meminfo", "r");
    char line[128];
    long v = -1;
    size_t k = strlen(key);
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) if (!strncmp(line, key, k) && line[k] == ':') { v = atol(line + k + 1); break; }
    fclose(f);
    return v;
}
static const char *sgo_status(const char *key, char *out, size_t n)
{
    FILE *f = fopen("/run/sgo/status", "r");
    char line[200];
    size_t k = strlen(key);
    snprintf(out, n, "-");
    if (!f) return out;
    while (fgets(line, sizeof line, f)) if (!strncmp(line, key, k) && line[k] == '=') { line[strcspn(line, "\n")] = 0; snprintf(out, n, "%s", line + k + 1); }
    fclose(f);
    return out;
}
static void set_toast(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt); vsnprintf(toast, sizeof toast, fmt, ap); va_end(ap);
    toast_t0 = now_ms();
}
static void human(long long bytes, char *out, size_t n)
{
    if (bytes >= 1LL << 30) snprintf(out, n, "%.1f GB", bytes / 1073741824.0);
    else if (bytes >= 1 << 20) snprintf(out, n, "%.1f MB", bytes / 1048576.0);
    else snprintf(out, n, "%lld KB", (bytes + 1023) / 1024);
}
static int exists(const char *p) { return access(p, F_OK) == 0; }
static int sgo_copy_file(const char *src, const char *dst, mode_t m)
{
    int in = open(src, O_RDONLY | O_CLOEXEC), out, rc = 0;
    char b[65536];
    ssize_t n;
    if (in < 0) return -1;
    if ((out = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, m)) < 0) { close(in); return -1; }
    while ((n = read(in, b, sizeof b)) > 0) if (write(out, b, (size_t)n) != n) { rc = -1; break; }
    close(in); close(out);
    return rc;
}
/* shell single-quoted copy of text (the store search runs through sh -c in the runtime) */
static void sh_quote(const char *s, char *out, size_t n)
{
    size_t k = 0;
    if (n < 3) { if (n) out[0] = 0; return; }
    out[k++] = '\'';
    for (; *s && k + 6 < n; ++s) {
        if (*s == '\'') { memcpy(out + k, "'\\''", 4); k += 4; }
        else if ((unsigned char)*s >= 0x20) out[k++] = *s;
    }
    out[k++] = '\''; out[k] = 0;
}
static unsigned hash(const char *s) { unsigned h = 2166136261u; while (*s) h = (h ^ (unsigned char)*s++) * 16777619u; return h; }
static void snd(int id) { if (sounds_on) sfx_play(id); }

/* ---------- state ---------- */
static void state_path(const char *name, char *out, size_t n) { snprintf(out, n, "%s/state", root); sgo_mkdirs(out); snprintf(out, n, "%s/state/%s", root, name); }
static void load_recent(void)
{
    char p[400];
    FILE *f;
    memset(recent, 0, sizeof recent);
    state_path("recent", p, sizeof p);
    if (!(f = fopen(p, "r"))) return;
    for (int i = 0; i < 8 && fgets(recent[i], sizeof recent[i], f); ++i) recent[i][strcspn(recent[i], "\n")] = 0;
    fclose(f);
}
static void push_recent(const char *id)
{
    char p[400], old[8][104];
    FILE *f;
    int k = 1;
    memcpy(old, recent, sizeof old);
    snprintf(recent[0], sizeof recent[0], "%s", id);
    for (int i = 0; i < 8 && k < 8; ++i) if (old[i][0] && strcmp(old[i], id)) memcpy(recent[k++], old[i], sizeof recent[0]);
    while (k < 8) recent[k++][0] = 0;
    state_path("recent", p, sizeof p);
    if ((f = fopen(p, "w"))) { for (int i = 0; i < 8; ++i) if (recent[i][0]) fprintf(f, "%s\n", recent[i]); fclose(f); }
}
static void save_config(void)
{
    char p[400];
    FILE *f;
    state_path("config", p, sizeof p);
    if ((f = fopen(p, "w"))) { fprintf(f, "brightness=%d\nrotate=%d\ntouch=%d\nsounds=%d\nsfxvol=%d\nanim=%d\n", brightness, rot_cfg, touch_cfg, sounds_on, sfx_vol, anim_on); fclose(f); }
}
static void load_config(void)
{
    char p[400], line[64];
    FILE *f;
    state_path("config", p, sizeof p);
    if (!(f = fopen(p, "r"))) return;
    while (fgets(line, sizeof line, f)) {
        int v;
        if (sscanf(line, "brightness=%d", &v) == 1) brightness = v;
        if (sscanf(line, "rotate=%d", &v) == 1) rot_cfg = v;
        if (sscanf(line, "touch=%d", &v) == 1) touch_cfg = v;
        if (sscanf(line, "sounds=%d", &v) == 1) sounds_on = v != 0;
        if (sscanf(line, "sfxvol=%d", &v) == 1) sfx_vol = v < 0 ? 0 : v > 100 ? 100 : v;
        if (sscanf(line, "anim=%d", &v) == 1) anim_on = v != 0;
    }
    fclose(f);
}
static void find_backlight(void)
{
    DIR *d = opendir("/sys/class/backlight");
    struct dirent *e;
    bl_path[0] = 0;
    if (!d) return;
    while ((e = readdir(d))) if (e->d_name[0] != '.') { snprintf(bl_path, sizeof bl_path, "/sys/class/backlight/%s", e->d_name); break; }
    closedir(d);
    if (bl_path[0]) { char p[340]; snprintf(p, sizeof p, "%s/max_brightness", bl_path); bright_max = (int)file_long(p, 0); snprintf(p, sizeof p, "%s/brightness", bl_path); if (brightness < 0) brightness = (int)file_long(p, -1); }
}
static void set_backlight(int v)
{
    char p[340], b[16];
    if (!bl_path[0] || bright_max <= 0) return;
    snprintf(p, sizeof p, "%s/brightness", bl_path); snprintf(b, sizeof b, "%d", v);
    write_file(p, b);
}
static void apply_brightness(void)
{
    if (!bl_path[0] || bright_max <= 0) return;
    if (brightness < bright_max / 20) brightness = bright_max / 20;
    if (brightness > bright_max) brightness = bright_max;
    set_backlight(brightness);
}

/* ---------- volume (codec owned by sgo-audiod; the interface sets it from the sliders) ---------- */
static int vol_level = -1, vol_hp;
static void vol_read(void) { char s[32]; if (file_line("/run/sgo/volume", s, sizeof s)) sscanf(s, "%d %d", &vol_level, &vol_hp); }
static void vol_set(int lvl)
{
    static int card = -2;
    char s[32], p[400];
    if (lvl < 0) lvl = 0;
    if (lvl > VOL_STEPS) lvl = VOL_STEPS;
    if (card == -2) card = au_find_card(0, 0);
    if (card >= 0) au_set_volume(card, lvl);
    vol_level = lvl;
    snprintf(s, sizeof s, "%d %d\n", lvl, vol_hp);
    write_file("/run/sgo/volume.tmp", s); rename("/run/sgo/volume.tmp", "/run/sgo/volume");
    state_path("volume", p, sizeof p); snprintf(s, sizeof s, "%d\n", lvl); write_file(p, s);
    osd_t0 = now_ms();
}

/* ---------- apps ---------- */
static int app_index(const char *id) { for (int i = 0; i < n_apps; ++i) if (!strcmp(apps[i].id, id)) return i; return -1; }
static void scan_dir(const char *dir)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d) return;
    while (n_avail < 32 && (e = readdir(d))) {
        Avail *a = &avail[n_avail];
        SgoPkg p;
        char err[160], have[40];
        size_t len = strlen(e->d_name);
        if (len < 5 || strcmp(e->d_name + len - 4, ".sgo")) continue;
        snprintf(a->path, sizeof a->path, "%s/%s", dir, e->d_name);
        if (sgo_pkg_load(a->path, &p, err, sizeof err)) continue;
        if (!(sgo_app_installed(root, p.id, have, sizeof have) && !strcmp(have, p.version))) {
            snprintf(a->id, sizeof a->id, "%s", p.id); snprintf(a->version, sizeof a->version, "%s", p.version);
            snprintf(a->name, sizeof a->name, "%s", p.name); a->bytes = (long)p.raw_len;
            ++n_avail;
        }
        sgo_pkg_free(&p);
    }
    closedir(d);
}
static const char *rt_base = "/sgo/rt";
static int cmp_app_name(const void *a, const void *b) { return strcasecmp(((const SgoApp *)a)->name, ((const SgoApp *)b)->name); }
static int is_rt(const SgoApp *a) { return !strncmp(a->dir, "rt:", 3) || !strncmp(a->dir, "host:", 5); }
static void scan_runtime_apps(void)
{
    DIR *rd;
    struct dirent *r;
    if (getenv("SGO_RT_DIR")) rt_base = getenv("SGO_RT_DIR");
    rd = opendir(rt_base);
    while (rd && (r = readdir(rd))) {
        char dir[400];
        DIR *d;
        struct dirent *e;
        if (r->d_name[0] == '.' || strlen(r->d_name) > 32) continue;
        snprintf(dir, sizeof dir, "%s/%s/usr/share/sgo/apps", rt_base, r->d_name);
        if (!(d = opendir(dir))) continue;
        while (n_apps < 64 && (e = readdir(d))) {
            char p[700], line[600];
            SgoApp *a = &apps[n_apps];
            FILE *f;
            size_t len = strlen(e->d_name);
            if (len < 5 || len > 100 || strcmp(e->d_name + len - 4, ".app")) continue;
            snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
            if (!(f = fopen(p, "r"))) continue;
            memset(a, 0, sizeof *a);
            snprintf(a->id, sizeof a->id, "%.*s", (int)(len - 4), e->d_name);
            snprintf(a->dir, sizeof a->dir, "rt:%s", r->d_name);
            snprintf(a->perms, sizeof a->perms, "runtime %s", r->d_name);
            while (fgets(line, sizeof line, f)) {
                line[strcspn(line, "\r\n")] = 0;
                if (!strncmp(line, "name=", 5)) snprintf(a->name, sizeof a->name, "%s", line + 5);
                else if (!strncmp(line, "version=", 8)) snprintf(a->version, sizeof a->version, "%s", line + 8);
                else if (!strncmp(line, "exec=", 5)) snprintf(a->entry, sizeof a->entry, "%s", line + 5);
            }
            fclose(f);
            if (a->name[0] && a->entry[0]) ++n_apps;
        }
        closedir(d);
    }
    if (rd) closedir(rd);
}

/* ---------- Android ---------- */
static int android_installed(void) { return exists("/sgo/sd/rhos/android/system.img") || getenv("SGO_FAKE_ANDROID"); }
static void droid_label(const char *pkg, char *out, size_t n)
{
    const char *last = strrchr(pkg, '.');
    snprintf(out, n, "%s", last ? last + 1 : pkg);
    if (out[0] >= 'a' && out[0] <= 'z') out[0] -= 32;
}
static int play_cert_pending(void);
/* ---------- Loja: the RhOS store. Backend play-cli (Linux runtime) talks to Google Play with the account signed in
   once in the container; downloaded apps are installed silently by "sgo-android --install" (sgo_store_queue.h).
   The user never sees Android's own screens, only the app itself when it opens. ---------- */
static StoreApp sres[40];
static int n_sres;
static char store_dir[400], store_query[72], store_state[24], store_email[96];
static pid_t store_job;
static int store_job_kind;               /* 1 search, 2 download, 3 account status */
static char store_job_pkg[128];
static long store_status_t;
static void store_path(const char *name, char *out, size_t n) { snprintf(out, n, "%s/%s", store_dir, name); }
static int store_has(const char *dir, const char *pkg) { char p[600], n[200]; snprintf(n, sizeof n, "%s/%s", dir, pkg); store_path(n, p, sizeof p); return exists(p); }
static int droid_installed(const char *pkg)
{
    char p[400], line[300];
    FILE *f;
    int found = 0;
    snprintf(p, sizeof p, "%s/android/apps.tsv", root);
    if (!(f = fopen(p, "r"))) return 0;
    while (!found && fgets(line, sizeof line, f)) { line[strcspn(line, "\t\r\n")] = 0; found = !strcmp(line, pkg); }
    fclose(f);
    return found && !store_has("remove", pkg);
}
static int store_meta(const char *pkg, char *title, size_t tn, char *dev, size_t dn)     /* name saved at download */
{
    char p[600], n[200], line[400], *a, *b;
    snprintf(n, sizeof n, "meta/%s.tsv", pkg); store_path(n, p, sizeof p);
    if (!file_line(p, line, sizeof line) || !(a = strchr(line, '\t'))) return 0;
    *a++ = 0;
    if ((b = strchr(a, '\t'))) *b++ = 0;
    snprintf(title, tn, "%s", a);
    if (dev) snprintf(dev, dn, "%s", b ? b : "");
    return title[0] != 0;
}
static void store_read_state(void)
{
    char p[600], line[200], *t;
    store_path("state", p, sizeof p);
    store_state[0] = store_email[0] = 0;
    if (!file_line(p, line, sizeof line)) return;
    if ((t = strchr(line, '\t'))) { *t++ = 0; snprintf(store_email, sizeof store_email, "%s", t); }
    snprintf(store_state, sizeof store_state, "%s", line);
}
static void scan_store_results(void)
{
    char p[600], line[1200];
    FILE *f;
    n_sres = 0;
    store_path("search.tsv", p, sizeof p);
    if (!(f = fopen(p, "r"))) return;
    while (n_sres < 40 && fgets(line, sizeof line, f)) {
        char *s = line, *fld[10] = { 0 };
        StoreApp *a = &sres[n_sres];
        line[strcspn(line, "\r\n")] = 0;
        for (int i = 0; i < 10 && s; ++i) { fld[i] = s; s = strchr(s, '\t'); if (s) *s++ = 0; }
        if (!fld[0] || !fld[1] || !fld[0][0]) continue;
        snprintf(a->pkg, sizeof a->pkg, "%s", fld[0]); snprintf(a->title, sizeof a->title, "%s", fld[1]);
        snprintf(a->dev, sizeof a->dev, "%s", fld[2] ? fld[2] : ""); snprintf(a->price, sizeof a->price, "%s", fld[5] ? fld[5] : "");
        snprintf(a->ver, sizeof a->ver, "%s", fld[6] ? fld[6] : ""); a->size = fld[7] ? atol(fld[7]) : 0;
        snprintf(a->rating, sizeof a->rating, "%s", fld[8] ? fld[8] : ""); snprintf(a->dl, sizeof a->dl, "%s", fld[9] ? fld[9] : "");
        ++n_sres;
    }
    fclose(f);
}
static void droid_add(const char *pkg, const char *label, int res)
{
    if (n_droid >= 64) return;
    snprintf(droid[n_droid].pkg, sizeof droid[0].pkg, "%s", pkg);
    snprintf(droid[n_droid].label, sizeof droid[0].label, "%s", label);
    droid[n_droid++].res = res;
}
static int store_need_login(void) { return !store_state[0] || !strcmp(store_state, "sem-conta") || !strcmp(store_state, "sem-id"); }
static void scan_android(void)
{
    char p[400], line[300], title[96];
    FILE *f;
    n_droid = 0;
    if (!android_installed()) return;
    store_read_state();
    droid_add("!search", "Buscar apps", -1);
    if (store_need_login()) droid_add("!login", "Entrar com Google", -1);
    if (play_cert_pending()) droid_add("!cert", "Liberar a conta", -1);
    if (store_query[0]) {         /* search results */
        for (int i = 0; i < n_sres; ++i) droid_add(sres[i].pkg, sres[i].title, i);
        return;
    }
    /* your apps: installed ones (each opens on its own, native mode), then downloads waiting to be installed */
    snprintf(p, sizeof p, "%s/android/apps.tsv", root);
    if ((f = fopen(p, "r"))) {
        while (fgets(line, sizeof line, f)) {
            char *tab, lab[96];
            line[strcspn(line, "\r\n")] = 0;
            if (!line[0] || !strcmp(line, "com.android.vending") || !strncmp(line, "com.aurora.store", 16) || store_has("remove", line)) continue;
            tab = strchr(line, '\t');
            if (tab) *tab = 0;
            if (store_meta(line, title, sizeof title, 0, 0)) snprintf(lab, sizeof lab, "%s", title);
            else if (tab && tab[1]) snprintf(lab, sizeof lab, "%s", tab + 1);
            else droid_label(line, lab, sizeof lab);
            droid_add(line, lab, -1);
        }
        fclose(f);
    }
    {
        DIR *d;
        struct dirent *e;
        store_path("pending", p, sizeof p);
        if ((d = opendir(p))) {
            while ((e = readdir(d))) {
                char lab[96];
                if (e->d_name[0] == '.' || droid_installed(e->d_name)) continue;
                if (store_meta(e->d_name, title, sizeof title, 0, 0)) snprintf(lab, sizeof lab, "%s", title); else droid_label(e->d_name, lab, sizeof lab);
                droid_add(e->d_name, lab, -1);
            }
            closedir(d);
        }
    }
}
/* the Loja modal: app of the search results or of your apps */
static void store_item(int i, char *pkg, size_t pn, char *title, size_t tn, char *dev, size_t dn)
{
    snprintf(pkg, pn, "%s", droid[i].pkg);
    snprintf(title, tn, "%s", droid[i].label);
    dev[0] = 0;
    if (droid[i].res >= 0) snprintf(dev, dn, "%s", sres[droid[i].res].dev);
    else store_meta(droid[i].pkg, title, tn, dev, dn);
}
/* what play-cli (in the runtime, read-only /sgo-run/rhos-play) needs: the container's account database, its GSF ID
   and build properties. Copied to RAM (/run/sgo/rhos-play, 0700) at start and after Android runs. */
static void store_prepare(void)
{
    const char *dst = getenv("SGO_STORE_SRC") ? getenv("SGO_STORE_SRC") : "/run/sgo/rhos-play";
    static const char *sfx[] = { "", "-wal", "-shm" };
    char s[460], d[460];
    if (!android_installed()) return;
    snprintf(s, sizeof s, "%s/android/data/system_ce/0/accounts_ce.db", root);
    if (!exists(s)) return;
    mkdir(dst, 0700);
    for (int i = 0; i < 3; ++i) {
        snprintf(s, sizeof s, "%s/android/data/system_ce/0/accounts_ce.db%s", root, sfx[i]);
        snprintf(d, sizeof d, "%s/accounts.db%s", dst, sfx[i]);
        if (sgo_copy_file(s, d, 0600)) unlink(d);
    }
    snprintf(s, sizeof s, "%s/android/gsf_id", root); snprintf(d, sizeof d, "%s/gsf_id", dst); sgo_copy_file(s, d, 0600);
    snprintf(s, sizeof s, "%s/android/build.prop", root); snprintf(d, sizeof d, "%s/build.prop", dst); sgo_copy_file(s, d, 0600);
}
static int gsf_id(char *out, size_t n) { char p[400]; snprintf(p, sizeof p, "%s/android/gsf_id", root); return file_line(p, out, n); }
static int play_cert_pending(void) { char p[400], id[40]; snprintf(p, sizeof p, "%s/android/certified", root); return gsf_id(id, sizeof id) && !exists(p); }

/* ---------- Steam (backend runs inside the Linux runtime: /usr/lib/sgo/steam-cli) ---------- */
static char steam_dir[400];
static pid_t steam_job;
static int steam_job_kind;      /* 1 login, 2 library, 3 install, 4 uninstall */
static unsigned steam_job_app;  /* game of the install job */
static char steam_filter[72];   /* 2.6: Steam tab search (by name) */
static int vis[3000], n_vis;    /* games shown: indexes into games[] matching the search */
static void steam_path(const char *name, char *out, size_t n) { snprintf(out, n, "%s/%s", steam_dir, name); }
static int has_ci(const char *hay, const char *needle)       /* case-insensitive (ASCII) substring */
{
    size_t n = strlen(needle);
    if (!n) return 1;
    for (; *hay; ++hay) {
        size_t k = 0;
        while (k < n && hay[k] && tolower((unsigned char)hay[k]) == tolower((unsigned char)needle[k])) ++k;
        if (k == n) return 1;
    }
    return 0;
}
static void steam_filter_apply(void)
{
    n_vis = 0;
    for (int i = 0; i < n_games; ++i) if (has_ci(games[i].name, steam_filter)) vis[n_vis++] = i;
}
static int steam_runtime(void) { char p[300]; snprintf(p, sizeof p, "%s/linux/usr/lib/sgo/steam-cli", rt_base); return exists(p); }
static int steam_account(char *out, size_t n) { char p[460]; steam_path("account", p, sizeof p); return file_line(p, out, n); }
static void scan_covers(void);
static void scan_games(void)
{
    char p[460], line[700];
    FILE *f;
    n_games = 0;
    steam_path("library.tsv", p, sizeof p);
    if (!(f = fopen(p, "r"))) return;
    while (n_games < (int)(sizeof games / sizeof games[0]) && fgets(line, sizeof line, f)) {
        Game *g = &games[n_games];
        char *s = line, *fld[9] = { 0 };
        line[strcspn(line, "\r\n")] = 0;
        for (int i = 0; i < 9 && s; ++i) { fld[i] = s; s = strchr(s, '\t'); if (s) *s++ = 0; }
        if (!fld[0] || !fld[1]) continue;
        g->appid = (unsigned)strtoul(fld[0], 0, 10);
        snprintf(g->name, sizeof g->name, "%s", fld[1]);
        snprintf(g->oslist, sizeof g->oslist, "%s", fld[2] ? fld[2] : "");
        snprintf(g->win, sizeof g->win, "%s", fld[3] ? fld[3] : "");
        snprintf(g->lin, sizeof g->lin, "%s", fld[4] ? fld[4] : "");
        snprintf(g->dev, sizeof g->dev, "%s", fld[5] ? fld[5] : "");
        snprintf(g->year, sizeof g->year, "%s", fld[6] ? fld[6] : "");
        snprintf(g->ctrl, sizeof g->ctrl, "%s", fld[7] ? fld[7] : "");
        snprintf(g->review, sizeof g->review, "%s", fld[8] ? fld[8] : "");
        if (g->appid) ++n_games;
    }
    fclose(f);
    steam_filter_apply();
    scan_covers();
}
/* official Steam client (runtime /usr/lib/sgo/steam-client): installed, logged in, per-game state from its manifest */
static int sc_installed(void) { return !access("/sgo/rt/linux/usr/lib/steam/bin_steam.sh", F_OK) || getenv("SGO_FAKE_STEAMCLIENT"); }
static int sc_logged(void) { char p[460]; snprintf(p, sizeof p, "%s/home/linux/.local/share/Steam/config/loginusers.vdf", root); return sc_installed() && exists(p); }
static int sc_game_state(unsigned appid)     /* -1 not in Steam's library, 0..99 downloading, 100 installed */
{
    char p[480], line[200];
    FILE *f;
    long d = -1, t = -1, st = -1;
    snprintf(p, sizeof p, "%s/home/linux/.local/share/Steam/steamapps/appmanifest_%u.acf", root, appid);
    if (!(f = fopen(p, "r"))) return -1;
    while (fgets(line, sizeof line, f)) {
        char *q;
        if ((q = strstr(line, "\"StateFlags\""))) st = strtol(strchr(q + 12, '"') + 1, 0, 10);
        if ((q = strstr(line, "\"BytesDownloaded\""))) d = strtol(strchr(q + 17, '"') + 1, 0, 10);
        if ((q = strstr(line, "\"BytesToDownload\""))) t = strtol(strchr(q + 17, '"') + 1, 0, 10);
    }
    fclose(f);
    if (st == 4) return 100;
    return t > 0 && d >= 0 ? (int)(d * 100 / t) : 0;
}
static int game_installed(unsigned appid) { char p[460], n[32]; snprintf(n, sizeof n, "installed/%u", appid); steam_path(n, p, sizeof p); return exists(p) || sc_game_state(appid) == 100; }
static int game_progress(unsigned appid) { char p[460], n[32]; snprintf(n, sizeof n, "progress/%u", appid); steam_path(n, p, sizeof p); return (int)file_long(p, -1); }
/* download state (steam-cli status/<appid>): "baixando", "pausado", "erro: <motivo>"; empty = none */
static int game_status(unsigned appid, char *out, size_t n) { char p[460], k[40]; snprintf(k, sizeof k, "status/%u", appid); steam_path(k, p, sizeof p); return file_line(p, out, n); }
static void game_set_status(unsigned appid, const char *s)
{
    char p[460], k[40];
    steam_path("status", p, sizeof p); sgo_mkdirs(p);
    snprintf(k, sizeof k, "status/%u", appid); steam_path(k, p, sizeof p);
    write_file(p, s);
}
static int game_downloading(unsigned appid);
static pid_t bg_job(const char *cmd)
{
    pid_t pid = fork();
    if (pid == 0) {
        char *argv[] = { "/sgo/bin/sgo-rt", "linux", "/bin/sh", "-c", (char *)cmd, 0 };
        setsid(); setenv("SGO_BG", "1", 1);
        if (nice(10) < 0) {}       /* Steam library / downloads / covers: never slow the interface down */
        { int fd = open("/dev/null", O_RDWR); if (fd >= 0) { dup2(fd, 0); dup2(fd, 1); dup2(fd, 2); } }
        if (getenv("SGO_RT_LAUNCHER")) argv[0] = getenv("SGO_RT_LAUNCHER");
        execv(argv[0], argv);
        _exit(127);
    }
    return pid < 0 ? 0 : pid;
}
static void steam_start(int kind, const char *args)
{
    char cmd[300];
    if (steam_job > 0) { set_toast("Aguarde a tarefa da Steam em andamento"); return; }
    snprintf(cmd, sizeof cmd, "/usr/lib/sgo/steam-cli %s", args);
    if (!(steam_job = bg_job(cmd))) { set_toast("Não foi possível iniciar a tarefa da Steam"); snd(SFX_ERROR); return; }
    steam_job_kind = kind;
    steam_job_app = kind == 3 ? (unsigned)strtoul(args + strcspn(args, "0123456789"), 0, 10) : 0;
}
static int game_downloading(unsigned appid) { return steam_job > 0 && steam_job_kind == 3 && steam_job_app == appid; }
static const char *game_os(const Game *g)
{
    static char os[16];
    char p[460], k[40];
    snprintf(k, sizeof k, "status/%u.os", g->appid); steam_path(k, p, sizeof p);
    if (file_line(p, os, sizeof os) && (!strcmp(os, "linux") || !strcmp(os, "windows"))) return os;
    return g->lin[0] ? "linux" : "windows";
}
static void game_install(const Game *g)
{
    char a[64];
    snprintf(a, sizeof a, "install %u %s", g->appid, game_os(g));
    steam_start(3, a);
}
/* Pausar: the download job (its whole process group: steam-cli, DepotDownloader) stops; files stay on the card,
   Retomar continues from them. The bar keeps showing the percentage reached. */
static void game_pause(void)
{
    int st;
    if (!(steam_job > 0 && steam_job_kind == 3)) return;
    game_set_status(steam_job_app, "pausado\n");
    kill(-steam_job, SIGTERM); kill(steam_job, SIGTERM);
    for (int i = 0; i < 30; ++i) { if (waitpid(steam_job, &st, WNOHANG) == steam_job) { steam_job = 0; break; } usleep(100000); }
    if (steam_job > 0) { kill(-steam_job, SIGKILL); kill(steam_job, SIGKILL); while (waitpid(steam_job, &st, 0) < 0 && errno == EINTR) {} steam_job = 0; }
    set_toast("Download pausado. Toque em Retomar para continuar.");
}
/* game page details (steam-cli details -> details/<appid>.tsv: description, genres, date, publishers, metacritic,
   required disk MB), fetched in the background the first time a page opens */
static pid_t detail_job;
static unsigned detail_app, det_app;
static char det[6][640];
static int load_details(unsigned appid)
{
    char p[460], k[40], line[2600], *s;
    int i = 0;
    memset(det, 0, sizeof det); det_app = appid;
    snprintf(k, sizeof k, "details/%u.tsv", appid); steam_path(k, p, sizeof p);
    { FILE *f = fopen(p, "r"); if (!f) return 0; if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    line[strcspn(line, "\r\n")] = 0;
    for (s = line; s && i < 6; ++i) { char *t = strchr(s, '\t'); if (t) *t++ = 0; snprintf(det[i], sizeof det[i], "%s", s); s = t; }
    return 1;
}
static void details_want(unsigned appid)
{
    char cmd[80];
    if (load_details(appid) || detail_job > 0) return;
    snprintf(cmd, sizeof cmd, "/usr/lib/sgo/steam-cli details %u", appid);
    if ((detail_job = bg_job(cmd))) detail_app = appid;
}
static void details_reap(void)
{
    int st;
    if (detail_job > 0 && waitpid(detail_job, &st, WNOHANG) == detail_job) { detail_job = 0; if (det_app == detail_app) load_details(detail_app); }
}
/* a download cut by a shutdown (status still "baixando", no job running) continues by itself when there is internet */
static long auto_resume_t;
static void steam_auto_resume(int online)
{
    char s[120];
    if (steam_job > 0 || !online || now_ms() - auto_resume_t < 20000) return;
    auto_resume_t = now_ms();
    for (int i = 0; i < n_games; ++i)
        if (game_status(games[i].appid, s, sizeof s) && !strcmp(s, "baixando") && !game_installed(games[i].appid)) {
            game_install(&games[i]);
            if (steam_job > 0) set_toast("Continuando o download de %s", games[i].name);
            return;
        }
}
static void steam_reap(void)
{
    int st;
    if (steam_job > 0 && waitpid(steam_job, &st, WNOHANG) == steam_job) {
        int ok = WIFEXITED(st) && !WEXITSTATUS(st);
        if (steam_job_kind == 1) {
            char stt[64], sp[460];
            steam_path("state", sp, sizeof sp);
            if (!file_line(sp, stt, sizeof stt)) stt[0] = 0;
            if (ok) set_toast("Conta Steam conectada");
            else if (!strcmp(stt, "sem-internet") || (WIFEXITED(st) && WEXITSTATUS(st) == 3)) set_toast("Sem internet: conecte o Wi-Fi em Configurações e tente de novo");
            else set_toast("Não foi possível falar com a Steam agora. Tente de novo em instantes.");
        }
        if (steam_job_kind == 2) { scan_games(); set_toast(ok ? "Biblioteca Steam: %d jogos" : "Falha ao ler a biblioteca Steam", n_games); }
        if (steam_job_kind == 3) {
            char s[160], name[120] = "";
            for (int i = 0; i < n_games; ++i) if (games[i].appid == steam_job_app) { snprintf(name, sizeof name, "%s", games[i].name); break; }
            if (!game_status(steam_job_app, s, sizeof s)) s[0] = 0;
            if (ok) set_toast("%s: download concluído, pronto para jogar", name[0] ? name : "Jogo");
            else if (!strcmp(s, "pausado")) { ok = 1; set_toast("Download pausado"); }
            else {
                /* steam-cli always leaves a reason; a job killed from outside (memory, crash) gets one here,
                   so it is not resumed in a loop */
                if (!strncmp(s, "baixando", 8) || !s[0]) { game_set_status(steam_job_app, "erro: o download foi interrompido; toque em Retomar\n"); snprintf(s, sizeof s, "erro: o download foi interrompido"); }
                set_toast("%s parou: %s", name[0] ? name : "Download", !strncmp(s, "erro: ", 6) ? s + 6 : s);
            }
        }
        if (steam_job_kind == 4) set_toast(ok ? "Jogo removido do cartão" : "Não foi possível remover o jogo");
        if (!ok) snd(SFX_ERROR);
        steam_job = 0;
        if (steam_job_kind == 1 && ok) steam_start(2, "library");
    }
}

/* ---------- Loja jobs: play-cli search / download / status in the runtime ---------- */
static void store_start(int kind, const char *args, const char *pkg)
{
    char cmd[300];
    if (store_job > 0) { set_toast("Aguarde: a Loja ainda está trabalhando"); return; }
    snprintf(cmd, sizeof cmd, "/usr/lib/sgo/play-cli %s", args);
    if (!(store_job = bg_job(cmd))) { set_toast("Não foi possível iniciar a Loja"); snd(SFX_ERROR); return; }
    store_job_kind = kind;
    snprintf(store_job_pkg, sizeof store_job_pkg, "%s", pkg ? pkg : "");
}
static void store_search(const char *q)
{
    char qq[200], a[220];
    if (!q[0]) return;
    snprintf(store_query, sizeof store_query, "%s", q);
    sh_quote(q, qq, sizeof qq);
    snprintf(a, sizeof a, "search %s", qq);
    n_sres = 0; sel[P_ANDROID] = 0;
    store_start(1, a, 0);
    scan_android();
}
static void store_check_account(int force)
{
    char p[460];
    snprintf(p, sizeof p, "%s/android/data/system_ce/0/accounts_ce.db", root);
    if (store_job > 0 || !android_installed() || (!exists(p) && !getenv("SGO_STORE_SRC"))) return;
    if (!force && (!strcmp(store_state, "ok") || now_ms() - store_status_t < 30000)) return;
    store_status_t = now_ms();
    store_start(3, "status", 0);
}
static int store_progress(const char *pkg) { char p[600], n[200]; snprintf(n, sizeof n, "progress/%s", pkg); store_path(n, p, sizeof p); return (int)file_long(p, -1); }
static int store_downloading(const char *pkg) { return store_job > 0 && store_job_kind == 2 && !strcmp(store_job_pkg, pkg); }
static void store_install_run(const char *pkg, const char *title);
static void store_last_error(char *out, size_t n) { char p[600]; store_path("last_error", p, sizeof p); if (!file_line(p, out, n)) snprintf(out, n, "erro desconhecido (rhos/logs)"); }
static void store_reap(void)
{
    int st;
    if (store_job > 0 && waitpid(store_job, &st, WNOHANG) == store_job) {
        int ok = WIFEXITED(st) && !WEXITSTATUS(st), kind = store_job_kind;
        char err[200], pkg[128], title[96];
        store_job = 0;
        snprintf(pkg, sizeof pkg, "%s", store_job_pkg);
        store_read_state();
        if (kind == 1) {
            scan_store_results();
            if (!ok) { store_last_error(err, sizeof err); set_toast("Busca: %s", err); snd(SFX_ERROR); }
            else if (!n_sres) set_toast("Nada encontrado para \"%s\"", store_query);
        }
        if (kind == 2) {
            if (!store_meta(pkg, title, sizeof title, 0, 0)) snprintf(title, sizeof title, "%s", pkg);
            if (!ok) { store_last_error(err, sizeof err); set_toast("%s: %s", title, err); snd(SFX_ERROR); }
            else if (page == P_ANDROID && !modal) store_install_run(pkg, title);       /* still on the Loja: install now */
            else set_toast("%s baixado: toque nele na Loja para instalar", title);
        }
        if (kind == 3 && ok) set_toast("Conta Google pronta: a Loja está liberada");
        scan_android();
    }
}

/* ---------- component updates (backend: /usr/lib/sgo/rhos-update inside the Linux runtime) ---------- */
typedef struct { char comp[24], cur[64], latest[64], state[16]; } Upd;
static Upd upd[8];
static int n_upd, upd_row;
static pid_t upd_job;
static void upd_path(const char *name, char *out, size_t n) { snprintf(out, n, "%s/home/linux/.rhos-update/%s", root, name); }
static void upd_state(char *out, size_t n)
{
    char p[460], s[120];
    upd_path("state", p, sizeof p);
    if (upd_job > 0) { if (file_line(p, s, sizeof s)) snprintf(out, n, "Em andamento: %s", s); else snprintf(out, n, "Em andamento..."); return; }
    if (!file_line(p, s, sizeof s)) { snprintf(out, n, "Proton ARM, Proton x86 e Wine · nunca verificado"); return; }
    if (!strncmp(s, "ok ", 3) && s[3] >= '0' && s[3] <= '9') { int av = 0; for (int i = 0; i < n_upd; ++i) av += !strcmp(upd[i].state, "disponivel"); if (av) snprintf(out, n, "%d atualização(ões) disponível(is)", av); else snprintf(out, n, "Tudo atualizado"); return; }
    snprintf(out, n, "%s", s);
}
static void scan_upd(void)
{
    char p[460], line[700];
    FILE *f;
    n_upd = 0;
    upd_path("available.tsv", p, sizeof p);
    if (!(f = fopen(p, "r"))) return;
    while (n_upd < 8 && fgets(line, sizeof line, f)) {
        char *fld[4] = { 0 }, *s = line;
        line[strcspn(line, "\r\n")] = 0;
        for (int i = 0; i < 4 && s; ++i) { fld[i] = s; s = strchr(s, '\t'); if (s) *s++ = 0; }
        if (!fld[3]) continue;
        snprintf(upd[n_upd].comp, sizeof upd[0].comp, "%s", fld[0]); snprintf(upd[n_upd].cur, sizeof upd[0].cur, "%s", fld[1]);
        snprintf(upd[n_upd].latest, sizeof upd[0].latest, "%s", fld[2]); snprintf(upd[n_upd].state, sizeof upd[0].state, "%s", fld[3]);
        ++n_upd;
    }
    fclose(f);
}
static void upd_start(const char *args)
{
    char cmd[200];
    if (upd_job > 0) { set_toast("Aguarde a atualização em andamento"); return; }
    snprintf(cmd, sizeof cmd, "/usr/lib/sgo/rhos-update %s", args);
    upd_job = bg_job(cmd);
}
static void upd_reap(void)
{
    int st;
    if (upd_job > 0 && waitpid(upd_job, &st, WNOHANG) == upd_job) {
        char s[120];
        upd_job = 0; scan_upd(); upd_state(s, sizeof s); set_toast("%s", s);
    }
}
static const char *comp_name(const char *c) { return !strcmp(c, "proton-arm") ? "Proton ARM (GE)" : !strcmp(c, "proton-x86") ? "Proton x86 (GE, Box64)" : !strcmp(c, "wine") ? "Wine staging" : c; }

/* ---------- Wi-Fi and Bluetooth (services in the Linux runtime talk through files) ---------- */
static Net nets[24];
static int n_nets;
static char net_state[24] = "-", net_ssid[96], net_ip[48];
static int net_dbm;
static BtDev bts[24];
static int n_bts;
static char bt_state[24] = "-", bt_conn[96];
static void net_path(const char *name, char *out, size_t n) { snprintf(out, n, "%s/home/linux/.rhos-net/%s", root, name); }
static void bt_path(const char *name, char *out, size_t n) { snprintf(out, n, "%s/home/linux/.rhos-bt/%s", root, name); }
static int bars(int dbm) { return dbm == 0 ? 0 : dbm > -56 ? 4 : dbm > -67 ? 3 : dbm > -76 ? 2 : 1; }
static void scan_net(void)
{
    char p[460], line[300], saved[2048] = "";
    FILE *f;
    net_path("status", p, sizeof p);
    snprintf(net_state, sizeof net_state, "-"); net_ssid[0] = net_ip[0] = 0; net_dbm = 0;
    if ((f = fopen(p, "r"))) {
        if (fgets(line, sizeof line, f)) {
            char *fld[4] = { 0 }, *s = line;
            line[strcspn(line, "\r\n")] = 0;
            for (int i = 0; i < 4 && s; ++i) { fld[i] = s; s = strchr(s, '\t'); if (s) *s++ = 0; }
            if (fld[0]) snprintf(net_state, sizeof net_state, "%s", fld[0]);
            if (fld[1]) snprintf(net_ssid, sizeof net_ssid, "%s", fld[1]);
            if (fld[2]) snprintf(net_ip, sizeof net_ip, "%s", fld[2]);
            if (fld[3]) net_dbm = atoi(fld[3]);
        }
        fclose(f);
    }
    net_path("saved.tsv", p, sizeof p);
    if ((f = fopen(p, "r"))) { size_t n = fread(saved + 1, 1, sizeof saved - 3, f); saved[0] = '\n'; saved[n + 1] = '\n'; saved[n + 2] = 0; fclose(f); }
    n_nets = 0;
    net_path("scan.tsv", p, sizeof p);
    if ((f = fopen(p, "r"))) {
        while (n_nets < 24 && fgets(line, sizeof line, f)) {
            char *a = line, *b, *c, key[110];
            line[strcspn(line, "\r\n")] = 0;
            if (!(b = strchr(a, '\t')) || !(c = strchr(b + 1, '\t'))) continue;
            *b++ = 0; *c++ = 0;
            nets[n_nets].dbm = atoi(a); nets[n_nets].secure = atoi(b) != 0;
            snprintf(nets[n_nets].ssid, sizeof nets[0].ssid, "%s", c);
            snprintf(key, sizeof key, "\n%s\n", c);
            nets[n_nets].saved = strstr(saved, key) != 0;
            if (c[0]) ++n_nets;
        }
        fclose(f);
    }
}
static void scan_bt(void)
{
    char p[460], line[300];
    FILE *f;
    bt_path("status", p, sizeof p);
    snprintf(bt_state, sizeof bt_state, exists("/run/sgo/bt-off") ? "desligado" : "-"); bt_conn[0] = 0;
    if ((f = fopen(p, "r"))) {
        if (fgets(line, sizeof line, f)) { char *t; line[strcspn(line, "\r\n")] = 0; t = strchr(line, '\t'); if (t) { *t = 0; snprintf(bt_conn, sizeof bt_conn, "%s", t + 1); } snprintf(bt_state, sizeof bt_state, "%s", line); }
        fclose(f);
    }
    n_bts = 0;
    bt_path("devices.tsv", p, sizeof p);
    if ((f = fopen(p, "r"))) {
        while (n_bts < 24 && fgets(line, sizeof line, f)) {
            char *fld[5] = { 0 }, *s = line;
            line[strcspn(line, "\r\n")] = 0;
            for (int i = 0; i < 5 && s; ++i) { fld[i] = s; s = strchr(s, '\t'); if (s) *s++ = 0; }
            if (!fld[4]) continue;
            BtDev *d = &bts[n_bts++];
            snprintf(d->addr, sizeof d->addr, "%s", fld[0]); snprintf(d->name, sizeof d->name, "%s", fld[1]);
            d->paired = atoi(fld[2]); d->connected = atoi(fld[3]); snprintf(d->kind, sizeof d->kind, "%s", fld[4]);
        }
        fclose(f);
    }
}
static int wifi_on(void) { char p[460]; net_path("off", p, sizeof p); return !exists(p); }
static int bt_on(void) { return !exists("/run/sgo/bt-off"); }
static void wifi_toggle(void)
{
    char p[460];
    net_path("off", p, sizeof p);
    if (wifi_on()) { char d[460]; net_path("", d, sizeof d); sgo_mkdirs(d); write_file(p, ""); snd(SFX_TOGGLE_OFF); set_toast("Wi-Fi desligado"); }
    else { unlink(p); snd(SFX_TOGGLE_ON); set_toast("Wi-Fi ligado"); }
}
static void bt_toggle(void)
{
    if (bt_on()) { write_file("/run/sgo/bt-off", ""); snd(SFX_TOGGLE_OFF); set_toast("Bluetooth desligado"); }
    else { unlink("/run/sgo/bt-off"); snd(SFX_TOGGLE_ON); set_toast("Bluetooth ligado"); }
}
static void net_cmd(const char *file, const char *l1, const char *l2)
{
    char p[460], d[460], tmp[470];
    FILE *f;
    net_path("", d, sizeof d); sgo_mkdirs(d);
    net_path(file, p, sizeof p); snprintf(tmp, sizeof tmp, "%s.tmp", p);
    if (!(f = fopen(tmp, "w"))) return;
    fprintf(f, "%s\n%s\n", l1 ? l1 : "", l2 ? l2 : "");
    fclose(f); chmod(tmp, 0600); rename(tmp, p);
}
static void bt_cmd(const char *file, const char *addr)
{
    char p[460], d[460];
    bt_path("", d, sizeof d); sgo_mkdirs(d);
    bt_path(file, p, sizeof p);
    write_file(p, addr ? addr : "");
}

static void refresh(void)
{
    const char *extra = getenv("SGO_PKG_DIR");
    scan_upd();
    n_apps = sgo_app_list(root, apps, 64);
    { int first = n_apps; scan_runtime_apps(); qsort(apps + first, n_apps - first, sizeof apps[0], cmp_app_name); }
    n_avail = 0;
    scan_dir("/sgo/preload");
    scan_dir("/sgo/sd/rhos/packages");
    if (extra) scan_dir(extra);
    scan_android();
    scan_games();
    scan_net(); scan_bt();
}

/* ==================== drawing ==================== */
static void hit(int x, int y, int w, int h, int act, int arg) { if (n_hits < 160) hits[n_hits++] = (Hit){ x, y, w, h, act, arg }; }

/* background: near-black with a faint turquoise aurora at the top-left and a cooler glow at the bottom-right (cached) */
static uint32_t *bg_cache;
static void draw_bg(void)
{
    if (!bg_cache) {
        bg_cache = malloc((size_t)LW * LH * 4);
        if (!bg_cache) { g_clear(C_BG); return; }
        for (int y = 0; y < LH; ++y)
            for (int x = 0; x < LW; ++x) {
                float dx = (x - 220.0f) / 900.0f, dy = (y + 120.0f) / 620.0f, a = 1.0f - (dx * dx + dy * dy);
                float ex = (x - 1180.0f) / 760.0f, ey = (y - 760.0f) / 520.0f, b = 1.0f - (ex * ex + ey * ey);
                int r = 4, g = 7, bl = 8;
                if (a > 0) { r += (int)(a * a * 4); g += (int)(a * a * 30); bl += (int)(a * a * 30); }
                if (b > 0) { r += (int)(b * b * 3); g += (int)(b * b * 10); bl += (int)(b * b * 22); }
                /* ordered dither: no banding on the OLED */
                int d = ((x & 3) * 4 + (y & 3)) % 3 == 0;
                bg_cache[y * LW + x] = 0xFF000000u | (uint32_t)(r + d) << 16 | (uint32_t)(g + d) << 8 | (uint32_t)(bl + d);
            }
    }
    memcpy(g_px, bg_cache, (size_t)LW * LH * 4);
}

/* ---- line icons (even stroke, anti-aliased) ---- */
static void icon(int kind, float cx, float cy, float s, uint32_t c, int a)
{
    float w = s / 11.0f < 1.6f ? 1.6f : s / 11.0f, h = s / 2;
    switch (kind) {
    case IC_HOME:
        g_line_aa(cx - h, cy - h * 0.05f, cx, cy - h * 0.85f, w, c, a); g_line_aa(cx, cy - h * 0.85f, cx + h, cy - h * 0.05f, w, c, a);
        g_line_aa(cx - h * 0.72f, cy - h * 0.25f, cx - h * 0.72f, cy + h * 0.8f, w, c, a); g_line_aa(cx + h * 0.72f, cy - h * 0.25f, cx + h * 0.72f, cy + h * 0.8f, w, c, a);
        g_line_aa(cx - h * 0.72f, cy + h * 0.8f, cx + h * 0.72f, cy + h * 0.8f, w, c, a); g_line_aa(cx - h * 0.18f, cy + h * 0.8f, cx - h * 0.18f, cy + h * 0.28f, w, c, a);
        g_line_aa(cx + h * 0.18f, cy + h * 0.8f, cx + h * 0.18f, cy + h * 0.28f, w, c, a); g_line_aa(cx - h * 0.18f, cy + h * 0.28f, cx + h * 0.18f, cy + h * 0.28f, w, c, a);
        break;
    case IC_GRID:
        for (int i = 0; i < 4; ++i) { float ox = (i % 2 ? 0.12f : -0.88f) * h, oy = (i / 2 ? 0.12f : -0.88f) * h; g_rrect_border_aa((int)(cx + ox), (int)(cy + oy), (int)(h * 0.76f), (int)(h * 0.76f), (int)(h * 0.22f), (int)w, c, a); }
        break;
    case IC_ANDROID:
        g_ring_aa(cx, cy + h * 0.15f, h * 0.78f, w, 270, 450, c, a); g_line_aa(cx - h * 0.78f + w / 2, cy + h * 0.15f, cx + h * 0.78f - w / 2, cy + h * 0.15f, w, c, a);
        g_circle_aa(cx - h * 0.3f, cy - h * 0.15f, w * 0.8f, c, a); g_circle_aa(cx + h * 0.3f, cy - h * 0.15f, w * 0.8f, c, a);
        g_line_aa(cx - h * 0.45f, cy - h * 0.55f, cx - h * 0.7f, cy - h * 0.9f, w, c, a); g_line_aa(cx + h * 0.45f, cy - h * 0.55f, cx + h * 0.7f, cy - h * 0.9f, w, c, a);
        g_line_aa(cx - h * 0.78f, cy + h * 0.45f, cx + h * 0.78f, cy + h * 0.45f, w, c, a);
        break;
    case IC_PAD:
        g_rrect_border_aa((int)(cx - h), (int)(cy - h * 0.55f), (int)(2 * h), (int)(h * 1.2f), (int)(h * 0.55f), (int)w, c, a);
        g_line_aa(cx - h * 0.62f, cy + h * 0.05f, cx - h * 0.22f, cy + h * 0.05f, w, c, a); g_line_aa(cx - h * 0.42f, cy - h * 0.15f, cx - h * 0.42f, cy + h * 0.25f, w, c, a);
        g_circle_aa(cx + h * 0.32f, cy - h * 0.06f, w * 0.85f, c, a); g_circle_aa(cx + h * 0.58f, cy + h * 0.16f, w * 0.85f, c, a);
        break;
    case IC_CHIP:
        g_rrect_border_aa((int)(cx - h * 0.62f), (int)(cy - h * 0.62f), (int)(h * 1.24f), (int)(h * 1.24f), (int)(h * 0.2f), (int)w, c, a);
        g_rrect_aa((int)(cx - h * 0.24f), (int)(cy - h * 0.24f), (int)(h * 0.48f), (int)(h * 0.48f), (int)(h * 0.08f), c, a);
        for (int i = -1; i <= 1; ++i) { float o = i * h * 0.36f;
            g_line_aa(cx + o, cy - h * 0.62f, cx + o, cy - h * 0.95f, w, c, a); g_line_aa(cx + o, cy + h * 0.62f, cx + o, cy + h * 0.95f, w, c, a);
            g_line_aa(cx - h * 0.62f, cy + o, cx - h * 0.95f, cy + o, w, c, a); g_line_aa(cx + h * 0.62f, cy + o, cx + h * 0.95f, cy + o, w, c, a); }
        break;
    case IC_GEAR:
        g_ring_aa(cx, cy, h * 0.62f, w, 0, 360, c, a); g_ring_aa(cx, cy, h * 0.24f + w / 2, w, 0, 360, c, a);
        for (int i = 0; i < 8; ++i) { float an = i * 0.785398f; g_line_aa(cx + sinf(an) * h * 0.62f, cy - cosf(an) * h * 0.62f, cx + sinf(an) * h * 0.92f, cy - cosf(an) * h * 0.92f, w * 1.5f, c, a); }
        break;
    case IC_POWER:
        g_ring_aa(cx, cy + h * 0.08f, h * 0.78f, w, 35, 325, c, a); g_line_aa(cx, cy - h * 0.92f, cx, cy - h * 0.12f, w, c, a);
        break;
    case IC_WIFI:
        g_circle_aa(cx, cy + h * 0.62f, w * 0.95f, c, a);
        for (int i = 1; i <= 3; ++i) g_ring_aa(cx, cy + h * 0.62f, h * 0.42f * i, w, 315, 405, c, a);
        break;
    case IC_BT:
        g_line_aa(cx - h * 0.1f, cy - h * 0.92f, cx - h * 0.1f, cy + h * 0.92f, w, c, a);
        g_line_aa(cx - h * 0.1f, cy - h * 0.92f, cx + h * 0.42f, cy - h * 0.45f, w, c, a); g_line_aa(cx + h * 0.42f, cy - h * 0.45f, cx - h * 0.55f, cy + h * 0.42f, w, c, a);
        g_line_aa(cx - h * 0.1f, cy + h * 0.92f, cx + h * 0.42f, cy + h * 0.45f, w, c, a); g_line_aa(cx + h * 0.42f, cy + h * 0.45f, cx - h * 0.55f, cy - h * 0.42f, w, c, a);
        break;
    case IC_SPEAKER: case IC_MUTE:
        g_line_aa(cx - h * 0.85f, cy - h * 0.3f, cx - h * 0.85f, cy + h * 0.3f, w, c, a); g_line_aa(cx - h * 0.85f, cy - h * 0.3f, cx - h * 0.45f, cy - h * 0.3f, w, c, a);
        g_line_aa(cx - h * 0.85f, cy + h * 0.3f, cx - h * 0.45f, cy + h * 0.3f, w, c, a); g_line_aa(cx - h * 0.45f, cy - h * 0.3f, cx + h * 0.05f, cy - h * 0.75f, w, c, a);
        g_line_aa(cx - h * 0.45f, cy + h * 0.3f, cx + h * 0.05f, cy + h * 0.75f, w, c, a); g_line_aa(cx + h * 0.05f, cy - h * 0.75f, cx + h * 0.05f, cy + h * 0.75f, w, c, a);
        if (kind == IC_MUTE) { g_line_aa(cx + h * 0.35f, cy - h * 0.3f, cx + h * 0.9f, cy + h * 0.3f, w, c, a); g_line_aa(cx + h * 0.35f, cy + h * 0.3f, cx + h * 0.9f, cy - h * 0.3f, w, c, a); }
        else { g_ring_aa(cx + h * 0.05f, cy, h * 0.45f, w, 45, 135, c, a); g_ring_aa(cx + h * 0.05f, cy, h * 0.85f, w, 45, 135, c, a); }
        break;
    case IC_SUN:
        g_ring_aa(cx, cy, h * 0.38f, w, 0, 360, c, a);
        for (int i = 0; i < 8; ++i) { float an = i * 0.785398f; g_line_aa(cx + sinf(an) * h * 0.62f, cy - cosf(an) * h * 0.62f, cx + sinf(an) * h * 0.9f, cy - cosf(an) * h * 0.9f, w, c, a); }
        break;
    case IC_LOCK:
        g_rrect_aa((int)(cx - h * 0.62f), (int)(cy - h * 0.1f), (int)(h * 1.24f), (int)(h * 0.95f), (int)(h * 0.18f), c, a);
        g_ring_aa(cx, cy - h * 0.15f, h * 0.42f, w, 270, 450, c, a);
        g_line_aa(cx - h * 0.42f + w / 2, cy - h * 0.15f, cx - h * 0.42f + w / 2, cy - h * 0.05f, w, c, a); g_line_aa(cx + h * 0.42f - w / 2, cy - h * 0.15f, cx + h * 0.42f - w / 2, cy - h * 0.05f, w, c, a);
        break;
    case IC_HEADPHONES:
        g_ring_aa(cx, cy + h * 0.1f, h * 0.82f, w, 270, 450, c, a);
        g_rrect_aa((int)(cx - h * 0.95f), (int)(cy + h * 0.05f), (int)(h * 0.42f), (int)(h * 0.78f), (int)(h * 0.16f), c, a);
        g_rrect_aa((int)(cx + h * 0.53f), (int)(cy + h * 0.05f), (int)(h * 0.42f), (int)(h * 0.78f), (int)(h * 0.16f), c, a);
        break;
    case IC_KEYBOARD:
        g_rrect_border_aa((int)(cx - h), (int)(cy - h * 0.55f), (int)(2 * h), (int)(h * 1.1f), (int)(h * 0.2f), (int)w, c, a);
        for (int r = 0; r < 2; ++r) for (int k = 0; k < 5; ++k) g_circle_aa(cx - h * 0.64f + k * h * 0.32f, cy - h * 0.2f + r * h * 0.32f, w * 0.7f, c, a);
        g_line_aa(cx - h * 0.45f, cy + h * 0.32f, cx + h * 0.45f, cy + h * 0.32f, w, c, a);
        break;
    case IC_REFRESH: case IC_RESTART: case IC_UPDATE:
        g_ring_aa(cx, cy, h * 0.75f, w, 40, 320, c, a);
        g_line_aa(cx + sinf(0.698f) * h * 0.72f, cy - cosf(0.698f) * h * 0.72f, cx + h * 0.15f, cy - h * 0.9f, w, c, a);
        g_line_aa(cx + sinf(0.698f) * h * 0.72f, cy - cosf(0.698f) * h * 0.72f, cx + h * 0.72f, cy - h * 0.25f, w, c, a);
        if (kind == IC_UPDATE) { g_line_aa(cx, cy - h * 0.25f, cx, cy + h * 0.3f, w, c, a); g_line_aa(cx - h * 0.25f, cy + h * 0.08f, cx, cy + h * 0.32f, w, c, a); g_line_aa(cx + h * 0.25f, cy + h * 0.08f, cx, cy + h * 0.32f, w, c, a); }
        break;
    case IC_PLAY:
        for (int j = 0; j < 3; ++j) {}
        g_line_aa(cx - h * 0.4f, cy - h * 0.7f, cx + h * 0.7f, cy, w, c, a); g_line_aa(cx + h * 0.7f, cy, cx - h * 0.4f, cy + h * 0.7f, w, c, a); g_line_aa(cx - h * 0.4f, cy + h * 0.7f, cx - h * 0.4f, cy - h * 0.7f, w, c, a);
        break;
    case IC_DOWNLOAD:
        g_line_aa(cx, cy - h * 0.85f, cx, cy + h * 0.35f, w, c, a); g_line_aa(cx - h * 0.45f, cy - h * 0.1f, cx, cy + h * 0.35f, w, c, a); g_line_aa(cx + h * 0.45f, cy - h * 0.1f, cx, cy + h * 0.35f, w, c, a);
        g_line_aa(cx - h * 0.8f, cy + h * 0.85f, cx + h * 0.8f, cy + h * 0.85f, w, c, a);
        break;
    case IC_CHECK:
        g_line_aa(cx - h * 0.7f, cy, cx - h * 0.2f, cy + h * 0.5f, w * 1.2f, c, a); g_line_aa(cx - h * 0.2f, cy + h * 0.5f, cx + h * 0.75f, cy - h * 0.55f, w * 1.2f, c, a);
        break;
    case IC_X:
        g_line_aa(cx - h * 0.6f, cy - h * 0.6f, cx + h * 0.6f, cy + h * 0.6f, w * 1.1f, c, a); g_line_aa(cx - h * 0.6f, cy + h * 0.6f, cx + h * 0.6f, cy - h * 0.6f, w * 1.1f, c, a);
        break;
    case IC_MOON:
        g_ring_aa(cx, cy, h * 0.78f, w, 25, 290, c, a); g_ring_aa(cx + h * 0.32f, cy - h * 0.22f, h * 0.6f, w, 200, 325, c, a);
        break;
    case IC_INFO:
        g_ring_aa(cx, cy, h * 0.85f, w, 0, 360, c, a); g_circle_aa(cx, cy - h * 0.38f, w * 0.9f, c, a); g_line_aa(cx, cy - h * 0.08f, cx, cy + h * 0.45f, w, c, a);
        break;
    case IC_STORE:
        g_rrect_border_aa((int)(cx - h * 0.75f), (int)(cy - h * 0.35f), (int)(h * 1.5f), (int)(h * 1.2f), (int)(h * 0.2f), (int)w, c, a);
        g_ring_aa(cx, cy - h * 0.35f, h * 0.4f, w, 270, 450, c, a);
        g_line_aa(cx - h * 0.18f, cy + h * 0.02f, cx - h * 0.18f, cy + h * 0.5f, w, c, a); g_line_aa(cx - h * 0.18f, cy + h * 0.02f, cx + h * 0.28f, cy + h * 0.26f, w, c, a); g_line_aa(cx - h * 0.18f, cy + h * 0.5f, cx + h * 0.28f, cy + h * 0.26f, w, c, a);
        break;
    case IC_TV: case IC_SCREEN:
        g_rrect_border_aa((int)(cx - h * 0.95f), (int)(cy - h * 0.62f), (int)(h * 1.9f), (int)(h * 1.12f), (int)(h * 0.16f), (int)w, c, a);
        g_line_aa(cx - h * 0.4f, cy + h * 0.82f, cx + h * 0.4f, cy + h * 0.82f, w, c, a);
        break;
    case IC_MOUSE:
        g_rrect_border_aa((int)(cx - h * 0.5f), (int)(cy - h * 0.82f), (int)(h * 1.0f), (int)(h * 1.64f), (int)(h * 0.5f), (int)w, c, a);
        g_line_aa(cx, cy - h * 0.55f, cx, cy - h * 0.25f, w, c, a);
        break;
    }
}

/* ---- procedural artwork for games/apps (cached): calm two-tone gradient + soft geometric shapes + initials ---- */
static const uint32_t art_pal[][3] = {
    { 0xFF0E8C82u, 0xFF052E33u, 0xFF4FF0E0u }, { 0xFF1A5FB4u, 0xFF081A3Au, 0xFF7FB8FFu }, { 0xFF6D3FD6u, 0xFF1C0F3Fu, 0xFFC7A6FFu },
    { 0xFFC2532Eu, 0xFF3A1208u, 0xFFFFB58Fu }, { 0xFF178A50u, 0xFF052513u, 0xFF8BF0B8u }, { 0xFFB3326Bu, 0xFF33081Bu, 0xFFFF9CC6u },
    { 0xFF2C7A9Cu, 0xFF0A2230u, 0xFF9AE0FFu }, { 0xFFB8862Bu, 0xFF33230Au, 0xFFFFDE8Fu },
};
typedef struct { unsigned key; int w, h; uint32_t *px; long used; } Art;
static Art arts[40];
static void initials(const char *name, char out[3])
{
    int n = 0;
    for (const char *p = name; *p && n < 2; ++p) if ((p == name || p[-1] == ' ' || p[-1] == '-') && ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'))) out[n++] = (char)(*p >= 'a' && *p <= 'z' ? *p - 32 : *p);
    if (!n && name[0]) out[n++] = '?';
    out[n] = 0;
}
static int art_icon_for(const char *id)
{
    if (!strcmp(id, "com.android.vending")) return IC_STORE;
    if (!strcmp(id, "*")) return IC_ANDROID;
    if (!strcmp(id, "!cert")) return IC_CHECK;
    if (!strcmp(id, "!search")) return IC_STORE;
    if (!strcmp(id, "!login")) return IC_LOCK;
    if (strstr(id, "controles")) return IC_PAD;
    if (strstr(id, "terminal")) return IC_KEYBOARD;
    if (strstr(id, "diag")) return IC_CHIP;
    return -1;
}
/* official Steam artwork downloaded by the runtime (steam-covers): <steam_dir>/covers/<appid>.bgra, 256x256 BGRA */
static unsigned cover_ids[4096];
static int n_cover;
static int cmp_u(const void *a, const void *b) { unsigned x = *(const unsigned *)a, y = *(const unsigned *)b; return x < y ? -1 : x > y; }
static void scan_covers(void)
{
    char p[460];
    DIR *d;
    struct dirent *e;
    n_cover = 0;
    snprintf(p, sizeof p, "%s/covers", steam_dir);
    if (!(d = opendir(p))) return;
    while ((e = readdir(d)) && n_cover < 4096) {
        unsigned id; char ext[8];
        if (sscanf(e->d_name, "%u.%7s", &id, ext) == 2 && !strcmp(ext, "bgra")) cover_ids[n_cover++] = id;
    }
    closedir(d);
    qsort(cover_ids, (size_t)n_cover, sizeof cover_ids[0], cmp_u);
}
static int steam_cover(const char *id, unsigned *appid)
{
    if (strncmp(id, "steam:", 6) || sscanf(id + 6, "%u", appid) != 1) return 0;
    return bsearch(appid, cover_ids, (size_t)n_cover, sizeof cover_ids[0], cmp_u) != 0;
}
static const uint32_t *art(const char *id, const char *name, int w, int h)
{
    unsigned k = hash(id) ^ (unsigned)(w * 7919 + h), cover_app = 0;
    int has_cov = steam_cover(id, &cover_app), has_icon = 0;
    char icon_path[600];
    if (!strncmp(id, "play:", 5)) {          /* Loja: the app's Google Play icon (play-cli icons/<pkg>.bgra) */
        char n[200];
        snprintf(n, sizeof n, "icons/%s.bgra", id + 5); store_path(n, icon_path, sizeof icon_path);
        has_icon = exists(icon_path);
    }
    if (has_cov) k ^= 0xA5C3E1F7u;          /* a cover arriving later replaces the generated art in the cache */
    if (has_icon) k ^= 0x5A3C9E1Bu;
    int slot = 0;
    long oldest = 1L << 62;
    for (int i = 0; i < 40; ++i) {
        if (arts[i].px && arts[i].key == k && arts[i].w == w && arts[i].h == h) { arts[i].used = now_ms(); return arts[i].px; }
        if (!arts[i].px) { slot = i; oldest = -1; } else if (oldest >= 0 && arts[i].used < oldest) { oldest = arts[i].used; slot = i; }
    }
    Art *a = &arts[slot];
    free(a->px);
    a->px = malloc((size_t)w * h * 4); a->key = k; a->w = w; a->h = h; a->used = now_ms();
    if (!a->px) return 0;
    unsigned hs = hash(id);
    const uint32_t *pal = art_pal[hs % 8];
    g_target(a->px, w, h);
    /* diagonal gradient */
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { int t = (x * 110 / (w ? w : 1) + y * 145 / (h ? h : 1)); a->px[y * w + x] = g_mix(pal[0], pal[1], t > 255 ? 255 : t); }
    /* soft shapes */
    float m = (float)(w < h ? w : h);
    g_circle_aa(w * (0.65f + (hs >> 3 & 15) / 60.0f), h * (0.18f + (hs >> 7 & 15) / 70.0f), m * 0.62f, pal[2], 34);
    g_circle_aa(w * (0.1f + (hs >> 11 & 15) / 80.0f), h * 1.02f, m * 0.5f, pal[1], 120);
    g_ring_aa(w * 0.82f, h * 0.86f, m * 0.38f, m * 0.035f + 1, (float)(hs % 180), (float)(hs % 180 + 200), pal[2], 70);
    int ic = art_icon_for(id);
    if (w > 400) {   /* stage artwork: no monogram (the title is written over it); a large faint emblem on the right */
        if (ic >= 0) icon(ic, w * 0.74f, h * 0.42f, m * 0.5f, 0xFFFFFFFFu, 60);
        else { char ini[3]; initials(name, ini); int tw = g_textw(&font_xl, ini); g_text_a(&font_xl, (int)(w * 0.74f) - tw / 2, (int)(h * 0.42f) - font_xl.height / 2, ini, 0xFFFFFFFFu, 70); }
    } else if (ic >= 0) icon(ic, w / 2.0f, h / 2.0f, m * 0.42f, 0xFFFFFFFFu, 235);
    else {
        char ini[3]; initials(name, ini);
        const Font *f = m >= 280 ? &font_xl : m >= 120 ? &font_xl : &font_l;
        int tw = g_textw(f, ini);
        g_text_a(f, (w - tw) / 2, (h - f->height) / 2, ini, 0xFFFFFFFFu, 230);
    }
    if (has_cov || has_icon) {   /* official artwork over the generated background (wide stage: square art on the right) */
        char p[600];
        static uint32_t cbuf[256 * 256];
        FILE *cf;
        if (has_cov) snprintf(p, sizeof p, "%s/covers/%u.bgra", steam_dir, cover_app); else snprintf(p, sizeof p, "%s", icon_path);
        if ((cf = fopen(p, "rb"))) {
            if (fread(cbuf, 4, 256 * 256, cf) == 256 * 256) {
                for (int i = 0; i < 256 * 256; ++i) cbuf[i] |= 0xFF000000u;
                if (w > h) g_blit_scaled(cbuf, 256, 256, w - h, 0, h, h, 0, 255);
                else g_blit_scaled(cbuf, 256, 256, 0, 0, w, h, 0, 255);
            }
            fclose(cf);
        }
    }
    g_target(0, 0, 0);
    return a->px;
}
/* rounded-corner masks (cached by size) */
typedef struct { int w, h, r; uint8_t *m; } Mask;
static Mask masks[16];
static const uint8_t *rmask(int w, int h, int r)
{
    int slot = -1;
    for (int i = 0; i < 16; ++i) { if (masks[i].m && masks[i].w == w && masks[i].h == h && masks[i].r == r) return masks[i].m; if (!masks[i].m && slot < 0) slot = i; }
    if (slot < 0) { slot = (int)(now_ms() % 16); free(masks[slot].m); }
    Mask *k = &masks[slot];
    k->m = malloc((size_t)w * h); k->w = w; k->h = h; k->r = r;
    if (!k->m) return 0;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        float px = x + 0.5f, py = y + 0.5f, qx = px < r ? r - px : px > w - r ? px - (w - r) : 0, qy = py < r ? r - py : py > h - r ? py - (h - r) : 0;
        float d = (qx > 0 && qy > 0) ? sqrtf(qx * qx + qy * qy) - r : -1;
        k->m[y * w + x] = d >= 0.5f ? 0 : d <= -0.5f ? 255 : (uint8_t)((0.5f - d) * 255);
    }
    return k->m;
}

/* game/app tile: artwork with rounded corners; focused = slightly bigger, soft turquoise glow and a thin ring */
static void tile(int x, int y, int s, const char *id, const char *name, int focused, float zoom)
{
    int z = (int)(s * zoom), ox = x - (z - s) / 2, oy = y - (z - s) / 2, r = z / 7;
    if (focused) g_glow(ox, oy, z, z, r, C_TURQ, 14, 70);
    else g_rrect_aa(ox + 4, oy + 8, z, z, r, 0xFF000000u, 90);            /* resting shadow */
    const uint32_t *px = art(id, name, z, z);                                /* art at the drawn size: crisp, rounded */
    if (px) g_blit(px, z, z, ox, oy, rmask(z, z, r), 255);
    if (focused) g_rrect_border_aa(ox - 5, oy - 5, z + 10, z + 10, r + 5, 3, C_TURQ, 255);
}

static void pill(int x, int y, int w, int h, const char *label, int focused, int danger, int ic)
{
    uint32_t c = danger ? C_BAD : C_TURQ;
    if (focused) { g_glow(x, y, w, h, h / 2, c, 10, 60); g_rrect_aa(x, y, w, h, h / 2, c, 255); }
    else g_rrect_aa(x, y, w, h, h / 2, 0xFFFFFFFFu, 18);
    int tw = g_textw(&font_m, label), iw = ic >= 0 ? h / 2 + 10 : 0, tx = x + (w - tw - iw) / 2;
    uint32_t tc = focused ? 0xFF041615u : C_TEXT;
    if (ic >= 0) icon(ic, tx + h / 4.0f, y + h / 2.0f, h * 0.42f, tc, 255);
    g_text(&font_m, tx + iw, y + (h - font_m.height) / 2, label, tc);
}
static void glass(int x, int y, int w, int h, int r, int a) { g_rrect_aa(x, y, w, h, r, 0xFFFFFFFFu, a); g_rrect_border_aa(x, y, w, h, r, 1, 0xFFFFFFFFu, a + 6); }
static void badge(int x, int y, const char *label, uint32_t c)
{
    int w = g_textw(&font_xs, label) + 20;
    g_rrect_aa(x, y, w, 24, 12, 0xFF000000u, 150);
    g_rrect_aa(x, y, w, 24, 12, c, 60);
    g_text(&font_xs, x + 10, y + 3, label, c);
}
static void bar(int x, int y, int w, int h, int pct, uint32_t c)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    g_rrect_aa(x, y, w, h, h / 2, 0xFFFFFFFFu, 22);
    if (pct) g_rrect_aa(x, y, w * pct / 100 < h ? h : w * pct / 100, h, h / 2, c, 255);
}
static void slider(int x, int y, int w, int pct, int focused)
{
    bar(x, y, w, 8, pct, focused ? C_TURQ : C_DIM);
    g_circle_aa(x + w * pct / 100.0f, y + 4, focused ? 12 : 9, C_TEXT, 255);
    if (focused) g_ring_aa(x + w * pct / 100.0f, y + 4, 17, 2, 0, 360, C_TURQ, 200);
}
static void toggle(int x, int y, int on, int focused)
{
    g_rrect_aa(x, y, 56, 30, 15, on ? C_TURQ : 0xFF2A3B3Eu, 255);
    g_circle_aa(on ? x + 41 : x + 15, y + 15, 11, on ? 0xFF041615u : C_DIM, 255);
    if (focused) g_rrect_border_aa(x - 5, y - 5, 66, 40, 20, 2, C_TURQ, 220);
}

/* ---------- chrome: top bar with text tabs, status icons; footer hints ---------- */
static int battery(int *charging)
{
    DIR *d = opendir("/sys/class/power_supply");
    struct dirent *e;
    int cap = -1;
    *charging = 0;
    while (d && (e = readdir(d))) {
        char p[340], s[32];
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/capacity", e->d_name);
        if (cap < 0) cap = (int)file_long(p, -1);
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/status", e->d_name);
        if (file_line(p, s, sizeof s) && !strcmp(s, "Charging")) *charging = 1;
    }
    if (d) closedir(d);
    return cap;
}
static float tab_x = -1, tab_w;
static void logo_mark(float cx, float cy, float r, int a)
{
    g_ring_aa(cx, cy, r, r * 0.26f, 40, 330, C_TURQ, a);
    g_circle_aa(cx + sinf(0.7f) * (r * 0.87f), cy - cosf(0.7f) * (r * 0.87f), r * 0.2f, C_TURQ_L, a);
}
static void wifi_glyph(int x, int y, int b, uint32_t c, uint32_t off)
{
    g_circle_aa(x, y + 6, 2.4f, b ? c : off, 255);
    for (int i = 1; i <= 3; ++i) g_ring_aa(x, y + 6, 6.0f * i, 2.4f, 315, 405, b > i ? c : off, 255);
}
static void draw_top(void)
{
    char t[32], b[16];
    time_t now = time(0);
    struct tm tm;
    int chg, cap = battery(&chg), x;
    logo_mark(X0 + 14, 44, 13, 255);
    {   /* tabs: plain words; the active one bright with a gliding turquoise underline */
        int tx[P_COUNT], tw[P_COUNT], total = 0, gap = 30, cx;
        for (int i = 0; i < P_COUNT; ++i) { tw[i] = g_textw(&font_s, page_name[i]); total += tw[i] + (i ? gap : 0); }
        cx = X0 + 60;
        for (int i = 0; i < P_COUNT; ++i) { tx[i] = cx; cx += tw[i] + gap; }
        (void)total;
        if (tab_x < 0) { tab_x = tx[page]; tab_w = tw[page]; }
        tab_x = approach(tab_x, tx[page], 0.32f); tab_w = approach(tab_w, tw[page], 0.32f);
        for (int i = 0; i < P_COUNT; ++i) {
            g_text(&font_s, tx[i], 32, page_name[i], i == page ? C_TEXT : 0xFF6F8786u);
            hit(tx[i] - 10, 18, tw[i] + 20, 52, A_PAGE, i);
        }
        g_rrect_aa((int)tab_x, 60, (int)tab_w, 3, 1, C_TURQ, 255);
    }
    localtime_r(&now, &tm);
    if (tm.tm_year + 1900 >= 2024) strftime(t, sizeof t, "%H:%M", &tm); else snprintf(t, sizeof t, "--:--");
    x = LW - X0;
    if (cap >= 0) {
        uint32_t c = cap <= 15 && !chg ? C_BAD : chg ? C_OK : C_TEXT;
        x -= 30;
        g_rrect_border_aa(x, 35, 27, 15, 4, 2, C_DIM, 255); g_rrect_aa(x + 28, 39, 3, 7, 1, C_DIM, 255);
        g_rrect_aa(x + 3, 38, (21 * cap / 100) < 2 ? 2 : 21 * cap / 100, 9, 2, c, 255);
        snprintf(b, sizeof b, "%d%%", cap);
        x -= g_textw(&font_xs, b) + 8; g_text(&font_xs, x, 34, b, C_DIM);
    }
    x -= 28;
    if (bt_on() && strcmp(bt_state, "sem-bt") && strcmp(bt_state, "-")) { icon(IC_BT, x + 8, 42, 18, bt_conn[0] ? C_TEXT : C_FAINT, 255); x -= 30; }
    {   int bb = !strcmp(net_state, "conectado") ? (bars(net_dbm) ? bars(net_dbm) : 3) : 0;
        wifi_glyph(x + 6, 36, bb, C_TEXT, wifi_on() ? 0xFF3A4C4Fu : 0xFF243234u); }
    x -= 26 + g_textw(&font_m, t);
    g_text(&font_m, x, 28, t, C_TEXT);
    hit(x - 10, 14, LW - X0 - x + 20, 56, A_STATUS, 0);
}
static int hint_btn(int xr, int y, const char *glyph, const char *label)
{
    int tw = g_textw(&font_xs, label), x = xr - tw, gw = g_textw(&font_xs, glyph) + 12;
    if (gw < 24) gw = 24;
    g_text(&font_xs, x, y + 3, label, C_DIM);
    x -= gw + 8;
    g_rrect_aa(x, y, gw, 24, 12, 0xFF1F2E31u, 255);
    g_text_center(&font_xs, x, y + 3, gw, glyph, C_TEXT);
    return x - 22;
}
static void draw_footer(void)
{
    int x = LW - X0, y = LH - 44;
    if (modal == M_KEYBOARD) { x = hint_btn(x, y, "+", "Confirmar"); x = hint_btn(x, y, "Y", "Maiúsculas"); x = hint_btn(x, y, "X", "Apagar"); hint_btn(x, y, "B", "Cancelar"); return; }
    if (modal == M_QUICK) { x = hint_btn(x, y, "A", "Alterar"); hint_btn(x, y, "B", "Fechar"); return; }
    if (modal) { x = hint_btn(x, y, "A", "OK"); hint_btn(x, y, "B", "Voltar"); return; }
    x = hint_btn(x, y, "A", page == P_HOME ? "Abrir" : "Selecionar");
    if (page != P_HOME) x = hint_btn(x, y, "B", "Voltar");
    if (page == P_STEAM) { x = hint_btn(x, y, "X", "Buscar"); x = hint_btn(x, y, "-", "Atualizar"); }
    if (page == P_ANDROID && android_installed()) x = hint_btn(x, y, "X", "Buscar");
    if (page == P_CONFIG && cat_focus && (cat == CAT_WIFI || cat == CAT_BT)) x = hint_btn(x, y, "X", "Esquecer");
    x = hint_btn(x, y, "Y", "Painel rápido");
    hint_btn(x, y, "L R", "Abas");
}
static void heading(const char *sub)
{
    if (sub) g_text_fit(&font_s, X0, 96, CW, sub, C_FAINT);
}

/* ==================== pages ==================== */
/* Home: stage card (focused game, procedural art), glass shortcuts on the right, shelf of games below */
static int home_n, home_ids[24];
static float shelf_scroll, stage_fade = 255;
static int stage_prev = -1, stage_cur = -1;
static const int short_pg[4] = { P_LIB, P_ANDROID, P_STEAM, P_CONFIG };
static const int short_ic[4] = { IC_GRID, IC_STORE, IC_PAD, IC_GEAR };
static void stage_art(int k, int x, int y, int w, int h, int alpha)
{
    const uint32_t *px = k >= 0 ? art(apps[k].id, apps[k].name, w, h) : 0;
    if (px) g_blit(px, w, h, x, y, rmask(w, h, 26), alpha);
}
static void draw_home(void)
{
    int n = 0, SX = X0, SY = 112, SW = 776, SH = 318;
    for (int i = 0; i < 8; ++i) { int k = recent[i][0] ? app_index(recent[i]) : -1; if (k >= 0 && n < 24) home_ids[n++] = k; }
    for (int k = 0; k < n_apps && n < 24; ++k) { int dup = 0; for (int j = 0; j < n; ++j) dup |= home_ids[j] == k; if (!dup) home_ids[n++] = k; }
    home_n = n;
    if (sel[P_HOME] >= n) sel[P_HOME] = n ? n - 1 : 0;
    if (!n) home_zone = 1;
    {   /* stage: cross-fade between the previous and the newly focused item */
        int k = n ? home_ids[sel[P_HOME]] : -1;
        if (k != stage_cur) { stage_prev = stage_cur; stage_cur = k; stage_fade = 0; }
        stage_fade = approach(stage_fade, 255, 0.28f);
        g_rrect_aa(SX + 6, SY + 12, SW, SH, 26, 0xFF000000u, 110);
        if (stage_prev >= 0 && stage_fade < 255) stage_art(stage_prev, SX, SY, SW, SH, 255);
        if (k >= 0) stage_art(k, SX, SY, SW, SH, (int)stage_fade);
        else { glass(SX, SY, SW, SH, 26, 10); logo_mark(SX + SW / 2, SY + SH / 2 - 20, 40, 120); g_text_center(&font_m, SX, SY + SH / 2 + 40, SW, "Instale jogos pela Steam ou pela Loja", C_DIM); }
        if (k >= 0) {
            /* legibility: dark wash from the bottom-left */
            for (int j = 0; j < 150; ++j) g_blend(SX + 2, SY + SH - 150 + j, SW - 4, 1, 0xFF000000u, j * 170 / 150);
            char sub[120];
            snprintf(sub, sizeof sub, "%s", is_rt(&apps[k]) ? "Linux ARM64" : !strncmp(recent[0], apps[k].id, sizeof recent[0]) ? "Jogado por último" : "RhOS");
            g_text(&font_xs, SX + 32, SY + SH - 116, sub, C_TURQ_L);
            g_text_fit(&font_t, SX + 30, SY + SH - 96, SW - 320, apps[k].name, C_TEXT);
            pill(SX + SW - 200, SY + SH - 76, 168, 50, "Jogar", home_zone == 0 && !modal, 0, IC_PLAY);
            hit(SX, SY, SW, SH, A_ITEM, sel[P_HOME]);
        }
    }
    {   /* shortcuts: 2 x 2 glass tiles */
        int gx = SX + SW + 24, gw = (LW - X0 - gx - 16) / 2, gh = (SH - 16) / 2;
        for (int i = 0; i < 4; ++i) {
            int x = gx + (i % 2) * (gw + 16), y = SY + (i / 2) * (gh + 16), f = home_zone == 1 && home_short == i && !modal;
            if (f) g_glow(x, y, gw, gh, 22, C_TURQ, 10, 50);
            glass(x, y, gw, gh, 22, f ? 26 : 12);
            if (f) g_rrect_border_aa(x - 4, y - 4, gw + 8, gh + 8, 26, 3, C_TURQ, 255);
            icon(short_ic[i], x + 36, y + 40, 34, f ? C_TURQ : C_TEXT, 255);
            g_text(&font_m, x + 22, y + gh - 44, page_name[short_pg[i]], C_TEXT);
            hit(x, y, gw, gh, A_SHORT, i);
        }
    }
    {   /* shelf */
        int s = 132, gap = 18, y = SY + SH + 46, vis = (CW + gap) / (s + gap);
        float target = 0;
        if (n) g_text(&font_xs, X0, y - 28, "SUA BIBLIOTECA", C_FAINT);
        if (sel[P_HOME] >= vis - 1) target = (float)((sel[P_HOME] - vis + 2) * (s + gap));
        if (target > (n - vis) * (float)(s + gap)) target = (n - vis) * (float)(s + gap);
        if (target < 0) target = 0;
        shelf_scroll = approach(shelf_scroll, target, 0.3f);
        for (int i = 0; i < n; ++i) {
            int k = home_ids[i], x = X0 + i * (s + gap) - (int)shelf_scroll, f = home_zone == 0 && sel[P_HOME] == i && !modal;
            if (x > LW || x + s < 0) continue;
            tile(x, y, s, apps[k].id, apps[k].name, f, f ? 1.06f : 1.0f);
            hit(x, y, s, s, A_ITEM, i);
        }
    }
}

#define GRID_COLS 6
static int grid_scroll[P_COUNT];
static float grid_anim[P_COUNT];
/* touch drag (finger moved more than a few pixels): the grid follows the finger; a drag is not a tap */
static int drag_on, drag_base_set, drag_moved, drag_y0;
static float drag_base, drag_dy;
static void draw_grid(int total, int *selp, void (*one)(int i, int x, int y, int s, int f))
{
    int s = 166, cols = GRID_COLS, gap = (CW - cols * s) / (cols - 1), y0 = 140, rowh = s + 62, row0;
    if (*selp >= total) *selp = total ? total - 1 : 0;
    if (drag_on && drag_moved) {
        int rows = (total + cols - 1) / cols;
        float maxs = rows > 2 ? (float)(rows - 2) * rowh : 0, v;
        if (!drag_base_set) { drag_base = grid_anim[page]; drag_base_set = 1; }
        v = drag_base - drag_dy;
        if (v < 0) v = 0;
        if (v > maxs) v = maxs;
        grid_anim[page] = v;
        grid_scroll[page] = (int)(v / rowh + 0.5f);
        {   /* keep the selection in view, same column, so releasing does not jump back */
            int col = *selp % cols, sr = *selp / cols;
            if (sr < grid_scroll[page]) sr = grid_scroll[page];
            if (sr > grid_scroll[page] + 1) sr = grid_scroll[page] + 1;
            *selp = sr * cols + col;
            if (*selp >= total) *selp = total ? total - 1 : 0;
        }
        animating = 1;
    } else {
        row0 = *selp / cols;
        if (row0 < grid_scroll[page]) grid_scroll[page] = row0;
        if (row0 > grid_scroll[page] + 1) grid_scroll[page] = row0 - 1;
        grid_anim[page] = approach(grid_anim[page], (float)grid_scroll[page] * rowh, 0.3f);
    }
    for (int i = 0; i < total; ++i) {
        int x = X0 + (i % cols) * (s + gap), y = y0 + (i / cols) * rowh - (int)grid_anim[page];
        if (y + s < 100 || y > LH - 80) continue;
        int f = *selp == i && !modal;
        one(i, x, y, s, f);
        hit(x, y, s, s, A_ITEM, i);
    }
}
/* text broken into lines of width w (by words); the last line ends in "..." when the text is longer */
static void wrap_text(const Font *f, int x, int y, int w, const char *text, uint32_t c, int max_lines, int lh)
{
    char line[400];
    const char *p = text;
    for (int ln = 0; ln < max_lines && *p; ++ln) {
        size_t best = 0, k = 0;
        while (*p == ' ') ++p;
        for (;;) {       /* grow word by word while it fits */
            size_t e = k;
            while (p[e] == ' ') ++e;
            while (p[e] && p[e] != ' ') ++e;
            if (e >= sizeof line || e == k) break;
            memcpy(line, p, e); line[e] = 0;
            if (g_textw(f, line) > w) break;
            best = k = e;
            if (!p[e]) break;
        }
        if (!best) {     /* one very long word */
            best = strlen(p) < sizeof line - 1 ? strlen(p) : sizeof line - 1;
        }
        if (ln == max_lines - 1 && p[best]) { snprintf(line, sizeof line, "%s", p); g_text_fit(f, x, y + ln * lh, w, line, c); return; }
        memcpy(line, p, best); line[best] = 0;
        g_text_fit(f, x, y + ln * lh, w, line, c);
        p += best;
    }
}
static void label_under(int x, int y, int s, const char *name, int f)
{
    g_text_fit(&font_s, x, y + s + 14, s, name, f ? C_TEXT : C_DIM);
}
static void lib_one(int i, int x, int y, int s, int f)
{
    if (i < n_apps) { tile(x, y, s, apps[i].id, apps[i].name, f, f ? 1.05f : 1.0f); label_under(x, y, s, apps[i].name, f); }
    else { tile(x, y, s, avail[i - n_apps].id, avail[i - n_apps].name, f, f ? 1.05f : 1.0f); badge(x + 10, y + 10, "Instalar", C_WARN); label_under(x, y, s, avail[i - n_apps].name, f); }
}
static void draw_library(void)
{
    char sub[80];
    snprintf(sub, sizeof sub, "%d instalados%s", n_apps, n_avail ? " · pacotes disponíveis no cartão" : "");
    heading(sub);
    if (!n_apps && !n_avail) { g_text_center(&font_m, X0, 360, CW, "Nenhum aplicativo encontrado.", C_DIM); return; }
    draw_grid(n_apps + n_avail, &sel[P_LIB], lib_one);
}
static void droid_one(int i, int x, int y, int s, int f)
{
    const char *pkg = droid[i].pkg;
    char key[140];
    if (pkg[0] == '!') snprintf(key, sizeof key, "%s", pkg); else snprintf(key, sizeof key, "play:%s", pkg);
    tile(x, y, s, key, droid[i].label, f, f ? 1.05f : 1.0f);
    if (!strcmp(pkg, "!cert") || !strcmp(pkg, "!login")) badge(x + 10, y + 10, "Fazer 1 vez", C_WARN);
    else if (pkg[0] != '!') {
        int pr = store_downloading(pkg) ? store_progress(pkg) : -2;
        if (pr >= -1) { char b[16]; if (pr < 0) pr = 0; snprintf(b, sizeof b, "%d%%", pr); bar(x + 12, y + s - 22, s - 24, 8, pr, C_TURQ); badge(x + 10, y + 10, b, C_TURQ); animating = 1; }
        else if (droid[i].res >= 0 && droid_installed(pkg)) badge(x + 10, y + 10, "Instalado", C_OK);
        else if (store_has("pending", pkg) && !droid_installed(pkg)) badge(x + 10, y + 10, "Instalar", C_WARN);
        else if (droid[i].res >= 0 && sres[droid[i].res].price[0] && strcmp(sres[droid[i].res].price, "Grátis")) badge(x + 10, y + 10, sres[droid[i].res].price, C_DIM);
    }
    label_under(x, y, s, droid[i].label, f);
}
static void draw_qr_text(int x, int y, int box, const char *text)
{
    uint8_t m[QR_MAX * QR_MAX];
    int s, px;
    if (qr_encode(text, m, &s)) return;
    px = (box - 24) / s;
    g_rrect_aa(x, y, box, box, 16, 0xFFFFFFFFu, 255);
    for (int r = 0; r < s; ++r) for (int c = 0; c < s; ++c) if (m[r * s + c]) g_fill(x + (box - px * s) / 2 + c * px, y + (box - px * s) / 2 + r * px, px, px, 0xFF000000u);
}
static void empty_state(int ic, const char *title, const char *sub)
{
    int cy = 330;
    g_circle_aa(LW / 2, cy - 30, 62, 0xFFFFFFFFu, 12);
    icon(ic, LW / 2, cy - 30, 56, C_TURQ, 255);
    g_text_center(&font_l, 0, cy + 54, LW, title, C_TEXT);
    g_text_center(&font_s, 0, cy + 98, LW, sub, C_DIM);
}
static void draw_android(void)
{
    char sub[240];
    if (!android_installed()) { empty_state(IC_STORE, "Loja indisponível", "O motor de apps (rhos/android) não está no cartão. Use o instalador do RhOS no PC."); return; }
    if (store_query[0]) {
        if (store_job > 0 && store_job_kind == 1) snprintf(sub, sizeof sub, "Buscando \"%s\"...", store_query);
        else snprintf(sub, sizeof sub, "%d resultados para \"%s\" · B volta aos seus apps · X nova busca", n_sres, store_query);
    }
    else if (store_job > 0 && store_job_kind == 3) snprintf(sub, sizeof sub, "Verificando a sua conta Google...");
    else if (!strcmp(store_state, "ok")) snprintf(sub, sizeof sub, "Conta Google: %s · X busca · os apps abrem direto, HOME volta ao RhOS", store_email);
    else if (!strcmp(store_state, "sem-internet")) snprintf(sub, sizeof sub, "Sem internet: conecte o Wi-Fi para buscar e baixar apps");
    else if (!strcmp(store_state, "recusado")) snprintf(sub, sizeof sub, "O Google recusou o acesso: %s", store_email[0] ? store_email : "tente entrar de novo");
    else snprintf(sub, sizeof sub, "Entre uma vez com a sua conta Google para baixar apps e jogos");
    heading(sub);
    if (store_query[0] && store_job > 0 && store_job_kind == 1 && n_droid <= 3) { animating = 1; g_text_center(&font_m, X0, 440, CW, "Procurando no Google Play...", C_DIM); }
    draw_grid(n_droid, &sel[P_ANDROID], droid_one);
}
static void draw_qr(int x, int y, int box)
{
    char p[460], line[256];
    FILE *f;
    int rows = 0, n = 0, m;
    static char mat[200][200];
    steam_path("qr.txt", p, sizeof p);
    if (!(f = fopen(p, "r"))) { g_rrect_aa(x, y, box, box, 18, 0xFFFFFFFFu, 14); g_text_center(&font_s, x, y + box / 2 - 10, box, "Gerando o QR code...", C_DIM); animating = 1; return; }
    if (!fgets(line, sizeof line, f)) { fclose(f); return; }   /* url */
    while (rows < 200 && fgets(line, sizeof line, f)) { line[strcspn(line, "\r\n")] = 0; n = (int)strlen(line); if (n > 199) n = 199; memcpy(mat[rows++], line, (size_t)n); }
    fclose(f);
    if (!rows || n <= 0) return;
    m = (box - 32) / (rows > n ? rows : n);
    if (m < 1) m = 1;
    g_rrect_aa(x, y, box, box, 18, 0xFFFFFFFFu, 255);
    {   int ox = x + (box - m * n) / 2, oy = y + (box - m * rows) / 2;
        for (int j = 0; j < rows; ++j) for (int i = 0; i < n; ++i) if (mat[j][i] == '1') g_fill(ox + i * m, oy + j * m, m, m, 0xFF000000u); }
}
static void game_one(int vi, int x, int y, int s, int f)
{
    int i = vis[vi], pr = game_progress(games[i].appid), dl = game_downloading(games[i].appid);
    char key[32], st[160] = "";
    snprintf(key, sizeof key, "steam:%u", games[i].appid);
    tile(x, y, s, key, games[i].name, f, f ? 1.05f : 1.0f);
    if (!dl) game_status(games[i].appid, st, sizeof st);
    if (game_installed(games[i].appid)) badge(x + 10, y + 10, "Instalado", C_OK);
    else if (dl || st[0]) {     /* downloading, paused or stopped: the bar stays, with the percentage reached */
        char b[24];
        if (pr < 0) pr = 0;
        if (pr > 99) pr = 99;
        snprintf(b, sizeof b, dl ? "%d%%" : !strcmp(st, "pausado") ? "Pausado %d%%" : "Parado %d%%", pr);
        bar(x + 12, y + s - 22, s - 24, 8, pr, dl ? C_TURQ : !strcmp(st, "pausado") ? C_WARN : C_BAD);
        badge(x + 10, y + 10, b, dl ? C_TURQ : !strcmp(st, "pausado") ? C_WARN : C_BAD);
        if (dl) animating = 1;
    }
    label_under(x, y, s, games[i].name, f);
}
static void draw_steam(void)
{
    char acct[96];
    if (!steam_runtime() && !getenv("SGO_FAKE_STEAM")) { empty_state(IC_PAD, "Runtime Linux ausente", "A Steam precisa do runtime Linux (rhos/runtimes/linux.sqfs)."); return; }
    if (!steam_account(acct, sizeof acct)) {
        if (steam_job_kind == 1 && steam_job > 0) {
            draw_qr(X0 + 60, 132, 420);
            g_text(&font_l, X0 + 540, 170, "Escaneie para entrar", C_TEXT);
            g_text(&font_s, X0 + 542, 222, "No app Steam do celular: Steam Guard, ícone de QR.", C_DIM);
            g_text(&font_s, X0 + 542, 250, "Nenhuma senha é digitada no console.", C_DIM);
            pill(X0 + 540, 470, 260, 56, "Cancelar", !modal, 0, -1); hit(X0 + 540, 470, 260, 56, A_ITEM, 0);
        } else {
            empty_state(IC_PAD, "Entrar na Steam", "Login por QR code com o app Steam do celular.");
            pill(LW / 2 - 160, 486, 320, 58, "Mostrar QR code", !modal, 0, -1); hit(LW / 2 - 160, 486, 320, 58, A_ITEM, 0);
        }
        return;
    }
    {
        char sub[240];
        if (steam_job_kind == 2 && steam_job > 0) snprintf(sub, sizeof sub, "%s · atualizando a biblioteca...", acct);
        else if (steam_filter[0]) snprintf(sub, sizeof sub, "%d de %d jogos com \"%s\" · B mostra todos · X nova busca", n_vis, n_games, steam_filter);
        else snprintf(sub, sizeof sub, "%s · %d jogos · X busca · - atualiza a biblioteca%s", acct, n_games,
                      !sc_installed() ? "" : sc_logged() ? " · Steam oficial: nuvem e conquistas ativas" : "");
        heading(sub);
    }
    if (!n_games) { empty_state(IC_PAD, steam_job > 0 ? "Carregando sua biblioteca" : "Nenhum jogo encontrado", steam_job > 0 ? "Isso leva alguns segundos." : "Aperte - para atualizar."); return; }
    if (!n_vis) { char t[120]; snprintf(t, sizeof t, "Nenhum jogo com \"%s\"", steam_filter); empty_state(IC_PAD, t, "Aperte X para buscar outro nome ou B para ver todos."); return; }
    draw_grid(n_vis, &sel[P_STEAM], game_one);
}

static void info_card(int x, int y, int w, int h, int ic, const char *title, const char *value, const char *sub, int pct)
{
    glass(x, y, w, h, 20, 10);
    g_circle_aa(x + 40, y + 42, 22, C_TURQ, 30);
    icon(ic, x + 40, y + 42, 24, C_TURQ, 255);
    g_text(&font_xs, x + 76, y + 22, title, C_FAINT);
    g_text_fit(&font_m, x + 76, y + 42, w - 96, value, C_TEXT);
    if (sub) g_text_fit(&font_xs, x + 24, y + h - 34, w - 48, sub, C_DIM);
    if (pct >= 0) bar(x + 24, y + h - 50, w - 48, 6, pct, pct > 90 ? C_WARN : C_TURQ);
}
static void draw_system(void)
{
    char v[200], v2[200], st[64];
    struct utsname u;
    long tot = meminfo("MemTotal"), av = meminfo("MemAvailable"), sw = meminfo("SwapTotal"), swf = meminfo("SwapFree"), f, temp, up;
    int cw = (CW - 2 * 20) / 3, ch = 168, y1 = 120, y2 = y1 + ch + 20, y3 = y2 + ch + 20;
    struct statvfs fs;
    uname(&u);
    if (!file_line("/proc/device-tree/model", v, sizeof v)) snprintf(v, sizeof v, "Nintendo Switch");
    snprintf(v2, sizeof v2, OS_NAME " " SGO_VERSION " · Linux %s", u.release);
    info_card(X0, y1, cw, ch, IC_SCREEN, "CONSOLE", v, v2, -1);
    snprintf(v, sizeof v, "%ld MB livres de %ld MB", av / 1024, tot / 1024);
    snprintf(v2, sizeof v2, "Memória virtual (ZRAM + swap): %ld de %ld MB em uso", (sw - swf) / 1024, sw / 1024);
    info_card(X0 + cw + 20, y1, cw, ch, IC_CHIP, "MEMÓRIA", v, v2, tot > 0 ? (int)((tot - av) * 100 / tot) : -1);
    if (!statvfs(root, &fs)) { char a[24], b[24]; human((long long)fs.f_bavail * fs.f_frsize, a, sizeof a); human((long long)fs.f_blocks * fs.f_frsize, b, sizeof b); snprintf(v, sizeof v, "%s livres de %s", a, b); snprintf(v2, sizeof v2, "%s", sgo_status("data_dev", st, sizeof st)); }
    else { snprintf(v, sizeof v, "-"); v2[0] = 0; }
    info_card(X0 + 2 * (cw + 20), y1, cw, ch, IC_DOWNLOAD, "ARMAZENAMENTO", v, v2, fs.f_blocks ? (int)((fs.f_blocks - fs.f_bavail) * 100 / fs.f_blocks) : -1);
    f = file_long("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", -1);
    if (f > 0) snprintf(v, sizeof v, "%ld MHz agora", f / 1000); else snprintf(v, sizeof v, "%ld núcleos", sysconf(_SC_NPROCESSORS_ONLN));
    if (!file_line("/run/sgo/gpu_mode", v2, sizeof v2)) snprintf(v2, sizeof v2, "CPU máx. 1020 MHz · GPU: %s", sgo_status("gpu", st, sizeof st));
    else { char m[16], l[16]; if (sscanf(v2, "%15s %15s", m, l) == 2) snprintf(v2, sizeof v2, "CPU máx. 1020 MHz · GPU %s, limite %s MHz", !strcmp(m, "dock") ? "na dock" : "portátil", l); }
    info_card(X0, y2, cw, ch, IC_CHIP, "PROCESSADOR", v, v2, -1);
    temp = file_long("/sys/class/thermal/thermal_zone0/temp", -1);
    { int chg, cap = battery(&chg); if (temp >= 0) snprintf(v, sizeof v, "%.1f °C", temp / 1000.0); else snprintf(v, sizeof v, "-"); snprintf(v2, sizeof v2, cap >= 0 ? "Bateria %d%%%s" : "Bateria -", cap, chg ? " · carregando" : ""); }
    info_card(X0 + cw + 20, y2, cw, ch, IC_SUN, "TEMPERATURA", v, v2, -1);
    up = file_long("/proc/uptime", 0); snprintf(v, sizeof v, "%ld h %02ld min", up / 3600, up / 60 % 60);
    snprintf(v2, sizeof v2, "Drivers carregados: %s", sgo_status("vendor_modules", st, sizeof st));
    info_card(X0 + 2 * (cw + 20), y2, cw, ch, IC_RESTART, "TEMPO LIGADO", v, v2, -1);
    snprintf(v, sizeof v, "%s", !strcmp(net_state, "conectado") ? net_ssid : !strcmp(net_state, "desligado") ? "Desligado" : !strcmp(net_state, "sem-wifi") ? "Sem adaptador" : "Desconectado");
    snprintf(v2, sizeof v2, "%s", net_ip[0] ? net_ip : "sem endereço IP");
    info_card(X0, y3, cw, 118, IC_WIFI, "WI-FI", v, 0, -1);
    snprintf(v, sizeof v, "%s", bt_conn[0] ? bt_conn : !bt_on() ? "Desligado" : !strcmp(bt_state, "sem-bt") ? "Sem controlador" : "Nenhum dispositivo");
    info_card(X0 + cw + 20, y3, cw, 118, IC_BT, "BLUETOOTH", v, 0, -1);
    snprintf(v, sizeof v, "%d dispositivo(s)", input_device_count());
    info_card(X0 + 2 * (cw + 20), y3, cw, 118, IC_PAD, "ENTRADA", v, 0, -1);
}

/* ---- settings: category list on the left, detail on the right ---- */
static int cfg_rows(void)
{
    switch (cat) {
    case CAT_WIFI: return 2 + n_nets;           /* toggle, search, networks */
    case CAT_BT: return 2 + n_bts;              /* toggle, search, devices */
    case CAT_SOUND: return 3;
    case CAT_SCREEN: return 4;
    case CAT_INPUT: return 1;
    case CAT_UPDATE: return 1;
    default: return 0;
    }
}
static float row_scroll;
static void row_bg(int x, int y, int w, int h, int f)
{
    if (f) { g_rrect_aa(x, y, w, h, 16, C_TURQ, 26); g_rrect_border_aa(x, y, w, h, 16, 2, C_TURQ, 255); }
    else g_rrect_aa(x, y, w, h, 16, 0xFFFFFFFFu, 8);
}
static void draw_config(void)
{
    const int LX = X0, LWD = 300, RX = X0 + LWD + 28, RW = LW - X0 - RX, RH = 66;
    int y;
    for (int i = 0; i < CAT_COUNT; ++i) {
        int yy = 112 + i * 64, f = cat == i;
        if (f) { g_rrect_aa(LX, yy, LWD, 54, 16, cat_focus ? 0xFFFFFFFFu : C_TURQ, cat_focus ? 14 : 34); if (!cat_focus && !modal) g_rrect_border_aa(LX, yy, LWD, 54, 16, 2, C_TURQ, 255); }
        icon(cat_icon[i], LX + 32, yy + 27, 22, f ? C_TURQ : C_DIM, 255);
        g_text(&font_m, LX + 62, yy + 14, cat_name[i], f ? C_TEXT : C_DIM);
        hit(LX, yy, LWD, 54, A_CAT, i);
    }
    g_fill(RX - 14, 112, 1, 500, 0xFF1A2629u);
    y = 112;
    int nr = cfg_rows();
    if (cat_row >= nr) cat_row = nr ? nr - 1 : 0;
    {   /* keep the focused row visible */
        float target = cat_focus && cat_row > 5 ? (float)((cat_row - 5) * (RH + 10)) : 0;
        row_scroll = approach(row_scroll, target, 0.3f);
    }
#define ROWY(i) (y + (i) * (RH + 10) - (int)row_scroll)
#define FOC(i) (cat_focus && cat_row == (i) && !modal)
    if (cat == CAT_WIFI) {
        char st[160];
        int on = wifi_on();
        row_bg(RX, ROWY(0), RW, RH, FOC(0));
        icon(IC_WIFI, RX + 34, ROWY(0) + RH / 2, 24, C_TURQ, 255);
        g_text(&font_m, RX + 64, ROWY(0) + 10, "Wi-Fi", C_TEXT);
        if (!on) snprintf(st, sizeof st, "Desligado");
        else if (!strcmp(net_state, "conectado")) snprintf(st, sizeof st, "Conectado a %s · %s", net_ssid, net_ip);
        else if (!strcmp(net_state, "conectando")) snprintf(st, sizeof st, "Conectando a %s...", net_ssid);
        else if (!strcmp(net_state, "sem-wifi")) snprintf(st, sizeof st, "Adaptador Wi-Fi não encontrado (veja rhos/logs)");
        else if (!strcmp(net_state, "pausado")) snprintf(st, sizeof st, "Em uso por um app da Loja");
        else if (!strcmp(net_state, "-")) snprintf(st, sizeof st, "Serviço de rede iniciando...");
        else snprintf(st, sizeof st, "Desconectado · escolha uma rede abaixo");
        g_text_fit(&font_xs, RX + 64, ROWY(0) + 38, RW - 170, st, !strcmp(net_state, "conectado") ? C_OK : C_DIM);
        toggle(RX + RW - 82, ROWY(0) + 18, on, 0);
        hit(RX, ROWY(0), RW, RH, A_ROW, 0);
        row_bg(RX, ROWY(1), RW, RH, FOC(1));
        icon(IC_REFRESH, RX + 34, ROWY(1) + RH / 2, 22, C_DIM, 255);
        g_text(&font_m, RX + 64, ROWY(1) + 20, "Procurar redes", on ? C_TEXT : C_FAINT);
        hit(RX, ROWY(1), RW, RH, A_ROW, 1);
        if (on && !n_nets) g_text(&font_s, RX + 8, ROWY(2) + 20, "Nenhuma rede encontrada ainda.", C_FAINT);
        for (int i = 0; i < n_nets; ++i) {
            int ry = ROWY(2 + i), cur = !strcmp(net_state, "conectado") && !strcmp(nets[i].ssid, net_ssid);
            if (ry < 100 || ry > LH - 90) continue;
            row_bg(RX, ry, RW, RH, FOC(2 + i));
            wifi_glyph(RX + 34, ry + 22, bars(nets[i].dbm), cur ? C_TURQ : C_TEXT, 0xFF33464Au);
            g_text_fit(&font_m, RX + 64, ry + 10, RW - 260, nets[i].ssid, C_TEXT);
            g_text(&font_xs, RX + 64, ry + 38, cur ? "Conectado" : nets[i].saved ? "Salva" : nets[i].secure ? "Protegida" : "Aberta", cur ? C_OK : C_DIM);
            if (nets[i].secure) icon(IC_LOCK, RX + RW - 40, ry + RH / 2, 18, C_DIM, 255);
            hit(RX, ry, RW, RH, A_ROW, 2 + i);
        }
    } else if (cat == CAT_BT) {
        char st[160];
        int on = bt_on();
        row_bg(RX, ROWY(0), RW, RH, FOC(0));
        icon(IC_BT, RX + 34, ROWY(0) + RH / 2, 24, C_TURQ, 255);
        g_text(&font_m, RX + 64, ROWY(0) + 10, "Bluetooth", C_TEXT);
        if (access("/sgo/sd/rhos/bluetooth-teste", F_OK) && !getenv("SGO_FAKE_BT")) snprintf(st, sizeof st, "Em desenvolvimento: chega em uma próxima versão do RhOS");
        else if (!on) snprintf(st, sizeof st, "Desligado");
        else if (!strcmp(bt_state, "sem-bt")) snprintf(st, sizeof st, "Controlador iniciando... (log em rhos/logs/bluetooth-hci.log)");
        else if (!strcmp(bt_state, "procurando")) snprintf(st, sizeof st, "Procurando... controles em modo de pareamento entram sozinhos");
        else if (bt_conn[0]) snprintf(st, sizeof st, "Conectado: %s", bt_conn);
        else if (!strcmp(bt_state, "-") || !strcmp(bt_state, "iniciando")) snprintf(st, sizeof st, "Serviço Bluetooth iniciando...");
        else snprintf(st, sizeof st, "Ligado · nenhum dispositivo conectado");
        g_text_fit(&font_xs, RX + 64, ROWY(0) + 38, RW - 170, st, bt_conn[0] ? C_OK : C_DIM);
        toggle(RX + RW - 82, ROWY(0) + 18, on, 0);
        hit(RX, ROWY(0), RW, RH, A_ROW, 0);
        row_bg(RX, ROWY(1), RW, RH, FOC(1));
        icon(IC_REFRESH, RX + 34, ROWY(1) + RH / 2, 22, C_DIM, 255);
        g_text(&font_m, RX + 64, ROWY(1) + 10, "Procurar dispositivos", on ? C_TEXT : C_FAINT);
        g_text(&font_xs, RX + 64, ROWY(1) + 38, "Joy-Con: segure o botão de sincronização · fones: modo de pareamento", C_FAINT);
        hit(RX, ROWY(1), RW, RH, A_ROW, 1);
        for (int i = 0; i < n_bts; ++i) {
            int ry = ROWY(2 + i), ic = !strcmp(bts[i].kind, "controle") ? IC_PAD : !strcmp(bts[i].kind, "fone") ? IC_HEADPHONES : !strcmp(bts[i].kind, "teclado") ? IC_KEYBOARD : !strcmp(bts[i].kind, "mouse") ? IC_MOUSE : IC_BT;
            if (ry < 100 || ry > LH - 90) continue;
            row_bg(RX, ry, RW, RH, FOC(2 + i));
            icon(ic, RX + 34, ry + RH / 2, 24, bts[i].connected ? C_TURQ : C_TEXT, 255);
            g_text_fit(&font_m, RX + 64, ry + 10, RW - 260, bts[i].name, C_TEXT);
            g_text(&font_xs, RX + 64, ry + 38, bts[i].connected ? "Conectado" : bts[i].paired ? "Pareado · A para conectar" : "Novo · A para parear", bts[i].connected ? C_OK : C_DIM);
            hit(RX, ry, RW, RH, A_ROW, 2 + i);
        }
    } else if (cat == CAT_SOUND) {
        if (vol_level < 0) vol_read();
        row_bg(RX, ROWY(0), RW, RH, FOC(0));
        icon(vol_level == 0 ? IC_MUTE : IC_SPEAKER, RX + 34, ROWY(0) + RH / 2, 24, C_TURQ, 255);
        g_text(&font_m, RX + 64, ROWY(0) + 10, "Volume", C_TEXT);
        g_text(&font_xs, RX + 64, ROWY(0) + 38, vol_hp ? "Saída: fone de ouvido" : "Saída: alto-falante · VOL +/- também ajustam", C_DIM);
        slider(RX + RW - 340, ROWY(0) + 30, 280, vol_level < 0 ? 0 : vol_level * 100 / VOL_STEPS, FOC(0));
        hit(RX, ROWY(0), RW, RH, A_ROW, 0);
        row_bg(RX, ROWY(1), RW, RH, FOC(1));
        icon(IC_PLAY, RX + 34, ROWY(1) + RH / 2, 20, C_DIM, 255);
        g_text(&font_m, RX + 64, ROWY(1) + 20, "Sons da interface", C_TEXT);
        toggle(RX + RW - 82, ROWY(1) + 18, sounds_on, 0);
        hit(RX, ROWY(1), RW, RH, A_ROW, 1);
        row_bg(RX, ROWY(2), RW, RH, FOC(2));
        icon(IC_SPEAKER, RX + 34, ROWY(2) + RH / 2, 20, C_DIM, 255);
        g_text(&font_m, RX + 64, ROWY(2) + 20, "Volume dos sons da interface", sounds_on ? C_TEXT : C_FAINT);
        slider(RX + RW - 340, ROWY(2) + 30, 280, sfx_vol, FOC(2));
        hit(RX, ROWY(2), RW, RH, A_ROW, 2);
    } else if (cat == CAT_SCREEN) {
        static const char *rn[] = { "0°", "90°", "180°", "270° (padrão)" };
        row_bg(RX, ROWY(0), RW, RH, FOC(0));
        icon(IC_SUN, RX + 34, ROWY(0) + RH / 2, 24, C_TURQ, 255);
        g_text(&font_m, RX + 64, ROWY(0) + 20, "Brilho", C_TEXT);
        if (bright_max > 0) slider(RX + RW - 340, ROWY(0) + 30, 280, brightness * 100 / bright_max, FOC(0)); else g_text(&font_s, RX + RW - 160, ROWY(0) + 22, "indisponível", C_WARN);
        hit(RX, ROWY(0), RW, RH, A_ROW, 0);
        row_bg(RX, ROWY(1), RW, RH, FOC(1));
        icon(IC_SCREEN, RX + 34, ROWY(1) + RH / 2, 22, C_DIM, 255);
        g_text(&font_m, RX + 64, ROWY(1) + 20, "Rotação da tela", C_TEXT);
        g_text(&font_m, RX + RW - 30 - g_textw(&font_m, rn[gfx_rotation()]), ROWY(1) + 20, rn[gfx_rotation()], C_TURQ);
        hit(RX, ROWY(1), RW, RH, A_ROW, 1);
        row_bg(RX, ROWY(2), RW, RH, FOC(2));
        icon(IC_REFRESH, RX + 34, ROWY(2) + RH / 2, 22, C_DIM, 255);
        g_text(&font_m, RX + 64, ROWY(2) + 20, "Animações", C_TEXT);
        toggle(RX + RW - 82, ROWY(2) + 18, anim_on, 0);
        hit(RX, ROWY(2), RW, RH, A_ROW, 2);
        row_bg(RX, ROWY(3), RW, RH, FOC(3));
        icon(IC_MOON, RX + 34, ROWY(3) + RH / 2, 22, C_DIM, 255);
        g_text(&font_m, RX + 64, ROWY(3) + 20, "Suspender agora", C_TEXT);
        hit(RX, ROWY(3), RW, RH, A_ROW, 3);
    } else if (cat == CAT_INPUT) {
        static const char *tn[] = { "Automático", "0°", "90°", "180°", "270°" };
        row_bg(RX, ROWY(0), RW, RH, FOC(0));
        icon(IC_PAD, RX + 34, ROWY(0) + RH / 2, 24, C_TURQ, 255);
        g_text(&font_m, RX + 64, ROWY(0) + 20, "Orientação do toque", C_TEXT);
        g_text(&font_m, RX + RW - 30 - g_textw(&font_m, tn[touch_cfg + 1]), ROWY(0) + 20, tn[touch_cfg + 1], C_TURQ);
        hit(RX, ROWY(0), RW, RH, A_ROW, 0);
        g_text(&font_s, RX + 8, ROWY(1) + 10, "Joy-Con nos trilhos funcionam direto. Soltos: Configurações > Bluetooth > Procurar", C_DIM);
        g_text(&font_s, RX + 8, ROWY(1) + 36, "e segure o botão de sincronização do Joy-Con (sem dump do Hekate).", C_DIM);
        { char b[120]; snprintf(b, sizeof b, "%d dispositivo(s) de entrada: %s", input_device_count(), input_device_count() ? input_device_name(0) : "-"); g_text_fit(&font_xs, RX + 8, ROWY(1) + 72, RW - 16, b, C_FAINT); }
    } else if (cat == CAT_UPDATE) {
        char st[160];
        row_bg(RX, ROWY(0), RW, RH, FOC(0));
        icon(IC_UPDATE, RX + 34, ROWY(0) + RH / 2, 24, C_TURQ, 255);
        g_text(&font_m, RX + 64, ROWY(0) + 10, "Componentes de jogos", C_TEXT);
        upd_state(st, sizeof st);
        g_text_fit(&font_xs, RX + 64, ROWY(0) + 38, RW - 120, st, C_DIM);
        g_text(&font_m, RX + RW - 40, ROWY(0) + 20, ">", C_DIM);
        hit(RX, ROWY(0), RW, RH, A_ROW, 0);
        g_text(&font_s, RX + 8, ROWY(1) + 10, "Cada versão é instalada ao lado da anterior e pode ser revertida.", C_DIM);
    } else {
        char v[200], st[64];
        struct utsname u;
        uname(&u);
        logo_mark(RX + 46, y + 46, 30, 255);
        g_text(&font_t, RX + 96, y + 18, OS_NAME " " SGO_VERSION, C_TEXT);
        g_text(&font_s, RX + 98, y + 66, OS_LONG " · sistema próprio para o Nintendo Switch OLED", C_DIM);
        (void)st;
        snprintf(v, sizeof v, "Kernel %s (LineageOS 22.2 nx, oficial) + módulos RhOS: Bluetooth (vhci) e binfmt_misc", u.release);
        g_text_fit(&font_s, RX + 8, y + 130, RW - 16, v, C_DIM);
        g_text_fit(&font_s, RX + 8, y + 160, RW - 16, "Android: LineageOS 22.2 + Play Store em contêiner · Steam: Proton ARM/x86, Wine, Box64, DXVK", C_DIM);
        g_text_fit(&font_s, RX + 8, y + 190, RW - 16, "Horizon, NAND e Hekate não são modificados. CPU, GPU e RAM nos limites de fábrica.", C_DIM);
        g_text_fit(&font_s, RX + 8, y + 220, RW - 16, "Diagnóstico: os logs ficam no cartão em rhos/logs.", C_FAINT);
        g_text_fit(&font_xs, RX + 8, y + 270, RW - 16, "Fonte da interface: Ubuntu Sans (Ubuntu Font Licence). Sons e arte: gerados pelo RhOS.", C_FAINT);
    }
#undef ROWY
#undef FOC
}

static void draw_power(void)
{
    static const char *lab[] = { "Suspender", "Reiniciar", "Desligar" };
    static const int ic[] = { IC_MOON, IC_RESTART, IC_POWER };
    int bw = 260, bh = 240, gap = 40, x0 = (LW - 3 * bw - 2 * gap) / 2, y = 190;
    for (int i = 0; i < 3; ++i) {
        int x = x0 + i * (bw + gap), f = sel[P_POWER] == i && !modal;
        uint32_t c = i == 2 ? C_BAD : C_TURQ;
        if (f) g_glow(x, y, bw, bh, 28, c, 14, 60);
        glass(x, y, bw, bh, 28, f ? 24 : 10);
        if (f) g_rrect_border_aa(x - 5, y - 5, bw + 10, bh + 10, 33, 3, c, 255);
        g_circle_aa(x + bw / 2, y + 96, 48, c, f ? 40 : 18);
        icon(ic[i], x + bw / 2, y + 96, 50, f ? c : C_TEXT, 255);
        g_text_center(&font_l, x, y + 170, bw, lab[i], C_TEXT);
        hit(x, y, bw, bh, A_ITEM, i);
    }
    g_text_center(&font_s, 0, 480, LW, "Suspender mantém tudo aberto: aperte POWER para acordar.", C_FAINT);
    g_text_center(&font_s, 0, 506, LW, "Se o console travar, segure POWER por 12 segundos.", C_FAINT);
}

/* ==================== modals ==================== */
static char kb_text[72], kb_ssid[96];
static int kb_row, kb_col, kb_layer, kb_show;
static int kb_mode;                     /* on-screen keyboard: 0 Wi-Fi password, 1 Loja search */
static void open_modal(int m, int item);
static const char *kb_rows[3][4] = {
    { "1234567890", "qwertyuiop", "asdfghjkl@", "zxcvbnm-_." },
    { "1234567890", "QWERTYUIOP", "ASDFGHJKL@", "ZXCVBNM-_." },
    { "1234567890", "!#$%&*()+=", "/\\?:;'\"<>|", "[]{}~^`,.!" },
};
#define KB_SPECIAL 4         /* row 4: shift, 123, space, delete, ok */
static int kb_cols(int r) { return r < 4 ? 10 : 5; }
static void kb_key(int r, int c)
{
    size_t n = strlen(kb_text);
    if (r < 4) { if (n + 1 < sizeof kb_text) { kb_text[n] = kb_rows[kb_layer][r][c]; kb_text[n + 1] = 0; } if (kb_layer == 1 && r > 0) kb_layer = 0; snd(SFX_NAV); return; }
    switch (c) {
    case 0: kb_layer = kb_layer == 1 ? 0 : 1; snd(SFX_TAB); break;
    case 1: kb_layer = kb_layer == 2 ? 0 : 2; snd(SFX_TAB); break;
    case 2: if (n + 1 < sizeof kb_text) { kb_text[n] = ' '; kb_text[n + 1] = 0; } snd(SFX_NAV); break;
    case 3: if (n) kb_text[n - 1] = 0; snd(SFX_BACK); break;
    case 4:
        modal = M_NONE;
        if (kb_mode == 1) {      /* Loja search */
            if (!kb_text[0]) { snd(SFX_BACK); break; }
            snd(SFX_CONFIRM);
            store_search(kb_text);
            break;
        }
        if (kb_mode == 2) {      /* Steam library search (empty = all games) */
            snprintf(steam_filter, sizeof steam_filter, "%s", kb_text);
            steam_filter_apply(); sel[P_STEAM] = 0; grid_scroll[P_STEAM] = 0;
            snd(SFX_CONFIRM);
            break;
        }
        net_cmd("request", kb_ssid, kb_text);
        set_toast("Conectando a %s...", kb_ssid); snd(SFX_CONFIRM);
        memset(kb_text, 0, sizeof kb_text);
        break;
    }
}
static void kb_open(int mode)
{
    kb_mode = mode; kb_row = 1; kb_col = 0; kb_layer = 0;
    kb_show = mode != 0;                              /* search text is visible, a password is not */
    memset(kb_text, 0, sizeof kb_text);
    if (mode == 1) snprintf(kb_text, sizeof kb_text, "%s", store_query);
    if (mode == 2) snprintf(kb_text, sizeof kb_text, "%s", steam_filter);
    open_modal(M_KEYBOARD, 0); snd(SFX_CONFIRM);
}
static void draw_keyboard(int x, int y, int w, int h)
{
    char shown[80];
    size_t n = strlen(kb_text);
    (void)h;
    g_text(&font_l, x + 34, y + 26, kb_mode == 1 ? "Buscar na Loja" : kb_mode == 2 ? "Buscar na biblioteca Steam" : "Senha do Wi-Fi", C_TEXT);
    g_text_fit(&font_s, x + 36, y + 66, w - 72, kb_mode == 1 ? "Nome do app ou jogo (Google Play)" : kb_mode == 2 ? "Parte do nome do jogo (vazio mostra todos)" : kb_ssid, C_DIM);
    g_rrect_aa(x + 32, y + 100, w - 64, 58, 14, 0xFF000000u, 180);
    g_rrect_border_aa(x + 32, y + 100, w - 64, 58, 14, 2, C_TURQ, 200);
    if (kb_show) snprintf(shown, sizeof shown, "%s", kb_text);
    else { size_t i; for (i = 0; i < n && i < 70; ++i) shown[i] = '*'; shown[i] = 0; }
    {   int tw = g_textw(&font_m, shown), tx = x + 52;
        if (tw > w - 140) tx -= tw - (w - 140);
        g_text(&font_m, tx, y + 116, shown, C_TEXT);
        if ((now_ms() / 500) % 2) g_fill(tx + tw + 2, y + 114, 2, 30, C_TURQ);
        animating = 1; }
    if (kb_mode == 0) { icon(kb_show ? IC_SCREEN : IC_LOCK, x + w - 64, y + 129, 20, C_DIM, 255); hit(x + w - 90, y + 100, 58, 58, A_KEY, 999); }
    {
        int kw = 64, kh = 54, gap = 8, kx0 = x + (w - (10 * kw + 9 * gap)) / 2, ky0 = y + 182;
        for (int r = 0; r < 5; ++r)
            for (int c = 0; c < kb_cols(r); ++c) {
                int kx, kwid = kw, f = kb_row == r && kb_col == c;
                char lab[16];
                if (r < 4) { kx = kx0 + c * (kw + gap); lab[0] = kb_rows[kb_layer][r][c]; lab[1] = 0; }
                else {
                    static const int sw[] = { 2, 2, 3, 2, 1 };      /* widths in key units for: shift, 123, space, del, ok */
                    int u = 0;
                    for (int k = 0; k < c; ++k) u += sw[k];
                    kx = kx0 + u * (kw + gap); kwid = sw[c] * kw + (sw[c] - 1) * gap;
                    static const char *names[] = { "Maiús.", "?123", "espaço", "apagar", "OK" };
                    snprintf(lab, sizeof lab, "%s", c == 0 && kb_layer == 1 ? "minús." : c == 1 && kb_layer == 2 ? "abc" : names[c]);
                }
                int ky = ky0 + r * (kh + gap);
                if (f) { g_glow(kx, ky, kwid, kh, 12, C_TURQ, 8, 60); g_rrect_aa(kx, ky, kwid, kh, 12, C_TURQ, 255); }
                else g_rrect_aa(kx, ky, kwid, kh, 12, (r == 4 && c == 4) ? C_TURQ_D : 0xFFFFFFFFu, (r == 4 && c == 4) ? 255 : 16);
                g_text_center(r < 4 ? &font_m : &font_s, kx, ky + (kh - (r < 4 ? font_m.height : font_s.height)) / 2, kwid, lab, f ? 0xFF041615u : C_TEXT);
                hit(kx, ky, kwid, kh, A_KEY, r * 16 + c);
            }
    }
}

/* quick panel: slides in from the right */
enum { Q_WIFI, Q_BT, Q_VOL, Q_BRIGHT, Q_SLEEP, Q_POWER, Q_COUNT };
static int quick_row;
static void draw_quick(void)
{
    int a = ease(quick_t0, 220), w = 440, x = LW - w - 24 + (255 - a) * 60 / 255, y = 24, h = LH - 48;
    char b[120];
    g_blend(0, 0, LW, LH, 0xFF000000u, 120 * a / 255);
    g_rrect_aa(x + 6, y + 10, w, h, 30, 0xFF000000u, 120);
    g_rrect_aa(x, y, w, h, 30, 0xFF0D1517u, 255);
    g_rrect_border_aa(x, y, w, h, 30, 1, 0xFF233337u, 255);
    {   time_t now = time(0); struct tm tm; char t[32], d[64];
        static const char *wd[] = { "domingo", "segunda", "terça", "quarta", "quinta", "sexta", "sábado" };
        static const char *mo[] = { "jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez" };
        localtime_r(&now, &tm); strftime(t, sizeof t, "%H:%M", &tm);
        snprintf(d, sizeof d, "%s, %d de %s", wd[tm.tm_wday], tm.tm_mday, mo[tm.tm_mon]);
        g_text(&font_xl, x + 30, y + 22, tm.tm_year + 1900 >= 2024 ? t : "--:--", C_TEXT);
        g_text(&font_s, x + 34, y + 88, tm.tm_year + 1900 >= 2024 ? d : "relógio não ajustado", C_DIM);
        int chg, cap = battery(&chg);
        if (cap >= 0) { snprintf(b, sizeof b, "%d%%%s", cap, chg ? " · carregando" : ""); g_text(&font_s, x + w - 34 - g_textw(&font_s, b), y + 50, b, chg ? C_OK : C_DIM); } }
    {   /* two big toggles */
        int tw = (w - 60 - 16) / 2, ty = y + 130, th = 112;
        for (int i = 0; i < 2; ++i) {
            int tx = x + 30 + i * (tw + 16), on = i == 0 ? wifi_on() : bt_on(), f = quick_row == i;
            if (on) g_rrect_aa(tx, ty, tw, th, 22, C_TURQ, 255); else g_rrect_aa(tx, ty, tw, th, 22, 0xFFFFFFFFu, 16);
            if (f) g_rrect_border_aa(tx - 5, ty - 5, tw + 10, th + 10, 27, 3, on ? C_TEXT : C_TURQ, 255);
            icon(i == 0 ? IC_WIFI : IC_BT, tx + 32, ty + 34, 26, on ? 0xFF041615u : C_TEXT, 255);
            g_text(&font_m, tx + 20, ty + 60, i == 0 ? "Wi-Fi" : "Bluetooth", on ? 0xFF041615u : C_TEXT);
            if (i == 0) snprintf(b, sizeof b, "%s", !on ? "Desligado" : !strcmp(net_state, "conectado") ? net_ssid : !strcmp(net_state, "sem-wifi") ? "Sem adaptador" : "Sem conexão");
            else snprintf(b, sizeof b, "%s", !on ? "Desligado" : bt_conn[0] ? bt_conn : !strcmp(bt_state, "sem-bt") ? "Iniciando" : "Ligado");
            g_text_fit(&font_xs, tx + 20, ty + 86, tw - 30, b, on ? 0xFF0A3A36u : C_DIM);
            hit(tx, ty, tw, th, A_QUICK, i);
        }
    }
    {   /* sliders */
        int sy = y + 280;
        if (vol_level < 0) vol_read();
        for (int i = 0; i < 2; ++i) {
            int ry = sy + i * 76, f = quick_row == Q_VOL + i, pct = i == 0 ? (vol_level < 0 ? 0 : vol_level * 100 / VOL_STEPS) : (bright_max > 0 ? brightness * 100 / bright_max : 0);
            if (f) g_rrect_aa(x + 18, ry - 8, w - 36, 64, 18, C_TURQ, 22);
            icon(i == 0 ? (vol_level == 0 ? IC_MUTE : IC_SPEAKER) : IC_SUN, x + 48, ry + 24, 24, f ? C_TURQ : C_TEXT, 255);
            slider(x + 84, ry + 20, w - 150, pct, f);
            hit(x + 18, ry - 8, w - 36, 64, A_QUICK, Q_VOL + i);
        }
    }
    {   /* actions */
        int by = y + h - 150, bw = (w - 60 - 16) / 2;
        pill(x + 30, by, bw, 54, "Suspender", quick_row == Q_SLEEP, 0, IC_MOON); hit(x + 30, by, bw, 54, A_QUICK, Q_SLEEP);
        pill(x + 30 + bw + 16, by, bw, 54, "Energia", quick_row == Q_POWER, 0, IC_POWER); hit(x + 30 + bw + 16, by, bw, 54, A_QUICK, Q_POWER);
        g_text_center(&font_xs, x, by + 78, w, "Configurações completas: aba Configurações", C_FAINT);
    }
}

static void draw_modal(void)
{
    char b[300], sz[32];
    int a = ease(modal_t0, 200), x = 260, w = 760, h = modal == M_KEYBOARD ? 560 : 440, y = (LH - h) / 2 + (255 - a) / 10;
    if (modal == M_QUICK) { n_hits = 0; draw_quick(); return; }
    g_blend(0, 0, LW, LH, 0xFF000000u, 165 * a / 255);
    n_hits = 0;
    if (modal == M_KEYBOARD) { x = 180; w = 920; }
    if (modal == M_GAME) { x = 56; w = LW - 112; h = LH - 120; y = 60 + (255 - a) / 10; }   /* game page: almost full screen */
    g_rrect_aa(x + 8, y + 14, w, h, 30, 0xFF000000u, 140);
    g_rrect_aa(x, y, w, h, 30, 0xFF0F181Au, 255);
    g_rrect_border_aa(x, y, w, h, 30, 1, 0xFF233337u, 255);
    if (modal == M_KEYBOARD) { draw_keyboard(x, y, w, h); return; }
    if (modal == M_APP) {
        SgoApp *ap = &apps[modal_item];
        tile(x + 36, y + 36, 156, ap->id, ap->name, 0, 1.0f);
        g_text_fit(&font_l, x + 222, y + 44, w - 260, ap->name, C_TEXT);
        if (is_rt(ap)) { snprintf(b, sizeof b, "Linux ARM64 · runtime %s", ap->dir + 3); g_text(&font_s, x + 224, y + 92, b, C_TURQ); }
        else { human(ap->bytes, sz, sizeof sz); snprintf(b, sizeof b, "Versão %s · %s", ap->version, sz); g_text(&font_s, x + 224, y + 92, b, C_DIM); }
        g_text_fit(&font_xs, x + 224, y + 124, w - 260, is_rt(ap) ? ap->entry : ap->perms[0] ? ap->perms : "sem permissões especiais", C_FAINT);
        pill(x + 36, y + h - 96, 330, 60, "Jogar", modal_sel == 0, 0, IC_PLAY); hit(x + 36, y + h - 96, 330, 60, A_MODAL_BTN, 0);
        pill(x + w - 366, y + h - 96, 330, 60, is_rt(ap) ? "Fechar" : "Desinstalar", modal_sel == 1, !is_rt(ap), -1); hit(x + w - 366, y + h - 96, 330, 60, A_MODAL_BTN, 1);
    } else if (modal == M_PKG) {
        Avail *av = &avail[modal_item];
        tile(x + 36, y + 36, 156, av->id, av->name, 0, 1.0f);
        g_text_fit(&font_l, x + 222, y + 44, w - 260, av->name, C_TEXT);
        human(av->bytes, sz, sizeof sz);
        snprintf(b, sizeof b, "Versão %s · %s", av->version, sz); g_text(&font_s, x + 224, y + 92, b, C_DIM);
        g_text(&font_xs, x + 224, y + 124, "Integridade verificada (ZIP, CRC e SHA-256 de cada arquivo).", C_OK);
        pill(x + 36, y + h - 96, 330, 60, "Instalar", modal_sel == 0, 0, IC_DOWNLOAD); hit(x + 36, y + h - 96, 330, 60, A_MODAL_BTN, 0);
        pill(x + w - 366, y + h - 96, 330, 60, "Cancelar", modal_sel == 1, 0, -1); hit(x + w - 366, y + h - 96, 330, 60, A_MODAL_BTN, 1);
    } else if (modal == M_GAME) {
        /* 2.6: the game page - artwork, store description, details, download state (with the reason it stopped) */
        Game *g = &games[modal_item];
        int inst = game_installed(g->appid), pr = game_progress(g->appid), dl = game_downloading(g->appid), cx = x + 380, cw = w - 416, ly;
        char key[32], st[160] = "", line[400] = "";
        if (det_app != g->appid) details_want(g->appid);
        if (!dl) game_status(g->appid, st, sizeof st);
        snprintf(key, sizeof key, "steam:%u", g->appid);
        tile(x + 36, y + 36, 310, key, g->name, 0, 1.0f);
        g_text_fit(&font_l, cx, y + 36, cw, g->name, C_TEXT);
        if (g->dev[0]) snprintf(line, sizeof line, "%s", g->dev);
        if (det[3][0] && strcmp(det[3], g->dev)) snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", line[0] ? " · " : "", det[3]);
        if (det[2][0] || g->year[0]) snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", line[0] ? " · " : "", det[2][0] ? det[2] : g->year);
        if (line[0]) g_text_fit(&font_s, cx, y + 86, cw, line, C_DIM);
        if (det[1][0]) g_text_fit(&font_s, cx, y + 112, cw, det[1], C_TURQ);
        if (det[0][0]) wrap_text(&font_s, cx, y + 148, cw, det[0], C_TEXT, 5, 27);
        else g_text_fit(&font_s, cx, y + 148, cw, detail_job > 0 ? "Carregando a descrição da loja Steam..." : "Sem descrição da loja (precisa de internet).", C_FAINT);
        line[0] = 0;   /* facts: version, controller, reviews, metacritic, disk */
        snprintf(line, sizeof line, "%s", g->lin[0] ? "versão Linux (Box64)" : "versão Windows (Proton)");
        if (g->ctrl[0]) snprintf(line + strlen(line), sizeof line - strlen(line), " · %s", !strcmp(g->ctrl, "full") ? "controle completo" : "controle parcial");
        if (g->review[0]) snprintf(line + strlen(line), sizeof line - strlen(line), " · %s%% de análises positivas", g->review);
        if (det[4][0]) snprintf(line + strlen(line), sizeof line - strlen(line), " · Metacritic %s", det[4]);
        if (det[5][0]) { human(atoll(det[5]) * 1048576LL, sz, sizeof sz); snprintf(line + strlen(line), sizeof line - strlen(line), " · precisa de ~%s", sz); }
        g_text_fit(&font_xs, cx, y + 296, cw, line, C_DIM);
        ly = y + 340;
        if (inst) g_text(&font_m, cx, ly, "Pronto para jogar", C_OK);
        else if (dl || st[0]) {      /* the bar always stays: downloading, paused or stopped (with the reason) */
            int c = dl ? C_TURQ : !strcmp(st, "pausado") ? C_WARN : C_BAD;
            if (pr < 0) pr = 0;
            if (pr > 99) pr = 99;
            if (dl) snprintf(b, sizeof b, "Baixando: %d%%", pr);
            else if (!strcmp(st, "pausado")) snprintf(b, sizeof b, "Pausado em %d%%", pr);
            else snprintf(b, sizeof b, "Parado em %d%%: %s", pr, !strncmp(st, "erro: ", 6) ? st + 6 : st);
            g_text_fit(&font_m, cx, ly, cw, b, (uint32_t)c);
            bar(cx, ly + 40, cw, 10, pr, (uint32_t)c);
            if (dl) animating = 1;
        } else g_text(&font_m, cx, ly, "Não instalado", C_DIM);
        {
            const char *l0 = inst ? "Jogar" : dl ? "Pausar" : st[0] ? "Retomar" : "Instalar";
            const char *l1 = inst ? "Desinstalar" : (st[0] || dl || pr >= 0) ? "Apagar download" : "Fechar";
            pill(x + 36, y + h - 96, 330, 60, l0, modal_sel == 0, 0, inst ? IC_PLAY : IC_DOWNLOAD); hit(x + 36, y + h - 96, 330, 60, A_MODAL_BTN, 0);
            pill(x + w - 366, y + h - 96, 330, 60, l1, modal_sel == 1, strcmp(l1, "Fechar") != 0, -1); hit(x + w - 366, y + h - 96, 330, 60, A_MODAL_BTN, 1);
        }
    } else if (modal == M_STORE && modal_item < n_droid) {
        char pkg[128], title[96], dev[80], key[140], line[240] = "";
        int inst, pr, dl, pend;
        StoreApp *sa = droid[modal_item].res >= 0 ? &sres[droid[modal_item].res] : 0;
        store_item(modal_item, pkg, sizeof pkg, title, sizeof title, dev, sizeof dev);
        inst = droid_installed(pkg); dl = store_downloading(pkg); pr = dl ? store_progress(pkg) : -1; pend = !inst && store_has("pending", pkg);
        snprintf(key, sizeof key, "play:%s", pkg);
        tile(x + 36, y + 36, 156, key, title, 0, 1.0f);
        g_text_fit(&font_l, x + 222, y + 44, w - 260, title, C_TEXT);
        g_text_fit(&font_s, x + 224, y + 92, w - 260, dev[0] ? dev : pkg, C_DIM);
        if (sa) {   /* Google Play details: rating, downloads, size, price */
            if (sa->rating[0]) snprintf(line, sizeof line, "%s estrelas", sa->rating);
            if (sa->dl[0]) snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s downloads", line[0] ? " · " : "", sa->dl);
            if (sa->size > 0) { human(sa->size, sz, sizeof sz); snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", line[0] ? " · " : "", sz); }
            if (sa->price[0]) snprintf(line + strlen(line), sizeof line - strlen(line), "%s%s", line[0] ? " · " : "", sa->price);
            if (line[0]) g_text_fit(&font_s, x + 224, y + 120, w - 260, line, C_DIM);
        }
        if (dl && pr >= 0) { snprintf(b, sizeof b, "Baixando: %d%%", pr); g_text(&font_m, x + 224, y + 156, b, C_TURQ); bar(x + 224, y + 194, w - 270, 8, pr, C_TURQ); animating = 1; }
        else if (dl) { g_text(&font_m, x + 224, y + 156, "Preparando o download...", C_TURQ); animating = 1; }
        else g_text(&font_m, x + 224, y + 156, inst ? "Instalado" : pend ? "Baixado: pronto para instalar" : "Não instalado", inst ? C_OK : pend ? C_WARN : C_DIM);
        g_text_fit(&font_xs, x + 36, y + 232, w - 72, inst ? "Abre direto, sem a tela do Android. Para voltar ao RhOS: HOME." :
                   "Download direto do Google Play com a sua conta. A instalação é automática (tela de carregamento do RhOS).", C_FAINT);
        pill(x + 36, y + h - 96, 330, 60, inst ? "Abrir" : dl ? "Baixando..." : pend ? "Instalar agora" : "Instalar", modal_sel == 0, 0, inst ? IC_PLAY : IC_DOWNLOAD); hit(x + 36, y + h - 96, 330, 60, A_MODAL_BTN, 0);
        pill(x + w - 366, y + h - 96, 330, 60, inst ? "Desinstalar" : "Fechar", modal_sel == 1, inst, -1); hit(x + w - 366, y + h - 96, 330, 60, A_MODAL_BTN, 1);
    } else if (modal == M_CERT) {
        char id[40] = "?";
        gsf_id(id, sizeof id);
        draw_qr_text(x + 32, y + 32, 250, "https://www.google.com/android/uncertified");
        g_text(&font_l, x + 310, y + 34, "Liberar a Play Store", C_TEXT);
        g_text(&font_s, x + 312, y + 82, "1. Escaneie o QR com o celular (conta Google).", C_DIM);
        g_text(&font_s, x + 312, y + 108, "2. Informe o ID abaixo e confirme.", C_DIM);
        g_text(&font_s, x + 312, y + 134, "3. Aguarde alguns minutos e abra a Play Store.", C_DIM);
        g_text(&font_xs, x + 312, y + 176, "ID DO DISPOSITIVO (GOOGLE SERVICES)", C_FAINT);
        g_text(g_textw(&font_l, id) <= w - 340 ? &font_l : &font_m, x + 312, y + 198, id, C_TURQ);
        g_text(&font_xs, x + 32, y + 300, "Registro oficial do Google para aparelhos com LineageOS (sem alterações de certificação).", C_FAINT);
        pill(x + 32, y + h - 92, 330, 58, "Já registrei", modal_sel == 0, 0, IC_CHECK); hit(x + 32, y + h - 92, 330, 58, A_MODAL_BTN, 0);
        pill(x + w - 362, y + h - 92, 330, 58, "Fechar", modal_sel == 1, 0, -1); hit(x + w - 362, y + h - 92, 330, 58, A_MODAL_BTN, 1);
    } else if (modal == M_UPDATE) {
        char st[160];
        static const char *lab[] = { "Buscar", "Atualizar", "Voltar versão" };
        g_text(&font_l, x + 32, y + 28, "Atualizações", C_TEXT);
        upd_state(st, sizeof st);
        g_text_fit(&font_s, x + 34, y + 72, w - 68, st, upd_job > 0 ? C_TURQ : C_DIM);
        if (!n_upd) g_text(&font_s, x + 34, y + 130, "Toque em Buscar (precisa de Wi-Fi).", C_DIM);
        if (upd_row >= n_upd) upd_row = n_upd ? n_upd - 1 : 0;
        for (int i = 0; i < n_upd; ++i) {
            int ry = y + 110 + i * 64, on = i == upd_row;
            uint32_t c = !strcmp(upd[i].state, "disponivel") ? C_WARN : !strcmp(upd[i].state, "atual") ? C_OK : C_BAD;
            row_bg(x + 28, ry, w - 56, 56, on);
            g_text(&font_m, x + 48, ry + 6, comp_name(upd[i].comp), C_TEXT);
            snprintf(st, sizeof st, "em uso: %s", upd[i].cur);
            g_text_fit(&font_xs, x + 48, ry + 34, 380, st, C_DIM);
            snprintf(st, sizeof st, !strcmp(upd[i].state, "disponivel") ? "nova: %s" : !strcmp(upd[i].state, "atual") ? "atualizado" : "sem resposta", upd[i].latest);
            g_text_fit(&font_s, x + 460, ry + 18, w - 500, st, c);
            hit(x + 28, ry, w - 56, 56, A_ITEM, 100 + i);
        }
        for (int i = 0; i < 3; ++i) { int bw = (w - 64 - 24) / 3, bx = x + 32 + i * (bw + 12); pill(bx, y + h - 88, bw, 58, lab[i], modal_sel == i, i == 2, -1); hit(bx, y + h - 88, bw, 58, A_MODAL_BTN, i); }
        if (upd_job > 0) animating = 1;
    } else if (modal == M_POWER) {
        static const char *lab[] = { "Suspender", "Reiniciar", "Desligar", "Cancelar" };
        static const int ic[] = { IC_MOON, IC_RESTART, IC_POWER, IC_X };
        g_text_center(&font_l, x, y + 34, w, "Energia", C_TEXT);
        for (int i = 0; i < 4; ++i) { pill(x + 120, y + 96 + i * 76, w - 240, 60, lab[i], modal_sel == i, i == 2, ic[i]); hit(x + 120, y + 96 + i * 76, w - 240, 60, A_MODAL_BTN, i); }
    } else {
        const char *q = confirm_act == 0 ? "Reiniciar o console?" : confirm_act == 1 ? "Desligar o console?" : confirm_act == 3 ? "Desinstalar este jogo?" : confirm_act == 4 ? "Esquecer esta rede?" : confirm_act == 5 ? "Esquecer este dispositivo?" : confirm_act == 6 ? "Desinstalar este app e os dados dele?" : "Desinstalar este aplicativo?";
        g_text_center(&font_l, x, y + 140, w, q, C_TEXT);
        pill(x + 36, y + h - 96, 330, 60, "Confirmar", modal_sel == 0, confirm_act >= 1, -1); hit(x + 36, y + h - 96, 330, 60, A_MODAL_BTN, 0);
        pill(x + w - 366, y + h - 96, 330, 60, "Cancelar", modal_sel == 1, 0, -1); hit(x + w - 366, y + h - 96, 330, 60, A_MODAL_BTN, 1);
    }
}

/* volume indicator: slim vertical pill at the right edge */
static void draw_osd(void)
{
    long t = now_ms() - osd_t0;
    if (t > 1700 || modal == M_QUICK) return;          /* the quick panel already shows the volume slider */
    animating = 1;
    if (input_held() & ((1u << IN_VOLUP) | (1u << IN_VOLDOWN))) osd_t0 = now_ms() - 200;
    vol_read();
    int a = t < 150 ? (int)(t * 255 / 150) : t > 1450 ? (int)((1700 - t) * 255 / 250) : 255;
    int x = LW - 70 + (255 - a) / 12, y = 190, h = 300, lvl = vol_level < 0 ? 0 : vol_level;
    g_rrect_aa(x, y, 46, h, 23, 0xFF0D1517u, a * 235 / 255);
    g_rrect_border_aa(x, y, 46, h, 23, 1, 0xFF2A3B3Eu, a);
    int fill = (h - 70) * lvl / VOL_STEPS;
    g_rrect_aa(x + 15, y + 18, 16, h - 70, 8, 0xFFFFFFFFu, a * 30 / 255);
    if (fill > 0) g_rrect_aa(x + 15, y + 18 + (h - 70) - fill, 16, fill < 16 ? 16 : fill, 8, C_TURQ, a);
    icon(lvl == 0 ? IC_MUTE : vol_hp ? IC_HEADPHONES : IC_SPEAKER, x + 23, y + h - 28, 20, C_TEXT, a);
}

static void draw(void)
{
    int a;
    animating = 0;
    n_hits = 0;
    draw_bg();
    draw_top();
    a = ease(page_t0, 220);
    switch (page) {
    case P_HOME: draw_home(); break;
    case P_LIB: draw_library(); break;
    case P_ANDROID: draw_android(); break;
    case P_STEAM: draw_steam(); break;
    case P_SYSTEM: draw_system(); break;
    case P_CONFIG: draw_config(); break;
    case P_POWER: draw_power(); break;
    }
    if (a < 255) g_blend(0, 80, LW, LH - 140, 0xFF040708u, (255 - a) * 230 / 255);
    draw_footer();
    if (modal) draw_modal();
    if (toast[0] && now_ms() - toast_t0 < 3200) {
        long t = now_ms() - toast_t0;
        int w = g_textw(&font_s, toast) + 56, off = t < 180 ? (int)(180 - t) / 4 : t > 2900 ? (int)(t - 2900) / 4 : 0, al = t > 2900 ? (int)((3200 - t) * 255 / 300) : 255;
        if (w > LW - 160) w = LW - 160;
        animating = 1;
        g_rrect_aa((LW - w) / 2, LH - 112 + off, w, 46, 23, 0xFF1A282Bu, al);
        g_text_fit_a(&font_s, (LW - w) / 2 + 28, LH - 100 + off, w - 56, toast, C_TEXT, al);
    }
    draw_osd();
    if (touch_hx >= 0) { g_circle_aa(touch_hx, touch_hy, 24, C_TURQ, 70); g_ring_aa(touch_hx, touch_hy, 24, 2, 0, 360, C_TURQ, 200); }
    if (steam_job > 0 || upd_job > 0 || store_job > 0 || detail_job > 0) animating = 1;
    gfx_present();
}

/* ---------- boot & sleep animations ---------- */
static void boot_anim(void)
{
    long t0 = now_ms(), t;
    if (getenv("SGO_NO_ANIM")) return;
    snd(SFX_BOOT);
    while ((t = now_ms() - t0) < 1700) {
        float x = t / 1700.0f, ring = x < 0.55f ? x / 0.55f : 1.0f, ta = x < 0.35f ? 0 : x < 0.65f ? (x - 0.35f) / 0.3f : 1.0f;
        float e = 1 - (1 - ring) * (1 - ring);
        int fade = (t < 200 && !getenv("SGO_SPLASH_SHOWN")) ? (int)(255 - t * 255 / 200) : t > 1450 ? (int)((t - 1450) * 255 / 250) : 0;
        draw_bg();
        g_glow(LW / 2 - 70, LH / 2 - 130, 140, 140, 70, C_TURQ, 24, (int)(60 * ta));
        g_ring_aa(LW / 2, LH / 2 - 60, 56, 13, 40, 40 + 290 * e, C_TURQ, 255);
        {   float an = (40 + 290 * e) / 57.29578f;
            g_circle_aa(LW / 2 + sinf(an) * 49.5f, LH / 2 - 60 - cosf(an) * 49.5f, 9, C_TURQ_L, 255); }
        g_text_center_a(&font_xl, 0, LH / 2 + 34 + (int)((1 - ta) * 14), LW, OS_NAME, C_TEXT, (int)(255 * ta));
        g_text_center_a(&font_s, 0, LH / 2 + 100 + (int)((1 - ta) * 10), LW, OS_LONG, C_DIM, (int)(255 * ta));
        if (fade > 0) g_blend(0, 0, LW, LH, 0xFF000000u, fade > 255 ? 255 : fade);
        gfx_present();
    }
    page_t0 = now_ms();
}
/* still frame shown by init as soon as the display exists ("sgo-ui --splash"): the RhOS mark while drivers load,
   instead of boot text. The interface's own opening animation continues from it. */
static void boot_splash(void)
{
    draw_bg();
    g_glow(LW / 2 - 70, LH / 2 - 130, 140, 140, 70, C_TURQ, 24, 60);
    g_ring_aa(LW / 2, LH / 2 - 60, 56, 13, 40, 330, C_TURQ, 255);
    {   float an = 330 / 57.29578f;
        g_circle_aa(LW / 2 + sinf(an) * 49.5f, LH / 2 - 60 - cosf(an) * 49.5f, 9, C_TURQ_L, 255); }
    g_text_center_a(&font_xl, 0, LH / 2 + 34, LW, OS_NAME, C_TEXT, 255);
    g_text_center_a(&font_s, 0, LH / 2 + 100, LW, OS_LONG, C_DIM, 255);
    gfx_present();
}
static void sleep_anim(int out)
{
    long t0 = now_ms(), t, dur = out ? 420 : 320;
    if (getenv("SGO_NO_ANIM") || !anim_on) return;
    while ((t = now_ms() - t0) < dur) {
        float x = (float)t / dur, k = out ? x : 1 - x;
        draw();
        /* the picture closes towards a horizontal line, then a turquoise dot fades */
        int band = (int)((LH / 2) * k);
        g_fill(0, 0, LW, band, 0xFF000000u); g_fill(0, LH - band, LW, band, 0xFF000000u);
        g_blend(0, band, LW, LH - 2 * band, 0xFF000000u, (int)(k * 200));
        if (k > 0.6f) g_circle_aa(LW / 2, LH / 2, 6 * (1 - k) * 2.5f + 2, C_TURQ, (int)(255 * (1 - k) * 2.5f));
        gfx_present();
    }
}
static void ui_fg(int on) { if (on) write_file("/run/sgo/ui-fg", ""); else unlink("/run/sgo/ui-fg"); }
static void do_suspend(void)
{
    int fd, ok;
    InEvent e;
    snd(SFX_SLEEP);
    sleep_anim(1);
    sfx_suspend(1);
    gfx_power(0); set_backlight(0);
    sync();
    fd = open("/sys/power/state", O_WRONLY | O_CLOEXEC);
    /* suspend-to-idle: processes frozen, CPUs idle, no firmware (bl31 SC7) path involved; POWER wakes it */
    ok = fd >= 0 && write(fd, "freeze", 6) == 6;      /* blocks until the console wakes (POWER) */
    if (fd >= 0) close(fd);
    if (!ok) {                                            /* kernel refused deep sleep: screen-off standby */
        while (input_poll(&e, 1000) == 0 || (e.type != IN_POWER && e.type != IN_HOME && e.type != IN_QUIT)) {}
    }
    while (input_poll(&e, 0)) {}                           /* drop the wake press */
    gfx_power(1); apply_brightness();
    sfx_suspend(0);
    snd(SFX_WAKE);
    sleep_anim(0);
}

/* ---------- actions ---------- */
/* Waits for an app while watching the console/controller buttons directly (the interface has closed its own input):
 * HOME held 2.5 s force-closes it - the way out when an app hangs before showing anything. Games running with
 * the joined Joy-Con pad get the same from sgo-padd (it grabs the Joy-Cons). Killing sgo-rt kills the whole
 * session (its namespace init dies with it: PR_SET_PDEATHSIG). */
static void wait_child_watchdog(pid_t pid, int *st)
{
    int fds[16], n = 0;
    long home_down = 0;
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    while (d && n < 16 && (e = readdir(d))) {
        char p[300];
        if (strncmp(e->d_name, "event", 5)) continue;
        snprintf(p, sizeof p, "/dev/input/%s", e->d_name);
        if ((fds[n] = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) >= 0) ++n;
    }
    if (d) closedir(d);
    for (;;) {
        struct pollfd pf[16];
        pid_t r = waitpid(pid, st, WNOHANG);
        if (r == pid || (r < 0 && errno != EINTR)) break;
        for (int i = 0; i < n; ++i) { pf[i].fd = fds[i]; pf[i].events = POLLIN; pf[i].revents = 0; }
        if (poll(pf, (nfds_t)n, 250) > 0)
            for (int i = 0; i < n; ++i) {
                struct input_event ev[16];
                ssize_t k;
                while ((k = read(fds[i], ev, sizeof ev)) > 0)
                    for (int j = 0; j < (int)(k / (ssize_t)sizeof ev[0]); ++j)
                        if (ev[j].type == EV_KEY && (ev[j].code == BTN_MODE || ev[j].code == KEY_HOME) && ev[j].value != 2)
                            home_down = ev[j].value ? now_ms() : 0;
            }
        if (home_down && now_ms() - home_down >= 2500) {
            kill(pid, SIGTERM); usleep(800000); kill(pid, SIGKILL);
            while (waitpid(pid, st, 0) < 0 && errno == EINTR) {}
            set_toast("App fechado (HOME segurado)");
            break;
        }
    }
    for (int i = 0; i < n; ++i) close(fds[i]);
}

/* Still frame left on the screen while a Linux program / game starts (Xorg starts with "-background none", so this
   picture stays until the program draws): artwork, name and what is happening. Drawn on both framebuffer pages. */
static void loading_frame(const char *key, const char *name, const char *sub)
{
    if (getenv("SGO_INPUT_SCRIPT") && !getenv("SGO_SHOT_LOADING")) return;
    for (int k = 0; k < 2; ++k) {
        draw_bg();
        if (key) tile(LW / 2 - 110, 150, 220, key, name, 0, 1.0f);
        g_ring_aa(LW / 2, 452, 26, 6, 30, 300, C_TURQ, 255);
        g_text_center(&font_l, 0, 500, LW, name, C_TEXT);
        g_text_center(&font_s, 0, 552, LW, sub, C_DIM);
        if (getenv("SGO_SHOT_LOADING") && k == 0) { char p[300]; snprintf(p, sizeof p, "%s/carregando.ppm", getenv("SGO_SHOT_DIR") ? getenv("SGO_SHOT_DIR") : "/tmp"); gfx_shot(p); }
        gfx_present();
    }
}
static void run_child(char *const argv[], const char *app_id, const char *chdir_to, int display)
{
    char rotenv[8], datadir[512];
    const char *scr = getenv("SGO_INPUT_SCRIPT");
    pid_t pid;
    int st = 0;
    snprintf(datadir, sizeof datadir, "%s/appdata/%s", root, app_id); sgo_mkdirs(datadir);
    snprintf(rotenv, sizeof rotenv, "%d", gfx_rotation());
    if (display) { snd(SFX_OPEN); { struct timespec t = { 0, 260000000 }; nanosleep(&t, 0); } sfx_suspend(1); ui_fg(0); gfx_close(); input_close(); }
    pid = fork();
    if (pid == 0) {
        setenv("SGO_APP_ID", app_id, 1); setenv("SGO_APP_DATA", datadir, 1); setenv("SGO_ROTATE", rotenv, 1);
        { char tr[8]; snprintf(tr, sizeof tr, "%d", touch_cfg); setenv("SGO_TOUCH_ROT", tr, 1); }
        if (scr) { char s[512]; snprintf(s, sizeof s, "%s.app", scr); setenv("SGO_INPUT_SCRIPT", access(s, R_OK) == 0 ? s : "/dev/null", 1); }
        if (chdir_to && chdir(chdir_to)) _exit(126);
        execv(argv[0], argv);
        _exit(127);
    }
    if (pid > 0) {
        if (display && !scr) wait_child_watchdog(pid, &st);   /* HOME held 2.5 s closes a stuck app */
        else while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    }
    if (display) {
        gfx_open(rot_cfg); input_open(); input_set_touch_rot(touch_cfg); page_t0 = now_ms();
        unlink("/run/sgo/android-active");          /* in case the app died without cleaning up */
        { char p[460]; net_path("pause", p, sizeof p); unlink(p); }
        ui_fg(1); sfx_suspend(0); apply_brightness();
    }
    if (pid < 0) { set_toast("Não foi possível iniciar"); snd(SFX_ERROR); }
    else if (WIFSIGNALED(st)) { if (WTERMSIG(st) == SIGKILL || WTERMSIG(st) == SIGTERM) set_toast("App fechado"); else { set_toast("Encerrado pelo sinal %d", WTERMSIG(st)); snd(SFX_ERROR); } }
    else if (WEXITSTATUS(st) == 127 || WEXITSTATUS(st) == 126) { set_toast("Não pôde ser executado"); snd(SFX_ERROR); }
    else if (WEXITSTATUS(st)) { set_toast("Encerrou com código %d (detalhes em rhos/logs)", WEXITSTATUS(st)); snd(SFX_ERROR); }
    refresh();
}
static void launch(int i)
{
    SgoApp a = apps[i];
    const char *rl = getenv("SGO_RT_LAUNCHER");
    push_recent(a.id);
    if (!strncmp(a.dir, "host:", 5)) { char *argv[] = { rl ? (char *)rl : a.entry, 0 }; run_child(argv, a.id, 0, 1); }
    else if (is_rt(&a)) {
        char *argv[] = { rl ? (char *)rl : "/sgo/bin/sgo-rt", a.dir + 3, "/bin/sh", "-c", a.entry, 0 };
        loading_frame(a.id, a.name, "Abrindo... Para fechar: segure HOME por 2 s.");
        run_child(argv, a.id, 0, 1);
    }
    else { char *argv[] = { a.entry, 0 }; run_child(argv, a.id, a.dir, 1); }
}
static void open_modal(int m, int item);
static void open_android_app(const char *pkg)
{
    const char *rl = getenv("SGO_RT_LAUNCHER");
    char p[128];
    snprintf(p, sizeof p, "%s", pkg);
    char *argv[] = { rl ? (char *)rl : "/sgo/bin/sgo-android", p, 0 };
    modal = M_NONE;
    run_child(argv, "org.rhos.android", 0, 1);
    store_prepare();
}
static void launch_android(int i)
{
    if (!strcmp(droid[i].pkg, "!cert")) { open_modal(M_CERT, i); return; }
    if (!strcmp(droid[i].pkg, "!search")) { kb_open(1); return; }
    if (!strcmp(droid[i].pkg, "!login")) {
        /* once: Google's own sign-in, inside the Play Store app (native mode: only that screen shows, HOME returns) */
        set_toast("Entre com a sua conta Google e depois aperte HOME para voltar");
        open_android_app("com.android.vending");
        store_check_account(1);
        return;
    }
    open_modal(M_STORE, i);
}
/* runs the Loja queue (installs and removals) in Android without showing it: RhOS loading animation, then back */
static void store_install_run(const char *pkg, const char *title)
{
    const char *rl = getenv("SGO_RT_LAUNCHER");
    char p[600], n[200], res[200];
    char *argv[] = { rl ? (char *)rl : "/sgo/bin/sgo-android", "--install", 0 };
    modal = M_NONE;
    snprintf(n, sizeof n, "result/%s", pkg); store_path(n, p, sizeof p); unlink(p);
    run_child(argv, "org.rhos.android", 0, 1);
    store_prepare();
    if (!file_line(p, res, sizeof res)) { set_toast("%s: a instalação não terminou (detalhes em rhos/logs/android.log)", title); snd(SFX_ERROR); }
    else if (!strcmp(res, "instalado")) { set_toast("%s instalado. Toque para abrir.", title); snd(SFX_TOGGLE_ON); }
    else if (!strcmp(res, "removido")) set_toast("%s desinstalado", title);
    else { set_toast("%s: %s", title, res); snd(SFX_ERROR); }
    scan_android();
}
static void store_action(int i, int b)
{
    char pkg[128], title[96], dev[80], a[200];
    int inst;
    store_item(i, pkg, sizeof pkg, title, sizeof title, dev, sizeof dev);
    inst = droid_installed(pkg);
    if (b == 1) {
        if (inst) { modal = M_CONFIRM; confirm_act = 6; modal_sel = 1; modal_t0 = now_ms(); }
        else modal = M_NONE;
        return;
    }
    if (inst) { open_android_app(pkg); return; }
    if (store_downloading(pkg)) { set_toast("Baixando %s...", title); return; }
    if (store_has("pending", pkg)) { store_install_run(pkg, title); return; }
    if (droid[i].res >= 0 && sres[droid[i].res].price[0] && strcmp(sres[droid[i].res].price, "Grátis")) {
        set_toast("Apps pagos ainda não: a Loja do RhOS instala apps gratuitos"); snd(SFX_ERROR); return;
    }
    snprintf(a, sizeof a, "download %s", pkg);
    store_start(2, a, pkg);
    if (store_job > 0) set_toast("Baixando %s", title);
    modal = M_NONE;
}
static void store_uninstall(int i)
{
    char pkg[128], title[96], dev[80], p[600], n[200];
    store_item(i, pkg, sizeof pkg, title, sizeof title, dev, sizeof dev);
    store_path("remove", p, sizeof p); sgo_mkdirs(p);
    snprintf(n, sizeof n, "remove/%s", pkg); store_path(n, p, sizeof p);
    write_file(p, "");
    store_install_run(pkg, title);
}
static void steam_client(const char *args)
{
    const char *rl = getenv("SGO_RT_LAUNCHER");
    char cmd[160];
    snprintf(cmd, sizeof cmd, "/usr/lib/sgo/x11-app /usr/lib/sgo/steam-client %s", args);
    modal = M_NONE;
    { char *argv[] = { rl ? (char *)rl : "/sgo/bin/sgo-rt", "linux", "/bin/sh", "-c", cmd, 0 }; run_child(argv, "org.rhos.steam", 0, 1); }
    scan_games();
}
static void game_action(int i, int b)
{
    Game *g = &games[i];
    char args[96];
    if (b == 0 && sc_logged()) {   /* official Steam client: Steam downloads, cloud saves and achievements */
        int s = sc_game_state(g->appid);
        snprintf(args, sizeof args, "%s %u", s == 100 ? "run" : "install", g->appid);
        steam_client(args);
        return;
    }
    if (b == 0) {
        char st[160] = "";
        if (game_installed(g->appid)) {
            const char *rl = getenv("SGO_RT_LAUNCHER");
            char cmd[96], key[32], p[460], res[300], first[8] = "";
            snprintf(cmd, sizeof cmd, "/usr/lib/sgo/x11-app /usr/lib/sgo/steam-cli run %u", g->appid);
            snprintf(key, sizeof key, "steam:%u", g->appid);
            { char rp[460], rk[40]; snprintf(rk, sizeof rk, "runner/%u", g->appid); steam_path(rk, rp, sizeof rp); if (!exists(rp)) snprintf(first, sizeof first, "1"); }
            modal = M_NONE;
            /* instead of a black screen while Xorg, Proton and the game start (minutes the first time) */
            loading_frame(key, g->name, first[0] && !g->lin[0] ? "Primeira vez: o Proton prepara o jogo (pode levar alguns minutos). Não desligue."
                                                               : "Abrindo o jogo... Para fechar um jogo travado: segure HOME por 2 s.");
            steam_path("last-result", p, sizeof p); unlink(p);
            { char *argv[] = { rl ? (char *)rl : "/sgo/bin/sgo-rt", "linux", "/bin/sh", "-c", cmd, 0 }; run_child(argv, "org.rhos.steam", 0, 1); }
            /* why it closed (steam-cli last-result: appid, rc, seconds, reason) */
            if (file_line(p, res, sizeof res)) {
                char *f1 = strchr(res, '\t'), *f2 = f1 ? strchr(f1 + 1, '\t') : 0, *f3 = f2 ? strchr(f2 + 1, '\t') : 0;
                if (f3 && strtoul(res, 0, 10) == g->appid && atoi(f1 + 1) != 0) { set_toast("%s fechou: %s", g->name, f3 + 1); snd(SFX_ERROR); }
            }
            return;
        }
        if (game_downloading(g->appid)) { game_pause(); return; }
        game_status(g->appid, st, sizeof st);
        game_install(g);
        if (steam_job > 0) set_toast("%s %s", st[0] ? "Continuando o download de" : "Baixando", g->name);
        return;           /* the page stays open: the bar shows the progress */
    }
    if (game_installed(g->appid)) { modal = M_CONFIRM; confirm_act = 3; modal_sel = 1; modal_t0 = now_ms(); return; }
    {   /* "Apagar download": stops it if running and removes the partial files */
        char st[160] = "";
        if (game_downloading(g->appid) || game_status(g->appid, st, sizeof st) || game_progress(g->appid) >= 0) {
            if (game_downloading(g->appid)) game_pause();
            modal = M_CONFIRM; confirm_act = 3; modal_sel = 1; modal_t0 = now_ms(); return;
        }
    }
    (void)args;
    modal = M_NONE;
}

static void open_modal(int m, int item) { modal = m; modal_item = item; modal_sel = 0; modal_t0 = now_ms(); }
static void power_menu(void) { open_modal(M_POWER, 0); snd(SFX_CONFIRM); }
static void quick_open(void) { modal = M_QUICK; quick_t0 = now_ms(); quick_row = 0; scan_net(); scan_bt(); vol_read(); snd(SFX_CONFIRM); }
static void go_page(int p)
{
    if (p != page) { page_dir = p > page ? 1 : -1; page = p; page_t0 = now_ms(); refresh(); }
    if (page == P_ANDROID) store_check_account(0);
    if (page == P_CONFIG && (cat == CAT_BT)) { char q[460]; bt_path("watch", q, sizeof q); write_file(q, ""); }
}
static void modal_button(int b)
{
    char err[200];
    if (modal == M_APP) {
        if (b == 0) { modal = M_NONE; launch(modal_item); }
        else if (is_rt(&apps[modal_item])) modal = M_NONE;
        else { modal = M_CONFIRM; confirm_act = 2; modal_sel = 1; modal_t0 = now_ms(); }
    } else if (modal == M_PKG) {
        modal = M_NONE;
        if (b == 0) {
            SgoPkg p;
            if (sgo_pkg_load(avail[modal_item].path, &p, err, sizeof err)) { set_toast("Pacote recusado: %s", err); snd(SFX_ERROR); }
            else { if (sgo_pkg_install(&p, root, err, sizeof err)) { set_toast("Instalação falhou: %s", err); snd(SFX_ERROR); } else set_toast("%s instalado", p.name); sgo_pkg_free(&p); }
            refresh();
        }
    } else if (modal == M_GAME) {
        game_action(modal_item, b);
    } else if (modal == M_STORE) {
        store_action(modal_item, b);
    } else if (modal == M_UPDATE) {
        char a[64];
        if (b == 0) upd_start("check");
        else if (upd_row < n_upd) {
            if (b == 1 && strcmp(upd[upd_row].state, "disponivel")) { set_toast("%s já está atualizado", comp_name(upd[upd_row].comp)); return; }
            snprintf(a, sizeof a, "%s %s", b == 1 ? "apply" : "rollback", upd[upd_row].comp);
            upd_start(a);
        }
    } else if (modal == M_CERT) {
        modal = M_NONE;
        if (b == 0) { char p[400]; snprintf(p, sizeof p, "%s/android/certified", root); write_file(p, "1\n"); set_toast("Play Store liberada. Se ainda aparecer erro, aguarde alguns minutos."); refresh(); }
    } else if (modal == M_POWER) {
        modal = M_NONE;
        if (b == 0) do_suspend();
        if (b == 1) { ui_fg(0); gfx_close(); exit(11); }
        if (b == 2) { ui_fg(0); gfx_close(); exit(10); }
    } else if (modal == M_CONFIRM) {
        modal = M_NONE;
        if (b != 0) return;
        if (confirm_act == 0) { ui_fg(0); gfx_close(); exit(11); }
        if (confirm_act == 1) { ui_fg(0); gfx_close(); exit(10); }
        if (confirm_act == 3) { char a[64]; snprintf(a, sizeof a, "uninstall %u", games[modal_item].appid); steam_start(4, a); return; }
        if (confirm_act == 4) { net_cmd("forget", nets[modal_item].ssid, 0); set_toast("Rede esquecida"); return; }
        if (confirm_act == 5) { bt_cmd("remove", bts[modal_item].addr); set_toast("Dispositivo esquecido"); return; }
        if (confirm_act == 6) { if (modal_item < n_droid) store_uninstall(modal_item); return; }
        if (sgo_app_remove(root, apps[modal_item].id, err, sizeof err)) { set_toast("Falha: %s", err); snd(SFX_ERROR); } else set_toast("%s desinstalado", apps[modal_item].name);
        refresh();
    }
}
static int modal_buttons(void) { return modal == M_POWER ? 4 : modal == M_UPDATE ? 3 : 2; }

static void config_activate(int row, int dir)
{
    switch (cat) {
    case CAT_WIFI:
        if (row == 0) wifi_toggle();
        else if (row == 1) { if (wifi_on()) { net_cmd("scan-request", "", 0); set_toast("Procurando redes..."); snd(SFX_CONFIRM); } }
        else if (row - 2 < n_nets) {
            Net *n = &nets[row - 2];
            if (n->saved || !n->secure) { net_cmd(n->saved ? "select" : "request", n->ssid, ""); set_toast("Conectando a %s...", n->ssid); snd(SFX_CONFIRM); }
            else { snprintf(kb_ssid, sizeof kb_ssid, "%s", n->ssid); kb_open(0); }
        }
        break;
    case CAT_BT:
        if (row == 0) bt_toggle();
        else if (row == 1) { if (bt_on()) { bt_cmd("scan", ""); set_toast("Procurando por 30 segundos..."); snd(SFX_CONFIRM); } }
        else if (row - 2 < n_bts) {
            BtDev *d = &bts[row - 2];
            bt_cmd(!d->paired ? "pair" : d->connected ? "disconnect" : "connect", d->addr);
            set_toast("%s: %s", d->name, !d->paired ? "pareando..." : d->connected ? "desconectando" : "conectando...");
            snd(SFX_CONFIRM);
        }
        break;
    case CAT_SOUND:
        if (row == 0) { vol_read(); vol_set((vol_level < 0 ? 9 : vol_level) + (dir ? dir : 1)); snd(SFX_TICK); }
        else if (row == 1) { sounds_on = !sounds_on; sfx_enable(sounds_on); save_config(); if (sounds_on) sfx_play(SFX_TOGGLE_ON); }
        else { sfx_vol += (dir ? dir : 1) * 10; if (sfx_vol < 0) sfx_vol = 0; if (sfx_vol > 100) sfx_vol = 100; sfx_gain(sfx_vol); save_config(); snd(SFX_NAV); }
        break;
    case CAT_SCREEN:
        if (row == 0 && bright_max > 0) { brightness += (dir ? dir : 1) * (bright_max / 10 ? bright_max / 10 : 1); apply_brightness(); save_config(); snd(SFX_TICK); }
        else if (row == 1) { rot_cfg = (gfx_rotation() + 1) % 4; gfx_close(); gfx_open(rot_cfg); save_config(); snd(SFX_CONFIRM); }
        else if (row == 2) { anim_on = !anim_on; save_config(); snd(anim_on ? SFX_TOGGLE_ON : SFX_TOGGLE_OFF); }
        else if (row == 3) do_suspend();
        break;
    case CAT_INPUT:
        touch_cfg = touch_cfg >= 3 ? -1 : touch_cfg + 1; input_set_touch_rot(touch_cfg); save_config(); snd(SFX_CONFIRM);
        break;
    case CAT_UPDATE:
        scan_upd(); upd_row = 0; open_modal(M_UPDATE, 0); snd(SFX_CONFIRM);
        break;
    }
}
static void activate(int arg)
{
    switch (page) {
    case P_HOME:
        if (home_zone == 1) { if (arg >= 0 && arg < 4) { snd(SFX_TAB); go_page(short_pg[arg]); } }
        else if (arg >= 0 && arg < home_n) { snd(SFX_CONFIRM); open_modal(M_APP, home_ids[arg]); }
        break;
    case P_LIB:
        snd(SFX_CONFIRM);
        if (arg < n_apps) open_modal(M_APP, arg);
        else if (arg < n_apps + n_avail) open_modal(M_PKG, arg - n_apps);
        break;
    case P_ANDROID: if (arg >= 0 && arg < n_droid) launch_android(arg); break;
    case P_STEAM: {
        char acct[96];
        snd(SFX_CONFIRM);
        if (!steam_account(acct, sizeof acct)) { if (steam_job > 0 && steam_job_kind == 1) { kill(-steam_job, SIGTERM); kill(steam_job, SIGTERM); } else steam_start(1, "login"); }
        else if (arg >= 0 && arg < n_vis) open_modal(M_GAME, vis[arg]);
        break; }
    case P_CONFIG: config_activate(arg, 0); break;
    case P_POWER:
        if (arg == 0) do_suspend();
        else { modal = M_CONFIRM; confirm_act = arg - 1; modal_sel = 1; modal_t0 = now_ms(); snd(SFX_CONFIRM); }
        break;
    }
}
static int items(void)
{
    char acct[96];
    switch (page) {
    case P_HOME: return home_zone == 1 ? 4 : home_n;
    case P_LIB: return n_apps + n_avail;
    case P_ANDROID: return n_droid;
    case P_STEAM: return steam_account(acct, sizeof acct) ? n_vis : 1;
    case P_CONFIG: return cat_focus ? cfg_rows() : CAT_COUNT;
    case P_POWER: return 3;
    default: return 0;
    }
}
static void quick_key(int t)
{
    if (t == IN_B || t == IN_Y || t == IN_START) { modal = M_NONE; snd(SFX_BACK); return; }
    if (t == IN_UP) { if (quick_row == Q_VOL) quick_row = Q_WIFI; else if (quick_row > Q_BT) quick_row = quick_row == Q_SLEEP || quick_row == Q_POWER ? Q_BRIGHT : quick_row - 1; snd(SFX_NAV); return; }
    if (t == IN_DOWN) { if (quick_row <= Q_BT) quick_row = Q_VOL; else if (quick_row == Q_VOL) quick_row = Q_BRIGHT; else if (quick_row == Q_BRIGHT) quick_row = Q_SLEEP; snd(SFX_NAV); return; }
    if (t == IN_LEFT || t == IN_RIGHT) {
        int d = t == IN_RIGHT ? 1 : -1;
        if (quick_row == Q_WIFI || quick_row == Q_BT) { quick_row = quick_row == Q_WIFI ? Q_BT : Q_WIFI; snd(SFX_NAV); }
        else if (quick_row == Q_SLEEP || quick_row == Q_POWER) { quick_row = quick_row == Q_SLEEP ? Q_POWER : Q_SLEEP; snd(SFX_NAV); }
        else if (quick_row == Q_VOL) { vol_read(); vol_set((vol_level < 0 ? 9 : vol_level) + d); snd(SFX_TICK); }
        else if (quick_row == Q_BRIGHT && bright_max > 0) { brightness += d * (bright_max / 10 ? bright_max / 10 : 1); apply_brightness(); save_config(); snd(SFX_TICK); }
        return;
    }
    if (t == IN_A) {
        if (quick_row == Q_WIFI) wifi_toggle();
        else if (quick_row == Q_BT) bt_toggle();
        else if (quick_row == Q_SLEEP) { modal = M_NONE; do_suspend(); }
        else if (quick_row == Q_POWER) { open_modal(M_POWER, 0); snd(SFX_CONFIRM); }
        else if (quick_row == Q_VOL) { vol_read(); vol_set(vol_level > 0 ? 0 : 9); snd(SFX_TICK); }
    }
}
static void kb_input(int t)
{
    int nc;
    if (t == IN_B) { modal = M_NONE; snd(SFX_BACK); return; }
    if (t == IN_X) { kb_key(4, 3); return; }
    if (t == IN_Y) { kb_key(4, 0); return; }
    if (t == IN_START) { kb_key(4, 4); return; }
    if (t == IN_A) { kb_key(kb_row, kb_col); return; }
    if (t == IN_UP && kb_row > 0) { int frac = kb_row == 4 ? kb_col * 2 : kb_col; --kb_row; kb_col = kb_row == 4 ? frac / 2 : frac; }
    else if (t == IN_DOWN && kb_row < 4) { int frac = kb_col; ++kb_row; kb_col = kb_row == 4 ? (frac >= 9 ? 4 : frac >= 7 ? 3 : frac >= 4 ? 2 : frac / 2) : frac; }
    else if (t == IN_LEFT) { nc = kb_cols(kb_row); kb_col = (kb_col + nc - 1) % nc; }
    else if (t == IN_RIGHT) { nc = kb_cols(kb_row); kb_col = (kb_col + 1) % nc; }
    else return;
    if (kb_col >= kb_cols(kb_row)) kb_col = kb_cols(kb_row) - 1;
    snd(SFX_NAV);
}
static void key(int t)
{
    int n, *s = &sel[page], cols = GRID_COLS, old = *s, old_zone = home_zone, old_short = home_short, old_cat = cat, old_row = cat_row, old_focus = cat_focus;
    if (t == IN_VOLUP || t == IN_VOLDOWN) { osd_t0 = now_ms(); snd(SFX_TICK); return; }   /* sgo-audiod changes the codec */
    if (modal == M_KEYBOARD) { kb_input(t); return; }
    if (modal == M_QUICK) { quick_key(t); return; }
    if (modal == M_UPDATE && (t == IN_UP || t == IN_DOWN)) {
        if (t == IN_UP && upd_row > 0) --upd_row;
        if (t == IN_DOWN && upd_row + 1 < n_upd) ++upd_row;
        snd(SFX_NAV);
        return;
    }
    if (modal) {
        int nb = modal_buttons();
        if (t == IN_LEFT || t == IN_UP) { modal_sel = (modal_sel + nb - 1) % nb; snd(SFX_NAV); }
        else if (t == IN_RIGHT || t == IN_DOWN) { modal_sel = (modal_sel + 1) % nb; snd(SFX_NAV); }
        else if (t == IN_B) { modal = M_NONE; snd(SFX_BACK); }
        else if (t == IN_A) { snd(SFX_CONFIRM); modal_button(modal_sel); }
        return;
    }
    if (t == IN_Y || t == IN_START) { quick_open(); return; }
    if (t == IN_HOME) { snd(SFX_TAB); go_page(P_HOME); home_zone = 0; return; }
    if (t == IN_MINUS && page == P_STEAM && sc_installed()) { snd(SFX_OPEN); steam_client("ui"); return; }   /* full Steam: login, cloud, store */
    if (t == IN_MINUS && page == P_STEAM) { char acct[96]; if (steam_account(acct, sizeof acct)) { steam_start(2, "library"); if (steam_job_kind == 2) set_toast("Atualizando a biblioteca Steam..."); snd(SFX_CONFIRM); } return; }
    if (t == IN_MINUS) { snd(SFX_TAB); go_page(P_CONFIG); return; }
    if (t == IN_X && page == P_STEAM) { char acct[96]; if (steam_account(acct, sizeof acct) && n_games) kb_open(2); return; }
    if (t == IN_B && page == P_STEAM && steam_filter[0]) { steam_filter[0] = 0; steam_filter_apply(); sel[P_STEAM] = 0; snd(SFX_BACK); return; }
    if (t == IN_X && page == P_ANDROID) { if (android_installed()) kb_open(1); return; }
    if (t == IN_B && page == P_ANDROID && store_query[0]) { store_query[0] = 0; sel[P_ANDROID] = 0; scan_android(); snd(SFX_BACK); return; }
    if (t == IN_X && page == P_CONFIG && cat_focus) {
        if (cat == CAT_WIFI && cat_row >= 2 && cat_row - 2 < n_nets && nets[cat_row - 2].saved) { modal = M_CONFIRM; confirm_act = 4; modal_item = cat_row - 2; modal_sel = 1; modal_t0 = now_ms(); snd(SFX_CONFIRM); }
        if (cat == CAT_BT && cat_row >= 2 && cat_row - 2 < n_bts && bts[cat_row - 2].paired) { modal = M_CONFIRM; confirm_act = 5; modal_item = cat_row - 2; modal_sel = 1; modal_t0 = now_ms(); snd(SFX_CONFIRM); }
        return;
    }
    if (t == IN_B) {
        if (page == P_CONFIG && cat_focus) { cat_focus = 0; snd(SFX_BACK); return; }
        if (page != P_HOME) { snd(SFX_BACK); go_page(P_HOME); }
        return;
    }
    if (t == IN_L || t == IN_R || t == IN_ZL || t == IN_ZR) {     /* shoulder buttons (L/R or ZL/ZR): previous / next tab */
        snd(SFX_TAB);
        go_page((page + (t == IN_R || t == IN_ZR ? 1 : -1) + P_COUNT) % P_COUNT);
        return;
    }
    n = items();
    if (page == P_CONFIG) {
        if (!cat_focus) {
            if (t == IN_UP && cat > 0) { --cat; cat_row = 0; }
            else if (t == IN_DOWN && cat + 1 < CAT_COUNT) { ++cat; cat_row = 0; }
            else if ((t == IN_RIGHT || t == IN_A) && cfg_rows() > 0) { cat_focus = 1; cat_row = 0; snd(SFX_CONFIRM); }
            if (cat != old_cat) {
                char q[460]; bt_path("watch", q, sizeof q);
                if (cat == CAT_BT) write_file(q, ""); else unlink(q);
                if (cat == CAT_WIFI && wifi_on()) net_cmd("scan-request", "", 0);
                snd(SFX_NAV);
            }
            return;
        }
        if (t == IN_UP && cat_row > 0) --cat_row;
        else if (t == IN_DOWN && cat_row + 1 < n) ++cat_row;
        else if (t == IN_LEFT && ((cat == CAT_SOUND && cat_row != 1) || (cat == CAT_SCREEN && cat_row == 0))) config_activate(cat_row, -1);
        else if (t == IN_RIGHT && ((cat == CAT_SOUND && cat_row != 1) || (cat == CAT_SCREEN && cat_row == 0))) config_activate(cat_row, 1);
        else if (t == IN_LEFT) { cat_focus = 0; snd(SFX_BACK); }
        else if (t == IN_A) config_activate(cat_row, 0);
        if (cat_row != old_row || cat_focus != old_focus) snd(SFX_NAV);
        return;
    }
    if (*s >= n) *s = n > 0 ? n - 1 : 0;
    if (t == IN_A) { if (page == P_HOME && home_zone == 1) activate(home_short); else if (n > 0) activate(*s); return; }
    if (page == P_HOME) {
        if (home_zone == 0) {
            if (t == IN_LEFT && *s > 0) --*s;
            else if (t == IN_RIGHT && *s + 1 < n) ++*s;
            else if (t == IN_UP) { home_zone = 1; home_short = 2; }
        } else {
            if (t == IN_LEFT && home_short % 2) --home_short;
            else if (t == IN_RIGHT && !(home_short % 2)) ++home_short;
            else if (t == IN_UP && home_short >= 2) home_short -= 2;
            else if (t == IN_DOWN) { if (home_short < 2) home_short += 2; else if (home_n) home_zone = 0; }
            else if (t == IN_LEFT && home_n) home_zone = 0;
        }
        if (*s != old || home_zone != old_zone || home_short != old_short) snd(SFX_NAV);
        return;
    }
    if (n == 0) return;
    if (page == P_LIB || page == P_ANDROID || (page == P_STEAM && n > 1)) {
        if (t == IN_LEFT && *s % cols) --*s;
        else if (t == IN_RIGHT && *s + 1 < n && (*s + 1) % cols) ++*s;
        else if (t == IN_UP && *s >= cols) *s -= cols;
        else if (t == IN_DOWN) { if (*s + cols < n) *s += cols; else if (*s / cols < (n - 1) / cols) *s = n - 1; }
    } else {
        if (t == IN_LEFT && *s > 0) --*s;
        else if (t == IN_RIGHT && *s + 1 < n) ++*s;
    }
    if (*s != old) snd(SFX_NAV);
}
static void touch(int x, int y)
{
    for (int i = n_hits - 1; i >= 0; --i) {
        Hit *h = &hits[i];
        if (x < h->x || y < h->y || x >= h->x + h->w || y >= h->y + h->h) continue;
        switch (h->act) {
        case A_PAGE: snd(SFX_TAB); go_page(h->arg); break;
        case A_STATUS: quick_open(); break;
        case A_SHORT: home_zone = 1; home_short = h->arg; activate(h->arg); break;
        case A_MODAL_BTN: snd(SFX_CONFIRM); modal_button(h->arg); break;
        case A_KEY: if (h->arg == 999) kb_show = !kb_show; else { kb_row = h->arg / 16; kb_col = h->arg % 16; kb_key(kb_row, kb_col); } break;
        case A_QUICK:
            quick_row = h->arg;
            if (h->arg == Q_VOL || h->arg == Q_BRIGHT) {
                int sx = LW - 440 - 24 + 84, sw = 440 - 150, pct = (x - sx) * 100 / sw;
                if (pct < 0) pct = 0;
                if (pct > 100) pct = 100;
                if (h->arg == Q_VOL) vol_set((pct * VOL_STEPS + 50) / 100);
                else if (bright_max > 0) { brightness = bright_max * pct / 100; apply_brightness(); save_config(); }
                snd(SFX_TICK);
            } else quick_key(IN_A);
            break;
        case A_CAT: cat = h->arg; cat_focus = 0; cat_row = 0; snd(SFX_NAV); go_page(P_CONFIG); break;
        case A_ROW: cat_focus = 1; cat_row = h->arg; config_activate(h->arg, 0); break;
        case A_ITEM:
            if (modal == M_UPDATE) { if (h->arg >= 100) upd_row = h->arg - 100; break; }
            if (page == P_HOME) { home_zone = 0; sel[P_HOME] = h->arg; activate(h->arg); }
            else { sel[page] = h->arg; activate(h->arg); }
            break;
        }
        return;
    }
    if (modal) { modal = M_NONE; snd(SFX_BACK); }
}

int main(int argc, char **argv)
{
    const char *r = getenv("SGO_ROTATE"), *shots = getenv("SGO_SHOT_DIR");
    long power_t = 0, last_poll = 0;
    if (argc > 1 && !strcmp(argv[1], "--splash")) {      /* early boot frame (data volume not mounted yet) */
        if (gfx_open(r && atoi(r) >= 0 ? atoi(r) : -1)) return 3;
        boot_splash();
        gfx_close();
        return 0;
    }
    root = getenv("SGO_ROOT") ? getenv("SGO_ROOT") : "/sgo/data";
    no_anim = getenv("SGO_NO_ANIM") != 0;
    snprintf(steam_dir, sizeof steam_dir, "%s/home/linux/.sgo-steam", root);
    if (getenv("SGO_STEAM_DIR")) snprintf(steam_dir, sizeof steam_dir, "%s", getenv("SGO_STEAM_DIR"));
    snprintf(store_dir, sizeof store_dir, "%s/home/linux/.rhos-play", root);
    store_prepare();
    scan_store_results(); n_sres = 0;     /* old results are not shown at start (store_query is empty) */
    signal(SIGPIPE, SIG_IGN);
    load_config();
    if (r && atoi(r) >= 0 && rot_cfg < 0) rot_cfg = atoi(r);
    if (gfx_open(rot_cfg)) { fprintf(stderr, "rhos-ui: nenhum framebuffer disponível (/dev/fb0)\n"); return 3; }
    sfx_init(); sfx_enable(sounds_on); sfx_gain(sfx_vol);
    ui_fg(1);
    input_open(); input_set_touch_rot(touch_cfg);
    find_backlight(); apply_brightness();
    load_recent(); refresh(); vol_read();
    boot_anim();
    for (;;) {
        InEvent e;
        steam_reap(); upd_reap(); store_reap(); details_reap();
        if (now_ms() - last_poll > 1500) {
            last_poll = now_ms(); scan_net(); scan_bt();
            if (page == P_HOME || page == P_STEAM) scan_games();
            if (!n_games) scan_games();
            steam_auto_resume(!strcmp(net_state, "conectado") || getenv("SGO_FAKE_ONLINE"));
        }
        if (drag_on) {     /* finger down: follow it (drag to scroll) */
            int tx, ty;
            if (input_touch(&tx, &ty)) {
                if (!drag_moved && (ty - drag_y0 > 14 || drag_y0 - ty > 14)) { drag_moved = 1; touch_hx = -1; }
                if (drag_moved) drag_dy = (float)(ty - drag_y0);
                animating = 1;
            }
        }
        draw();
        /* wait for input: frame rate while animating, otherwise until the next clock / status refresh */
        if (!input_poll(&e, animating ? 4 : 1000)) {
            if (power_t && !(input_held() & (1u << IN_POWER))) { power_t = 0; do_suspend(); }
            else if (power_t && now_ms() - power_t > 600) { power_t = 0; power_menu(); }
            continue;
        }
        do {    /* drain everything that arrived before drawing the next frame */
            if (e.type == IN_QUIT) { ui_fg(0); gfx_close(); input_close(); return 0; }
            if (e.type == IN_SHOT) { char p[300]; draw(); snprintf(p, sizeof p, "%s/%s.ppm", shots ? shots : "/tmp", e.arg); gfx_shot(p); snprintf(p, sizeof p, "%s/%s.phys.ppm", shots ? shots : "/tmp", e.arg); if (getenv("SGO_SHOT_PHYS")) gfx_shot_phys(p); continue; }
            if (e.type == IN_TOUCH_DOWN) { touch_hx = e.x; touch_hy = e.y; drag_on = 1; drag_moved = 0; drag_base_set = 0; drag_y0 = e.y; drag_dy = 0; continue; }
            if (e.type == IN_TOUCH) { int was_drag = drag_moved; touch_hx = -1; drag_on = 0; drag_moved = 0; if (!was_drag) touch(e.x, e.y); }
            else if (e.type == IN_POWER) { if (input_scripted()) do_suspend(); else power_t = now_ms(); }
            else key(e.type);
        } while (input_poll(&e, 0));
    }
}
