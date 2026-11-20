/* RhOS system clock.
 * The kernel sets the time from the Tegra PMC RTC (rtc1), which loses power when the console is off: every boot
 * started in the year 2000, and TLS (Steam, Play Store) refuses certificates "not yet valid".
 * The battery-backed RTC of the MAX77620 PMIC keeps running, but Horizon keeps its own offset on top of it, so
 * RhOS NEVER writes it. Instead:
 *   - when the network service sets the clock from the internet it writes <data>/home/linux/.rhos-net/clock-synced;
 *     RhOS then stores offset = real time - MAX77620 time in <data>/state/rtc_offset;
 *   - at boot: time = MAX77620 time + stored offset (exact even after weeks off), or, before the first internet
 *     sync, the last time RhOS saw (<data>/state/clock), so it never goes back in time.
 * Read-only on the PMIC; no clock or voltage changes. */
#define _GNU_SOURCE
#include "sgo_clock.h"
#include <dirent.h>
#include <fcntl.h>
#include <linux/rtc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define BUILD_FLOOR 1794960000L     /* 2026-11-18 00:00 UTC: no real clock can be earlier than this build */

static void (*say)(const char *, ...);
static const char *data;
/* test hooks (tests/test_clock.c): fake PMIC clock and a recorder instead of settimeofday */
long (*sgo_clock_pmic_hook)(void);
int (*sgo_clock_set_hook)(long);

/* /dev/rtcN of the battery-backed PMIC RTC (name contains "max77620"); -1 if absent */
static int pmic_rtc(char *dev, size_t n)
{
    DIR *d = opendir("/sys/class/rtc");
    struct dirent *e;
    int found = -1;
    while (d && (e = readdir(d))) {
        char p[300], name[64] = "";
        FILE *f;
        if (strncmp(e->d_name, "rtc", 3)) continue;
        snprintf(p, sizeof p, "/sys/class/rtc/%s/name", e->d_name);
        if ((f = fopen(p, "r"))) { if (!fgets(name, sizeof name, f)) name[0] = 0; fclose(f); }
        if (strstr(name, "max77620") || strstr(name, "max7762")) { snprintf(dev, n, "/dev/%s", e->d_name); found = 0; break; }
    }
    if (d) closedir(d);
    return found;
}

/* seconds of the PMIC RTC, or -1 */
long sgo_clock_pmic(void)
{
    char dev[64];
    struct rtc_time r;
    struct tm tm;
    int fd;
    if (pmic_rtc(dev, sizeof dev)) return -1;
    if ((fd = open(dev, O_RDONLY | O_CLOEXEC)) < 0) return -1;
    memset(&r, 0, sizeof r);
    if (ioctl(fd, RTC_RD_TIME, &r)) { close(fd); return -1; }
    close(fd);
    memset(&tm, 0, sizeof tm);
    tm.tm_sec = r.tm_sec; tm.tm_min = r.tm_min; tm.tm_hour = r.tm_hour;
    tm.tm_mday = r.tm_mday; tm.tm_mon = r.tm_mon; tm.tm_year = r.tm_year;
    return (long)timegm(&tm);
}

static long read_long(const char *rel, int *ok)
{
    char p[300];
    long v = 0;
    FILE *f;
    snprintf(p, sizeof p, "%s/%s", data, rel);
    *ok = 0;
    if ((f = fopen(p, "r"))) { *ok = fscanf(f, "%ld", &v) == 1; fclose(f); }
    return v;
}
static void write_long(const char *rel, long v)
{
    char p[300], t[310];
    FILE *f;
    snprintf(p, sizeof p, "%s/state", data); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/%s", data, rel); snprintf(t, sizeof t, "%s.tmp", p);
    if ((f = fopen(t, "w"))) { fprintf(f, "%ld\n", v); fflush(f); fsync(fileno(f)); fclose(f); rename(t, p); }
}
static void set_now(long t, const char *why)
{
    struct timeval tv = { t, 0 };
    char b[40];
    time_t tt = t;
    struct tm tm;
    if (sgo_clock_set_hook ? sgo_clock_set_hook(t) : settimeofday(&tv, 0)) { if (say) say("relógio: não foi possível ajustar (%s)", why); return; }
    gmtime_r(&tt, &tm); strftime(b, sizeof b, "%Y-%m-%d %H:%M:%S", &tm);
    if (say) say("relógio: %s UTC (%s)", b, why);
}

void sgo_clock_restore(const char *data_dir, void (*log)(const char *, ...))
{
    int ok_off, ok_last;
    long pm, off, last, now = time(0);
    data = data_dir; say = log;
    pm = sgo_clock_pmic_hook ? sgo_clock_pmic_hook() : sgo_clock_pmic();
    off = read_long("state/rtc_offset", &ok_off);
    last = read_long("state/clock", &ok_last);
    if (pm > 0 && ok_off && pm + off > BUILD_FLOOR) set_now(pm + off, "relógio com bateria + ajuste da internet");
    else if (ok_last && last > now) set_now(last, "última hora conhecida; ajusta pela internet ao conectar");
    else if (now < BUILD_FLOOR) set_now(BUILD_FLOOR, "data mínima; ajusta pela internet ao conectar");
}

/* background: learns the PMIC offset after each internet sync and remembers the last known time */
void sgo_clock_keeper(void)
{
    char synced[300];
    long seen = 0;
    if (fork() != 0) return;
    prctl(PR_SET_NAME, "sgo-clock");
    if (nice(19) < 0) {}
    snprintf(synced, sizeof synced, "%s/home/linux/.rhos-net/clock-synced", data);
    for (int tick = 0;; ++tick) {
        struct stat st;
        if (!stat(synced, &st) && st.st_mtime != seen) {
            long pm = sgo_clock_pmic(), now = time(0);
            seen = st.st_mtime;
            if (pm > 0 && now > BUILD_FLOOR) { write_long("state/rtc_offset", now - pm); if (say) say("relógio: ajuste do relógio com bateria salvo (%+ld s)", now - pm); }
            write_long("state/clock", now);
        }
        if (tick % 10 == 0 && time(0) > BUILD_FLOOR) write_long("state/clock", time(0));    /* every 5 min */
        sleep(30);
    }
}

void sgo_clock_save(void) { if (data && time(0) > BUILD_FLOOR) write_long("state/clock", time(0)); }
