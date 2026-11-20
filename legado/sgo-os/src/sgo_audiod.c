/* sgo-audiod (forked by init, runs for the whole session):
 *  - prepares the console codec mixer (speaker / headphones by jack) right after the vendor drivers load
 *  - VOLUME +/- change the system volume in 15 steps (hold = repeat), everywhere: interface, games, apps
 *    (while Android runs, Android owns the buttons and the codec: /run/sgo/android-active)
 *  - POWER held together with VOLUME - is the "leave Android" combo: VOL- is ignored while POWER is down
 *  - level saved in <data>/state/volume and published in /run/sgo/volume ("<level> <headphones>") for the OSD
 *  - short click on each step when the interface is not in front (the interface plays its own) */
#define _GNU_SOURCE
#include "sgo_audiod.h"
#include "sgo_audio.h"
#include "sgo_sfx.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static void (*logf_)(const char *, ...);
#define LOG(...) do { if (logf_) logf_(__VA_ARGS__); } while (0)
static char state_file[300];
static int card = -1, level = 9, hp;

static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }
static int has_bit(const unsigned long *b, int n) { return (b[n / (8 * sizeof(long))] >> (n % (8 * sizeof(long)))) & 1; }

static void publish(void)
{
    FILE *f = fopen("/run/sgo/volume.tmp", "w");
    if (f) { fprintf(f, "%d %d\n", level, hp); fclose(f); rename("/run/sgo/volume.tmp", "/run/sgo/volume"); }
}
static void save(void)
{
    FILE *f = fopen(state_file, "w");
    if (f) { fprintf(f, "%d\n", level); fclose(f); }
}
static void apply_all(void)
{
    au_mixer_init(card);
    hp = au_jack_inserted() == 1;
    au_route(card, hp);
    au_set_volume(card, level);
    publish();
}

/* plays the step click through the codec only if nobody else holds it (game audio, interface) */
static void click(void)
{
    AuPcm p;
    int n;
    const int16_t *d;
    if (!access("/run/sgo/ui-fg", F_OK)) return;          /* the interface plays its own click */
    if (!(d = sfx_data(SFX_TICK, &n)) || au_pcm_open(&p, card, 0, 256, 4, 1)) return;
    {   static int16_t buf[48000 / 10 * 2];               /* click + 100 ms of silence (drains without a pop) */
        int total = 48000 / 10;
        memset(buf, 0, sizeof buf);
        memcpy(buf, d, (size_t)(n < total ? n : total) * 4);
        au_pcm_write(&p, buf, total);
    }
    au_pcm_close(&p);
}

