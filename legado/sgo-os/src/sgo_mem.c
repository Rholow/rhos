/* SGO memory and performance manager (runs from init).
 *  - ZRAM: compressed RAM swap (lz4), sized from total RAM, highest priority
 *  - swapfile on the data volume: second tier, low priority
 *  - kernel virtual-memory tuning for a 4 GB handheld running games
 *  - CPU governor schedutil (scales inside the factory limit; the cap itself is set by the boot script)
 *  - KSM for duplicated pages between runtimes, THP only on request (madvise)
 *  - sgo-oomd: PSI-driven out-of-memory daemon (systemd-oomd equivalent); never kills init or the interface
 * Never changes clock limits or voltages. */
#define _GNU_SOURCE
#include "sgo_mem.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/swap.h>
#include <time.h>
#include <unistd.h>

static void (*logf_)(const char *, ...);
#define LOG(...) do { if (logf_) logf_(__VA_ARGS__); } while (0)

static int wr(const char *path, const char *v)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC), ok;
    if (fd < 0) return -1;
    ok = write(fd, v, strlen(v)) == (ssize_t)strlen(v);
    close(fd);
    return ok ? 0 : -1;
}
static long meminfo(const char *key)
{
    FILE *f = fopen("/proc/meminfo", "r");
    char line[128];
    long v = -1;
    size_t k = strlen(key);
    while (f && fgets(line, sizeof line, f)) if (!strncmp(line, key, k) && line[k] == ':') { v = atol(line + k + 1); break; }
    if (f) fclose(f);
    return v;
}

/* writes a swap signature (version 1) on an open fd covering `bytes` */
static int mkswap_fd(int fd, long long bytes)
{
    union { char page[4096]; struct { char boot[1024]; unsigned version, last_page, nr_bad; } h; } sw;
    memset(&sw, 0, sizeof sw);
    sw.h.version = 1; sw.h.last_page = (unsigned)(bytes / 4096 - 1);
    memcpy(sw.page + 4086, "SWAPSPACE2", 10);
    return pwrite(fd, &sw, sizeof sw, 0) == sizeof sw ? 0 : -1;
}

static void zram(long zram_mib)
{
    char b[64];
    int fd;
    if (zram_mib <= 0) return;
    if (access("/sys/block/zram0/disksize", F_OK)) { LOG("zram indisponível"); return; }
    wr("/sys/block/zram0/reset", "1");
    if (wr("/sys/block/zram0/comp_algorithm", "lz4")) wr("/sys/block/zram0/comp_algorithm", "lzo");
    wr("/sys/block/zram0/max_comp_streams", "4");
    snprintf(b, sizeof b, "%ldM", zram_mib);
    if (wr("/sys/block/zram0/disksize", b)) { LOG("zram: tamanho recusado"); return; }
    fd = open("/dev/zram0", O_WRONLY | O_CLOEXEC);
    if (fd < 0 || mkswap_fd(fd, (long long)zram_mib << 20)) { if (fd >= 0) close(fd); LOG("zram: assinatura falhou"); return; }
    close(fd);
    if (swapon("/dev/zram0", SWAP_FLAG_PREFER | (100 & SWAP_FLAG_PRIO_MASK))) LOG("zram: swapon: %s", strerror(errno));
    else LOG("zram ativo: %ld MiB lz4, prioridade 100", zram_mib);
}

static void swapfile(const char *data, long mib)
{
    char p[300];
    int fd;
    struct stat st;
    if (mib <= 0) return;
    snprintf(p, sizeof p, "%s/swapfile", data);
    fd = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) { LOG("swapfile: %s", strerror(errno)); return; }
    if (fstat(fd, &st) || st.st_size != (off_t)mib << 20) {
        if (ftruncate(fd, 0) || posix_fallocate(fd, 0, (off_t)mib << 20)) { LOG("swapfile: sem espaço para %ld MiB", mib); close(fd); unlink(p); return; }
    }
    if (mkswap_fd(fd, (long long)mib << 20)) { close(fd); LOG("swapfile: assinatura falhou"); return; }
    fsync(fd); close(fd);
    if (swapon(p, SWAP_FLAG_PREFER | (10 & SWAP_FLAG_PRIO_MASK))) LOG("swapfile: swapon: %s", strerror(errno));
    else LOG("swapfile ativo: %ld MiB em %s, prioridade 10", mib, p);
}