#define MAXFD 12
static int fds[MAXFD], nfd;
static void open_inputs(void)
{
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    for (int i = 0; i < nfd; ++i) close(fds[i]);
    nfd = 0;
    while (d && nfd < MAXFD && (e = readdir(d))) {
        char p[300];
        unsigned long keys[(KEY_MAX + 8 * sizeof(long)) / (8 * sizeof(long))], sw[(SW_MAX + 8 * sizeof(long)) / (8 * sizeof(long))];
        int fd;
        if (strncmp(e->d_name, "event", 5)) continue;
        snprintf(p, sizeof p, "/dev/input/%s", e->d_name);
        if ((fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) continue;
        memset(keys, 0, sizeof keys); memset(sw, 0, sizeof sw);
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        ioctl(fd, EVIOCGBIT(EV_SW, sizeof sw), sw);
        if (has_bit(keys, KEY_VOLUMEUP) || has_bit(keys, KEY_VOLUMEDOWN) || has_bit(keys, KEY_POWER) || has_bit(sw, SW_HEADPHONE_INSERT)) fds[nfd++] = fd;
        else close(fd);
    }
    if (d) closedir(d);
}

static void run(void)
{
    int power = 0, held = 0, android_was = 0;
    long next_rep = 0, save_at = 0, last_scan = ms();
    open_inputs();
    for (;;) {
        struct pollfd p[MAXFD];
        int timeout = 1000, android = !access("/run/sgo/android-active", F_OK);
        long now = ms();
        if (android != android_was) { if (!android) apply_all(); android_was = android; held = 0; }
        if (held && !android) timeout = next_rep > now ? (int)(next_rep - now) : 0;
        if (save_at) { long w = save_at - now; if (w <= 0) { save(); save_at = 0; } else if (w < timeout) timeout = (int)w; }
        for (int i = 0; i < nfd; ++i) { p[i].fd = fds[i]; p[i].events = POLLIN; p[i].revents = 0; }
        int r = poll(p, (nfds_t)nfd, timeout), do_step = 0, dir = 0;
        now = ms();
        if (r > 0) for (int i = 0; i < nfd; ++i) {
            struct input_event ev[16];
            ssize_t n;
            if (p[i].revents & (POLLERR | POLLHUP)) { last_scan = 0; continue; }
            while ((n = read(fds[i], ev, sizeof ev)) > 0)
                for (size_t k = 0; k < (size_t)n / sizeof ev[0]; ++k) {
                    struct input_event *e = &ev[k];
                    if (e->type == EV_SW && e->code == SW_HEADPHONE_INSERT) {
                        hp = e->value != 0;
                        if (!android) { au_route(card, hp); au_set_volume(card, level); publish(); }
                        LOG("áudio: %s", hp ? "fone de ouvido conectado" : "alto-falante");
                    }
                    if (e->type != EV_KEY || e->value == 2) continue;
                    if (e->code == KEY_POWER) power = e->value != 0;
                    if (e->code != KEY_VOLUMEUP && e->code != KEY_VOLUMEDOWN) continue;
                    if (!e->value) { held = 0; continue; }
                    if (android || (power && e->code == KEY_VOLUMEDOWN)) continue;   /* Android, or POWER + VOL- combo */
                    held = dir = e->code == KEY_VOLUMEUP ? 1 : -1;
                    next_rep = now + 420;
                    do_step = 1;               /* keep reading: a release in the same batch must not be lost */
                }
        }
        /* new input devices (USB / Bluetooth keyboards): rescan when idle, never while a key is held */
        if (!held && now - last_scan > 5000) {
            DIR *d = opendir("/dev/input");
            struct dirent *de;
            static int last_count = -1;
            int c = 0;
            while (d && (de = readdir(d))) c += !strncmp(de->d_name, "event", 5);
            if (d) closedir(d);
            if (c != last_count) { if (last_count >= 0) open_inputs(); last_count = c; }
            last_scan = now;
        }
        if (!do_step) {
            if (!held || android || now < next_rep) continue;
            next_rep = now + 110;
            dir = held;
        }
        if (dir) {
            {   /* the interface may have moved the slider since our last step */
                FILE *f = fopen("/run/sgo/volume", "r"); int l, h;
                if (f) { if (fscanf(f, "%d %d", &l, &h) == 2 && l >= 0 && l <= VOL_STEPS) level = l; fclose(f); }
            }
            int old = level;
            level += dir;
            if (level < 0) level = 0;
            if (level > VOL_STEPS) level = VOL_STEPS;
            if (level != old) { au_set_volume(card, level); publish(); save_at = now + 1500; click(); }
            else publish();          /* touch the file: the OSD shows the limit */
        }
    }
}

void sgo_audiod_start(const char *data_dir, void (*log)(const char *, ...))
{
    pid_t pid;
    logf_ = log;
    snprintf(state_file, sizeof state_file, "%s/state/volume", data_dir);
    if ((pid = fork()) != 0) return;
    prctl(PR_SET_NAME, "sgo-audiod");
    {   FILE *f = fopen(state_file, "r"); if (f) { if (fscanf(f, "%d", &level) != 1) level = 9; fclose(f); } }
    if (level < 0 || level > VOL_STEPS) level = 9;
    for (int i = 0; i < 100 && (card = au_find_card(0, 0)) < 0; ++i) { struct timespec t = { 0, 100000000 }; nanosleep(&t, 0); }
    {
        FILE *s = fopen("/run/sgo/status", "a");
        if (card < 0) { LOG("áudio: placa do console não encontrada (módulos de som do vendor?)"); if (s) { fputs("audio=sem-placa\n", s); fclose(s); } _exit(0); }
        apply_all();
        long dac = -1;
        au_ctl_get_int(card, "x DAC1 Playback Volume", &dac);
        LOG("áudio: placa %d pronta (%s), volume %d/%d, DAC1=%ld", card, hp ? "fone" : "alto-falante", level, VOL_STEPS, dac);
        if (s) { fprintf(s, "audio=ok card%d vol%d\n", card, level); fclose(s); }
    }
    sfx_init_data_only();
    run();
    _exit(0);
}