static void vm_tuning(void)
{
    /* zram makes swap cheap: swap anonymous memory early, read single pages, keep reclaim ahead of demand */
    wr("/proc/sys/vm/swappiness", "100");
    wr("/proc/sys/vm/page-cluster", "0");
    wr("/proc/sys/vm/vfs_cache_pressure", "80");
    wr("/proc/sys/vm/watermark_scale_factor", "125");
    wr("/proc/sys/vm/min_free_kbytes", "32768");
    wr("/proc/sys/vm/dirty_background_ratio", "5");
    wr("/proc/sys/vm/dirty_ratio", "15");
    wr("/proc/sys/vm/dirty_expire_centisecs", "1500");
    wr("/proc/sys/vm/stat_interval", "10");
    wr("/proc/sys/vm/overcommit_memory", "0");
    wr("/proc/sys/vm/oom_kill_allocating_task", "0");
    wr("/sys/kernel/mm/transparent_hugepage/enabled", "madvise");
    wr("/sys/kernel/mm/transparent_hugepage/defrag", "defer+madvise");
    wr("/sys/kernel/mm/ksm/pages_to_scan", "100");      /* only MADV_MERGEABLE areas are scanned: keep ksmd cheap */
    wr("/sys/kernel/mm/ksm/sleep_millisecs", "1000");
    wr("/sys/kernel/mm/ksm/run", "1");
    /* scheduler: interactive latency for games */
    wr("/proc/sys/kernel/sched_child_runs_first", "0");
    LOG("memória virtual ajustada (swappiness 100, page-cluster 0, watermark 125, KSM ligado, THP madvise)");
}

static void cpu_governor(void)
{
    char p[128];
    int n = 0;
    for (int c = 0; c < 8; ++c) {
        snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_governor", c);
        if (!wr(p, "schedutil")) ++n;
    }
    /* fast ramp up (input/frame spikes), slower ramp down (less frequency ping-pong); never above the factory cap */
    wr("/sys/devices/system/cpu/cpufreq/schedutil/up_rate_limit_us", "500");
    wr("/sys/devices/system/cpu/cpufreq/schedutil/down_rate_limit_us", "20000");
    wr("/sys/devices/system/cpu/cpufreq/policy0/schedutil/up_rate_limit_us", "500");
    wr("/sys/devices/system/cpu/cpufreq/policy0/schedutil/down_rate_limit_us", "20000");
    wr("/sys/devices/system/cpu/cpufreq/policy0/schedutil/rate_limit_us", "2000");
    if (n) LOG("CPU: governor schedutil em %d núcleos (limite de fábrica mantido)", n);
}

/* ---- sgo-oomd ---- */
static int protected_pid(int pid)
{
    char p[64], comm[64] = "";
    FILE *f;
    if (pid <= 2) return 1;
    snprintf(p, sizeof p, "/proc/%d/comm", pid);
    if ((f = fopen(p, "r"))) { if (!fgets(comm, sizeof comm, f)) comm[0] = 0; fclose(f); }
    comm[strcspn(comm, "\n")] = 0;
    return !strcmp(comm, "sgo-ui") || !strcmp(comm, "init") || !strcmp(comm, "sgo-oomd") || !strcmp(comm, "kthreadd") ||
           !strcmp(comm, "sgo-audiod") || !strcmp(comm, "sgo-svc") || !strcmp(comm, "sgo-logsave") || !strcmp(comm, "sgo-android") || !strcmp(comm, "sgo-bthci");
}

static int victim(void)
{
    DIR *d = opendir("/proc");
    struct dirent *e;
    int best = -1;
    long best_score = -1;
    while (d && (e = readdir(d))) {
        char p[64];
        FILE *f;
        long score = -1, rss = 0;
        int pid = atoi(e->d_name);
        if (pid <= 0 || protected_pid(pid)) continue;
        snprintf(p, sizeof p, "/proc/%d/oom_score", pid);
        if ((f = fopen(p, "r"))) { if (fscanf(f, "%ld", &score) != 1) score = -1; fclose(f); }
        snprintf(p, sizeof p, "/proc/%d/statm", pid);
        if ((f = fopen(p, "r"))) { long sz; if (fscanf(f, "%ld %ld", &sz, &rss) != 2) rss = 0; fclose(f); }
        if (rss <= 0) continue;                      /* kernel threads */
        if (score > best_score) { best_score = score; best = pid; }
    }
    if (d) closedir(d);
    return best;
}

static double psi_full_avg10(void)
{
    FILE *f = fopen("/proc/pressure/memory", "r");
    char line[256];
    double v = -1;
    while (f && fgets(line, sizeof line, f)) if (!strncmp(line, "full", 4)) { char *a = strstr(line, "avg10="); if (a) v = atof(a + 6); }
    if (f) fclose(f);
    return v;
}

/* ---- GPU cap by dock state (Nintendo factory limits: 460.8 MHz handheld, 768 MHz docked) ---- */
#define GPU_HANDHELD_HZ 460800000L
#define GPU_DOCKED_HZ   768000000L
static int docked(void)
{
    DIR *d = opendir("/sys/class/extcon");
    struct dirent *e;
    int dock = 0;
    while (d && (e = readdir(d))) {
        char p[300], line[128];
        FILE *f;
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "/sys/class/extcon/%s/state", e->d_name);
        if (!(f = fopen(p, "r"))) continue;
        while (fgets(line, sizeof line, f)) if (!strncmp(line, "DP=1", 4) || !strncmp(line, "DISP-DP=1", 9) || !strncmp(line, "HDMI=1", 6)) dock = 1;
        fclose(f);
    }
    if (d) closedir(d);
    return dock;
}
static char gpu_devfreq[200];
static void gpu_find(void)
{
    DIR *d = opendir("/sys/class/devfreq");
    struct dirent *e;
    while (d && (e = readdir(d))) if (strstr(e->d_name, "gpu") || strstr(e->d_name, "57000000")) { snprintf(gpu_devfreq, sizeof gpu_devfreq, "/sys/class/devfreq/%s", e->d_name); break; }
    if (d) closedir(d);
    /* nvgpu also links it from the GPU device (created on its first power-on) */
    if (!gpu_devfreq[0] && !access("/sys/devices/57000000.gpu/devfreq_dev/max_freq", F_OK)) snprintf(gpu_devfreq, sizeof gpu_devfreq, "/sys/devices/57000000.gpu/devfreq_dev");
}
static int gpu_state = -1;
static void gpu_cap(void)
{
    char p[260], v[32];
    int dock;
    if (!gpu_devfreq[0]) gpu_find();
    if (!gpu_devfreq[0]) return;
    dock = docked();
    if (dock == gpu_state) return;
    gpu_state = dock;
    snprintf(p, sizeof p, "%s/max_freq", gpu_devfreq);
    snprintf(v, sizeof v, "%ld", dock ? GPU_DOCKED_HZ : GPU_HANDHELD_HZ);
    if (wr(p, v)) LOG("GPU: não foi possível ajustar o limite (%s)", p);
    else LOG("GPU: %s -> limite %s MHz (limite de fábrica Nintendo)", dock ? "na dock" : "portátil", dock ? "768" : "460,8");
    FILE *s = fopen("/run/sgo/gpu_mode", "w");
    if (s) { fprintf(s, "%s %s\n", dock ? "dock" : "portatil", dock ? "768" : "460.8"); fclose(s); }
}

int sgo_gpu_cap_now(void)
{
    for (int i = 0; i < 20 && !gpu_devfreq[0]; ++i) { struct timespec t = { 0, 50000000 }; gpu_find(); if (!gpu_devfreq[0]) nanosleep(&t, 0); }
    if (!gpu_devfreq[0]) { LOG("GPU: devfreq não encontrado; limite fica pelo boot (768 MHz, dock)"); return 0; }
    gpu_state = -1;
    gpu_cap();
    return 1;
}

static void oomd_loop(void)
{
    struct timespec t = { 1, 0 };
    int hot = 0, tick = 0;
    prctl(PR_SET_NAME, "sgo-oomd");
    wr("/proc/self/oom_score_adj", "-1000");
    for (;;) {
        if (tick++ % 2 == 0) gpu_cap();
        double psi = psi_full_avg10();
        long avail = meminfo("MemAvailable"), total = meminfo("MemTotal"), sfree = meminfo("SwapFree"), stot = meminfo("SwapTotal");
        int low_mem = total > 0 && avail >= 0 && avail * 100 < total * 4;          /* < 4% available */
        int low_swap = stot <= 0 || sfree * 100 < stot * 10;                          /* < 10% swap free */
        /* like systemd-oomd defaults: sustained full memory pressure, or RAM and swap both exhausted */
        if ((psi >= 60.0) || (low_mem && low_swap)) ++hot; else hot = 0;
        if (hot >= 3) {
            int pid = victim();
            if (pid > 0) {
                char p[64], comm[64] = "?";
                FILE *f;
                snprintf(p, sizeof p, "/proc/%d/comm", pid);
                if ((f = fopen(p, "r"))) { if (!fgets(comm, sizeof comm, f)) {} fclose(f); comm[strcspn(comm, "\n")] = 0; }
                kill(pid, SIGKILL);
                LOG("sgo-oomd: memória esgotada (PSI %.1f, livre %ld MiB, swap livre %ld MiB): encerrado %s (%d)", psi, avail / 1024, sfree / 1024, comm, pid);
                FILE *s = fopen("/run/sgo/oomd_last", "w");
                if (s) { fprintf(s, "%s\n", comm); fclose(s); }
            }
            hot = 0;
        }
        nanosleep(&t, 0);
    }
}

void sgo_mem_setup(const char *data_dir, int persistent, long zram_req, long swap_req, void (*log)(const char *, ...))
{
    long total_mib = meminfo("MemTotal") / 1024, zram_mib, swap_mib;
    pid_t pid;
    logf_ = log;
    zram_mib = zram_req >= 0 ? zram_req : total_mib / 2;          /* default: half of RAM */
    if (zram_mib > 4096) zram_mib = 4096;
    /* swapfile only on a persistent volume, 1 GiB, lowest priority: it lives on ext4 over loop over the FAT32 card,
       which is slow and allocates memory itself, so it is a last reserve behind ZRAM (sgo.swapfile=<MiB> changes it) */
    swap_mib = swap_req >= 0 ? swap_req : (persistent ? 1024 : 0);
    vm_tuning();
    cpu_governor();
    zram(zram_mib);
    swapfile(data_dir, swap_mib);
    wr("/proc/self/oom_score_adj", "-1000");
    if ((pid = fork()) == 0) { oomd_loop(); _exit(0); }
    if (pid > 0) LOG("sgo-oomd iniciado (PSI memória + RAM/swap)");
}
