/* sgo-android: runs the official LineageOS 22.2 (Android 15) userspace as a container on the SGO kernel,
 * which is the same LineageOS kernel build its NVIDIA drivers were made for. No reboot.
 *
 *  - partitions come from images on the card: rhos/android/{system,system_ext,product,odm}.img + /vendor (rhos/vendor.img)
 *  - Android data lives in the SGO data volume: <SGO_ROOT>/android/data
 *  - Android never gets the card or eMMC block devices (device cgroup denies MMC major 179)
 *  - writes to the CPU overclock switch that LineageOS enables are discarded (factory clocks are kept)
 *  - HOME returns to RhOS (and holding POWER + VOLUME DOWN for 2 s, kept as a fallback)
 * Log: <SGO_ROOT>/android/sgo-android.log
 * Never touches eMMC/NAND; never changes clocks or voltages. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/loop.h>
#include <poll.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/klog.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include "sgo_container.h"
#include "sgo_android_bg.h"
#include <sys/sysmacros.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define IMG "/sgo/sd/rhos/android"
#define R "/run/sgo-android/root"
static FILE *lg;
static char data_root[300];

static void say(const char *fmt, ...)
{
    va_list ap;
    char b[600];
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    fprintf(stderr, "[sgo-android] %s\n", b);
    if (lg) { fprintf(lg, "%s\n", b); fflush(lg); }
}

static pid_t android_init_pid;     /* Android's init (PID 1 of the container), seen from the RhOS side */
/* RhOS 2.4 "Parte 2" (experimental, off unless rhos/android-rede-propria exists on the card): Android in its own
   network namespace, wired to RhOS by a veth pair (eth0 in Android) with DHCP + NAT (runtime android-net).
   RhOS keeps its Wi-Fi; Android's own Wi-Fi is switched off. */
#define OWN_NET_FLAG "/sgo/sd/rhos/android-rede-propria"
static int own_net;
static pid_t net_runner;
static pid_t rt_spawn(const char *script, const char *arg)   /* runtime script (iptables/dnsmasq live in the runtime) */
{
    pid_t p = fork();
    if (p == 0) {
        char *argv[] = { "/sgo/bin/sgo-rt", "linux", (char *)script, (char *)arg, 0 }, *envp[] = { "PATH=/usr/sbin:/usr/bin:/sbin:/bin", "SGO_BG=1", 0 };
        int z = open("/dev/null", O_RDWR);
        if (z >= 0) { dup2(z, 0); dup2(z, 1); }
        execve(argv[0], argv, envp);
        _exit(127);
    }
    return p;
}
static int rt_run(const char *script, const char *arg)
{
    pid_t p = rt_spawn(script, arg);
    int st;
    if (p < 0) return -1;
    while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
/* veth into Android's netns, then "android-net run" (NAT rules + DHCP/DNS, alive while Android runs) */
static int own_net_up(pid_t pid)
{
    int st;
    if (rhos_veth(pid)) return -1;
    if ((net_runner = rt_spawn("/usr/lib/sgo/android-net", "run")) < 0) return -1;
    for (int i = 0; i < 30; ++i) {          /* 3 s: still running = dnsmasq is serving */
        struct timespec t = { 0, 100000000 };
        if (waitpid(net_runner, &st, WNOHANG) == net_runner) { net_runner = 0; errno = EIO; return -1; }
        nanosleep(&t, 0);
    }
    return 0;
}
/* Native store test (rhos/loja-teste): what the RhOS store backend (runtime play-cli) needs from the container,
   copied into RAM only (/run/sgo/rhos-play, 0700; the runtime sees it read-only at /sgo-run/rhos-play):
   the AccountManager database (account + its token), the GSF device ID and the container's build properties. */
#define STORE_FLAG "/sgo/sd/rhos/loja-teste"
static int android_sh(const char *cmd, char *out, size_t n);
static int copy_file_mode(const char *src, const char *dst, mode_t m)
{
    int in = open(src, O_RDONLY | O_CLOEXEC), out, ok = 0;
    char b[65536];
    ssize_t n;
    if (in < 0) return -1;
    if ((out = open(dst, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, m)) < 0) { close(in); return -1; }
    while ((n = read(in, b, sizeof b)) > 0) if (write(out, b, (size_t)n) != n) { ok = -1; break; }
    close(in); close(out);
    return ok;
}
/* RhOS 2.5: the Loja tab is on for everyone (the self-test above stays behind rhos/loja-teste). The container's
   build properties are also kept in <data>/android/build.prop, so the interface can prepare the store after a
   reboot without starting Android (sgo-ui store_prepare). */
static void store_export(int with_props)
{
    char s[460], d[200];
    static const char *sfx[] = { "", "-wal", "-shm" };
    mkdir("/run/sgo/rhos-play", 0700);
    for (int i = 0; i < 3; ++i) {
        snprintf(s, sizeof s, "%s/android/data/system_ce/0/accounts_ce.db%s", data_root, sfx[i]);
        snprintf(d, sizeof d, "/run/sgo/rhos-play/accounts.db%s", sfx[i]);
        if (copy_file_mode(s, d, 0600) && i == 0) unlink(d);
    }
    snprintf(s, sizeof s, "%s/android/gsf_id", data_root);
    copy_file_mode(s, "/run/sgo/rhos-play/gsf_id", 0600);
    if (with_props) {
        static char out[65536];
        FILE *f;
        if (!android_sh("getprop", out, sizeof out) && (f = fopen("/run/sgo/rhos-play/build.prop", "w"))) {
            for (char *l = strtok(out, "\n"); l; l = strtok(0, "\n")) {        /* "[key]: [value]" -> key=value */
                char *k = strchr(l, '['), *ke = k ? strstr(k, "]: [") : 0, *ve = ke ? strrchr(ke, ']') : 0;
                if (k && ke && ve && ve > ke + 3) { *ke = 0; *ve = 0; fprintf(f, "%s=%s\n", k + 1, ke + 4); }
            }
            fclose(f);
            snprintf(s, sizeof s, "%s/android/build.prop", data_root);
            copy_file_mode("/run/sgo/rhos-play/build.prop", s, 0644);
        }
    }
}
/* Loja: silent installs/removals queued by the interface and the runtime backend (see sgo_store_queue.h) */
static void say(const char *fmt, ...);
#include "sgo_store_queue.h"
static int install_only;        /* "sgo-android --install": run the Loja queue and go back to RhOS */
static time_t install_done;     /* when the queue finished in --install mode (Android writes its package list ~10 s later) */
static void store_queue(void)
{
    char st[400], ad[400];
    int n;
    snprintf(st, sizeof st, "%s/home/linux/.rhos-play", data_root);
    snprintf(ad, sizeof ad, "%s/android/data", data_root);
    n = store_queue_run(st, ad, android_sh, say);
    if (n) say("loja: %d app(s) instalado(s)/removido(s)", n);
    if (install_only) install_done = time(0);
}
static void store_selftest(void)     /* after Android stops: runs in the background, result in rhos/logs/loja.log */
{
    if (access(STORE_FLAG, F_OK) || access("/run/sgo/rhos-play/accounts.db", F_OK)) return;
    if (fork() == 0) {
        setsid();
        if (fork() == 0) {
            char *argv[] = { "/sgo/bin/sgo-rt", "linux", "/usr/lib/sgo/play-cli", "selftest", 0 }, *envp[] = { "SGO_BG=1", 0 };
            int z = open("/dev/null", O_RDWR);
            if (z >= 0) { dup2(z, 0); dup2(z, 1); dup2(z, 2); }
            execve(argv[0], argv, envp);
        }
        _exit(0);
    }
    say("loja nativa (teste): autoteste iniciado (resultado em rhos/logs/loja.log)");
}
static void own_net_down(void)
{
    int st;
    /* SIGKILL to sgo-rt: its PID 1 dies by PDEATHSIG and with it every process of that session (dnsmasq) */
    if (net_runner > 0) { kill(net_runner, SIGKILL); while (waitpid(net_runner, &st, 0) < 0 && errno == EINTR) {} net_runner = 0; }
    rt_run("/usr/lib/sgo/android-net", "down");
}
static int mkdirs(const char *p, mode_t m)
{
    char t[400];
    snprintf(t, sizeof t, "%s", p);
    for (char *s = t + 1; *s; ++s) if (*s == '/') { *s = 0; mkdir(t, m); *s = '/'; }
    return mkdir(t, m) && errno != EEXIST ? -1 : 0;
}

static int loop_ro(const char *image, char *out, size_t n)
{
    int ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC), num, fd, img;
    num = ctl >= 0 ? ioctl(ctl, LOOP_CTL_GET_FREE) : -1;
    if (ctl >= 0) close(ctl);
    if (num < 0 || (img = open(image, O_RDONLY | O_CLOEXEC)) < 0) return -1;
    snprintf(out, n, "/dev/loop%d", num);
    if (access(out, F_OK)) mknod(out, S_IFBLK | 0600, makedev(7, num));
    fd = open(out, O_RDONLY | O_CLOEXEC);
    if (fd < 0 || ioctl(fd, LOOP_SET_FD, img)) { if (fd >= 0) close(fd); close(img); return -1; }
    { struct loop_info64 li; memset(&li, 0, sizeof li); li.lo_flags = LO_FLAGS_AUTOCLEAR; ioctl(fd, LOOP_SET_STATUS64, &li); }
    close(img);
    return fd;   /* keep open until mounted: autoclear detaches the loop on its last close */
}

static int mount_img(const char *name, const char *dst)
{
    char img[200], dev[32];
    snprintf(img, sizeof img, IMG "/%s.img", name);
    if (access(img, R_OK)) { say("imagem ausente: %s", img); return -1; }
    int lf = loop_ro(img, dev, sizeof dev), bad;
    if (lf < 0) { say("%s: sem loop: %s", name, strerror(errno)); return -1; }
    bad = mount(dev, dst, "ext4", MS_RDONLY | MS_NODEV, "");
    if (bad) say("%s: não montou em %s: %s", name, dst, strerror(errno));
    close(lf);
    return bad ? -1 : 0;
}


/* Mounts done by Android's first stage init (which we replace), inside the container root. */
static int first_stage(void)
{
    char p[300];
    static const char *imgs[][2] = { { "system_ext", R "/system_ext" }, { "product", R "/product" }, { "odm", R "/odm" } };
    mkdirs(R, 0755);
    if (mount("tmpfs", "/run/sgo-android", "tmpfs", MS_NOSUID, "mode=0755") && errno != EBUSY) {}
    mkdirs(R, 0755);
    if (mount_img("system", R)) return -1;                       /* system-as-root */
    for (int i = 0; i < 3; ++i) if (mount_img(imgs[i][0], imgs[i][1]) && strcmp(imgs[i][0], "odm")) return -1;
    if (mount("/vendor", R "/vendor", 0, MS_BIND | MS_RDONLY, 0)) { say("vendor: %s (rhos/vendor.img montado?)", strerror(errno)); return -1; }
    mount(0, R "/vendor", 0, MS_REMOUNT | MS_BIND | MS_RDONLY, 0);
    snprintf(p, sizeof p, "%s/android/data", data_root); mkdirs(p, 0771); if (chown(p, 1000, 1000)) {}
    if (mount(p, R "/data", 0, MS_BIND, 0)) { say("data: %s", strerror(errno)); return -1; }
    snprintf(p, sizeof p, "%s/android/cache", data_root); mkdirs(p, 0770); if (chown(p, 1000, 2001)) {}
    mount(p, R "/cache", 0, MS_BIND, 0);
    snprintf(p, sizeof p, "%s/android/metadata", data_root); mkdirs(p, 0771);
    mount(p, R "/metadata", 0, MS_BIND, 0);
    mount("tmpfs", R "/dev", "tmpfs", MS_NOSUID, "mode=0755");
    mkdir(R "/dev/pts", 0755); mount("devpts", R "/dev/pts", "devpts", MS_NOSUID | MS_NOEXEC, "gid=5,mode=0620,ptmxmode=0666,newinstance");
    mkdir(R "/dev/socket", 0755);
    mknod(R "/dev/kmsg", S_IFCHR | 0600, makedev(1, 11));
    mknod(R "/dev/null", S_IFCHR | 0666, makedev(1, 3));
    mknod(R "/dev/random", S_IFCHR | 0666, makedev(1, 8));
    mknod(R "/dev/urandom", S_IFCHR | 0666, makedev(1, 9));
    mknod(R "/dev/ptmx", S_IFCHR | 0666, makedev(5, 2));
    mknod(R "/dev/kmsg_debug", S_IFCHR | 0600, makedev(1, 11));
    /* Nodes Android needs before its ueventd finishes the coldboot: "apexd --bootstrap" (early-init, declared
       reboot_on_failure) attaches every APEX through /dev/loop-control + /dev/block/loopN at once; on a phone the
       first stage left them behind, here /dev is a fresh tmpfs. RhOS itself already uses ~35 loop devices
       (data volume pieces, vendor, runtime, Android images), so Android's ones get high numbers: 256 nodes.
       ueventd later fixes owner/mode/SELinux label of every node that already exists. MMC (major 179) stays
       blocked by the device cgroup. */
    mkdir(R "/dev/block", 0755);
    mknod(R "/dev/loop-control", S_IFCHR | 0660, makedev(10, 237));
    mknod(R "/dev/device-mapper", S_IFCHR | 0660, makedev(10, 236));
    for (int i = 0; i < 256; ++i) { char n[48]; snprintf(n, sizeof n, R "/dev/block/loop%d", i); mknod(n, S_IFBLK | 0660, makedev(7, (unsigned)i)); }
    {   /* misc devices with dynamic minors: binder (system, hw, vendor), ashmem, fuse, uinput, tun */
        static const char *misc[][2] = { { "binder", "0666" }, { "hwbinder", "0666" }, { "vndbinder", "0666" }, { "ashmem", "0666" },
                                         { "fuse", "0666" }, { "uinput", "0660" }, { "tun", "0660" } };
        for (unsigned i = 0; i < sizeof misc / sizeof misc[0]; ++i) {
            char sp[96], dp[96], v[32] = "";
            unsigned ma, mi;
            FILE *f;
            snprintf(sp, sizeof sp, "/sys/class/misc/%s/dev", misc[i][0]);
            if (!(f = fopen(sp, "r"))) continue;
            if (fgets(v, sizeof v, f) && sscanf(v, "%u:%u", &ma, &mi) == 2) {
                snprintf(dp, sizeof dp, R "/dev/%s", misc[i][0]);
                mknod(dp, S_IFCHR | (mode_t)strtol(misc[i][1], 0, 8), makedev(ma, mi));
            }
            fclose(f);
        }
        mkdir(R "/dev/net", 0755);
        if (!access(R "/dev/tun", F_OK)) { if (rename(R "/dev/tun", R "/dev/net/tun")) {} }
    }
    mount("/sys", R "/sys", 0, MS_BIND | MS_REC, 0);
    /* Android's first stage init (replaced here) mounts selinuxfs; without it init aborts with
       "SELinux: Could not load policy: No such file or directory" (RhOS 1.0.1, exit code 129).
       The policy is loaded permissive (androidboot.selinux=permissive, userdebug build): the RhOS side is
       never denied anything. */
    if (mount("selinuxfs", R "/sys/fs/selinux", "selinuxfs", MS_NOSUID | MS_NOEXEC, 0) && errno != EBUSY) {
        say("selinuxfs: %s", strerror(errno));
        if (access(R "/sys/fs/selinux/load", F_OK)) return -1;
    }
    /* fstab for the container: /data, /cache and the partitions are already mounted (first_stage_mount entries
       that are mounted are skipped by fs_mgr); no eMMC/SD block devices, no zram (RhOS already runs one) */
    {
        FILE *f = fopen("/run/sgo-android/fstab.nx", "w");
        if (f) {
            fputs("system /system ext4 ro,barrier=1 wait,first_stage_mount\n"
                  "system_ext /system_ext ext4 ro,barrier=1 wait,first_stage_mount\n"
                  "vendor /vendor ext4 ro,barrier=1 wait,first_stage_mount\n"
                  "product /product ext4 ro,barrier=1 wait,first_stage_mount\n"
                  "odm /odm ext4 ro,barrier=1 wait,first_stage_mount\n"
                  "/dev/block/by-name/cache /cache ext4 noatime,nosuid,nodev wait,formattable,first_stage_mount\n"
                  "/dev/block/by-name/userdata /data ext4 noatime,nosuid,nodev wait,formattable,first_stage_mount\n"
                  "/devices/70090000.xusb/usb* auto auto defaults voldmanaged=usbdrive:auto\n", f);
            fclose(f);
            if (mount("/run/sgo-android/fstab.nx", R "/vendor/etc/fstab.nx", 0, MS_BIND, 0)) say("fstab do contêiner: %s", strerror(errno));
        }
    }
    mount("tmpfs", R "/mnt", "tmpfs", MS_NOSUID | MS_NOEXEC | MS_NODEV, "mode=0755,uid=0,gid=1000");
    mkdir(R "/mnt/vendor", 0755); mkdir(R "/mnt/product", 0755);
    mount("tmpfs", R "/debug_ramdisk", "tmpfs", MS_NOSUID | MS_NOEXEC | MS_NODEV, "mode=0755,uid=0,gid=0");
    mount("tmpfs", R "/apex", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,uid=0,gid=0");
    /* Android 15: SetupMountNamespaces bind-mounts /bootstrap-apex; without a mount there the second stage dies
       ("Failed to bind mount /bootstrap-apex", InitFatalReboot = exit code 129 seen in the 2.0.1 test) */
    mount("tmpfs", R "/bootstrap-apex", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,uid=0,gid=0");
    mount("tmpfs", R "/second_stage_resources", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,uid=0,gid=0");
    mount("tmpfs", R "/linkerconfig", "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "mode=0755,uid=0,gid=0");
    /* RhOS loading animation instead of LineageOS's while the app starts (native mode: the user sees RhOS, then the app) */
    if (!access("/sgo/android/bootanimation.zip", R_OK) && !access(R "/product/media/bootanimation.zip", F_OK))
        mount("/sgo/android/bootanimation.zip", R "/product/media/bootanimation.zip", 0, MS_BIND | MS_RDONLY, 0);
    /* factory clocks: LineageOS writes 1 to this switch; inside SGO the write goes nowhere */
    if (!access(R "/sys/kernel/tegra_cpufreq/overclock", F_OK)) mount("/dev/null", R "/sys/kernel/tegra_cpufreq/overclock", 0, MS_BIND, 0);
    /* the kernel command line Android reads (hardware name selects init.nx.rc and the NVIDIA HALs) */
    {
        FILE *f = fopen("/run/sgo-android/cmdline", "w");
        if (f) { fprintf(f, "androidboot.hardware=nx androidboot.hardware.sku=fric androidboot.dtb_idx=3 androidboot.modem=none "
                            "androidboot.selinux=permissive androidboot.serialno=SGO0000000000 androidboot.bootloader=sgo\n"); fclose(f); }
    }
    return 0;
}

/* devices cgroup: Android may not open MMC block devices (card / eMMC) at all */
static int put_chk(const char *path, const char *v)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC), ok;
    if (fd < 0) return -1;
    ok = write(fd, v, strlen(v)) == (ssize_t)strlen(v);
    close(fd);
    return ok ? 0 : -1;
}
static int deny_mmc(pid_t pid)
{
    char b[32];
    if (access("/sys/fs/cgroup/devices/devices.deny", F_OK)) {
        mkdir("/sys/fs/cgroup", 0755);
        mount("tmpfs", "/sys/fs/cgroup", "tmpfs", 0, "mode=0755");
        mkdir("/sys/fs/cgroup/devices", 0755);
        if (mount("cgroup", "/sys/fs/cgroup/devices", "cgroup", 0, "devices")) { say("cgroup devices indisponível: %s", strerror(errno)); return -1; }
    }
    mkdir("/sys/fs/cgroup/devices/sgo-android", 0755);
    snprintf(b, sizeof b, "%d", pid);
    if (put_chk("/sys/fs/cgroup/devices/sgo-android/devices.deny", "b 179:* rwm") ||
        put_chk("/sys/fs/cgroup/devices/sgo-android/cgroup.procs", b)) { say("cgroup devices: não aplicou: %s", strerror(errno)); return -1; }
    say("acesso ao cartão/eMMC bloqueado para o Android (cgroup devices, major 179)");
    return 0;
}

/* Runs a shell command inside the Android root (outside its PID namespace; binder works across). */
static int android_sh(const char *cmd, char *out, size_t n)
{
    int pfd[2], st;
    pid_t pid;
    size_t got = 0;
    if (out && n) out[0] = 0;
    if (pipe(pfd)) return -1;
    if ((pid = fork()) == 0) {
        char *argv[] = { "/system/bin/sh", "-c", (char *)cmd, 0 };
        char *envp[] = { "PATH=/product/bin:/apex/com.android.runtime/bin:/apex/com.android.art/bin:/system_ext/bin:/system/bin:/system/xbin:/odm/bin:/vendor/bin",
                         "ANDROID_ROOT=/system", "ANDROID_DATA=/data", "ANDROID_STORAGE=/storage", "ANDROID_ART_ROOT=/apex/com.android.art",
                         "ANDROID_I18N_ROOT=/apex/com.android.i18n", "ANDROID_TZDATA_ROOT=/apex/com.android.tzdata", "BOOTCLASSPATH=", 0 };
        dup2(pfd[1], 1); close(pfd[0]); close(pfd[1]);
        { int z = open("/dev/null", O_WRONLY); if (z >= 0) dup2(z, 2); }
        /* run inside Android's own mount namespace (that of its init: APEXes mounted, real root) */
        {
            char ns[64];
            int nf;
            snprintf(ns, sizeof ns, "/proc/%d/ns/mnt", (int)android_init_pid);
            if (android_init_pid <= 0 || (nf = open(ns, O_RDONLY | O_CLOEXEC)) < 0 || setns(nf, CLONE_NEWNS) || chdir("/")) _exit(126);
        }
        execve(argv[0], argv, envp);
        _exit(127);
    }
    close(pfd[1]);
    if (pid < 0) { close(pfd[0]); return -1; }
    for (;;) {
        char b[512];
        ssize_t r = read(pfd[0], b, sizeof b);
        if (r <= 0) break;
        if (out && got + 1 < n) { size_t c = (size_t)r < n - 1 - got ? (size_t)r : n - 1 - got; memcpy(out + got, b, c); got += c; out[got] = 0; }
    }
    close(pfd[0]);
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

static const char *launch_pkg;
static int booted;
/* After Android finishes booting: open the app chosen in the RhOS Android tab and refresh the tab's app list. */
static void save_app_list(void);
static void android_tick(void)
{
    static time_t last;
    char out[16384], p[400];
    static int wifi_handed;
    if (booted || time(0) - last < 2) return;
    last = time(0);
    if (own_net && !wifi_handed) {   /* own network: Android uses eth0; its Wi-Fi stays off, RhOS keeps the chip */
        char w[64] = "";
        android_sh("getprop init.svc.wificond", w, sizeof w);
        if (w[0] && w[0] != '\n') { say("rede própria: Wi-Fi do Android desligado (%d)", android_sh("cmd wifi set-wifi-enabled disabled", 0, 0)); wifi_handed = 1; }
    }
    if (!own_net && !wifi_handed) {     /* Android's Wi-Fi stack is starting: the RhOS Wi-Fi service lets go of the chip */
        char w[64] = "";
        android_sh("getprop init.svc.wificond; getprop init.svc.vendor.wifi_hal_legacy", w, sizeof w);
        if (w[0] && w[0] != '\n') {
            FILE *f;
            snprintf(p, sizeof p, "%s/home/linux/.rhos-net/pause", data_root);
            if ((f = fopen(p, "w"))) fclose(f);
            wifi_handed = 1;
            say("Wi-Fi entregue ao Android");
        }
    }
    if (android_sh("getprop sys.boot_completed", out, sizeof out) || out[0] != '1') return;
    booted = 1;
    say("Android pronto (sys.boot_completed=1)");
    store_export(1);
    /* integrated mode: Android's own home screen never shows. Without Trebuchet, Android falls back to a blank
       placeholder home (FallbackHome) - black until the app appears, and the signal to return to RhOS */
    android_sh("pm disable-user --user 0 com.android.launcher3 >/dev/null 2>&1", 0, 0);
    store_queue();          /* apps chosen in the Loja tab: installed before the app opens */
    if (launch_pkg && *launch_pkg) {
        char cmd[300];
        snprintf(cmd, sizeof cmd, "monkey -p '%s' -c android.intent.category.LAUNCHER 1", launch_pkg);
        say("abrindo %s: código %d", launch_pkg, android_sh(cmd, 0, 0));
    }
    save_app_list();
}

/* Third-party apps (games, apps installed from the Play Store) for the RhOS Android tab */
static void save_app_list(void)
{
    static char out[16384];
    char p[400];
    FILE *f;
    if (android_sh("pm list packages -3", out, sizeof out)) return;
    snprintf(p, sizeof p, "%s/android/apps.tsv", data_root);
    if ((f = fopen(p, "w"))) {
        for (char *l = strtok(out, "\n"); l; l = strtok(0, "\n")) if (!strncmp(l, "package:", 8)) fprintf(f, "%s\n", l + 8);
        fclose(f);
    }
}

/* Native mode: the app chosen in RhOS is all the user sees. Android's own home screen means "the user left the
   app" (HOME button, back out of the app, app closed): RhOS takes the screen back. */
static int native_exit;
static void native_tick(void)
{
    static time_t last, launched;
    static char home[128];
    static int seen_app;
    char out[2048], *f, pkg[160];
    if (!booted || !launch_pkg || !*launch_pkg || native_exit || time(0) == last) return;
    last = time(0);
    if (!launched) launched = time(0);
    if (!home[0]) {     /* the launcher package (Trebuchet on LineageOS) */
        if (!android_sh("cmd package resolve-activity --brief -a android.intent.action.MAIN -c android.intent.category.HOME | tail -n 1", out, sizeof out)) {
            char *s = strchr(out, '/');
            if (s) { *s = 0; snprintf(home, sizeof home, "%s", out); say("tela inicial do Android: %s (ao aparecer, volta ao RhOS)", home); }
        }
        if (!home[0]) return;
    }
    if (android_sh("dumpsys window | grep -m1 mCurrentFocus", out, sizeof out) || !(f = strstr(out, " u0 "))) return;
    {   int k = 0; f += 4; while (*f && *f != '/' && *f != '}' && k < 159) pkg[k++] = *f++; pkg[k] = 0; }
    if (!strcmp(pkg, launch_pkg)) seen_app = 1;
    /* the launcher in front: after the app showed up, or 25 s after launching it (it never opened) */
    if (!strcmp(pkg, home) && (seen_app || time(0) - launched > 25)) {
        say("o app saiu (tela inicial do Android): voltando ao RhOS");
        save_app_list();
        native_exit = 1;
    }
}

/* Google Services Framework ID: what Google's official registration of uncertified devices asks for
   (https://www.google.com/android/uncertified). Play Services creates it a little after the first boot,
   so it is polled until found. The RhOS Android tab shows it with a QR code to that page. */
static void gsf_tick(void)
{
    static time_t last;
    static int done;
    char gsf[1024], p[400];
    if (!booted || done || time(0) - last < 10) return;
    last = time(0);
    if (android_sh("content query --uri content://com.google.android.gsf.gservices --where \"name='android_id'\"", gsf, sizeof gsf)) return;
    char *v = strstr(gsf, "value=");
    if (!v) return;
    char id[32]; int k = 0;
    for (v += 6; *v >= '0' && *v <= '9' && k < 31; ) id[k++] = *v++;
    id[k] = 0;
    if (!k || !strcmp(id, "0")) return;
    FILE *f;
    snprintf(p, sizeof p, "%s/android/gsf_id", data_root);
    if ((f = fopen(p, "w"))) { fprintf(f, "%s\n", id); fclose(f); }
    say("ID do Google Services Framework: %s", id);
    done = 1;
}

/* Watches every input device: HOME, or POWER + VOLUME DOWN held 2 s, means "back to RhOS". */
static int exit_combo(pid_t child)
{
    struct pollfd fds[16];
    int n = 0, power = 0, vold = 0;
    struct timespec t0 = { 0, 0 }, now;
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    while (d && n < 16 && (e = readdir(d))) {
        char p[300];
        if (strncmp(e->d_name, "event", 5)) continue;
        snprintf(p, sizeof p, "/dev/input/%s", e->d_name);
        if ((fds[n].fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) >= 0) fds[n++].events = POLLIN;
    }
    if (d) closedir(d);
    for (;;) {
        int st;
        if (waitpid(child, &st, WNOHANG) == child) return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
        android_tick();
        gsf_tick();
        native_tick();
        if (native_exit) return -1;          /* app left: back to RhOS (the container is stopped by the caller) */
        if (install_only) {
            static time_t t0;
            if (!t0) t0 = time(0);
            /* 12 s after the queue: Android's package manager saves packages.xml 10 s after a change */
            if (install_done && time(0) - install_done >= 12) { sync(); say("loja: fila concluída, voltando ao RhOS"); return -1; }
            if (!booted && time(0) - t0 > 240) { say("loja: o Android não terminou de iniciar em 4 min; instalação fica para a próxima vez"); return -1; }
        }
        if (poll(fds, n, 200) > 0)
            for (int i = 0; i < n; ++i) {
                struct input_event ev;
                while (read(fds[i].fd, &ev, sizeof ev) == sizeof ev)
                    if (ev.type == EV_KEY) {
                        if (ev.code == KEY_POWER) power = ev.value != 0;
                        if (ev.code == KEY_VOLUMEDOWN) vold = ev.value != 0;
                        /* 2.6: the console's HOME button (Joy-Con BTN_MODE, or a keyboard's HOME) goes back to RhOS,
                           like on a console. Not during a Loja installation (that one returns by itself). */
                        if ((ev.code == BTN_MODE || ev.code == KEY_HOME || ev.code == KEY_HOMEPAGE) && ev.value == 1 && !install_only) {
                            say("HOME: voltando ao RhOS");
                            return -1;
                        }
                    }
            }
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (power && vold) { if (!t0.tv_sec) t0 = now; else if (now.tv_sec - t0.tv_sec >= 2) { say("POWER + VOL- : voltando ao SGO"); return -1; } }
        else t0.tv_sec = 0;
    }
}

static void release_hw(void)
{
    char p[400];
    snprintf(p, sizeof p, "%s/home/linux/.rhos-net/pause", data_root);
    unlink(p);
    unlink("/run/sgo/android-active");
}

int main(int argc, char **argv)
{
    const char *root = getenv("SGO_ROOT") ? getenv("SGO_ROOT") : "/sgo/data";
    if (argc > 1 && argv[1][0] != '-' && strlen(argv[1]) < 128 && !strpbrk(argv[1], "'\"`$;&|<> \\")) launch_pkg = argv[1];
    if (argc > 1 && !strcmp(argv[1], "--install")) install_only = 1;
    char p[400];
    pid_t pid;
    int st, r;
    snprintf(data_root, sizeof data_root, "%s", root);
    snprintf(p, sizeof p, "%s/android", root); mkdirs(p, 0755);
    snprintf(p, sizeof p, "%s/android/sgo-android.log", root); lg = fopen(p, "a");
    say("=== início %ld", (long)time(0));
    if (access(IMG "/system.img", R_OK) || access("/vendor/build.prop", R_OK)) { say("Android não instalado no cartão (rhos/android/*.img e rhos/vendor.img)"); return 69; }
    /* hand the hardware over: the RhOS volume service leaves the buttons and the codec to Android, Bluetooth
       releases the UART. Wi-Fi is handed over later (android_tick), only when Android's own Wi-Fi stack starts:
       an Android that stops early no longer drops the RhOS Wi-Fi connection. */
    {
        FILE *f = fopen("/run/sgo/android-active", "w");
        if (f) fclose(f);
        snprintf(p, sizeof p, "%s/home/linux/.rhos-net", root); mkdirs(p, 0700);
    }
    atexit(release_hw);
    /* Android's init logs through /dev/kmsg; the kernel rate-limits user writes there ("N output lines suppressed"),
       which hid the reason of the restart in the 2.0 test. Unlimited while Android runs. */
    { int kf = open("/proc/sys/kernel/printk_devkmsg", O_WRONLY | O_CLOEXEC); if (kf >= 0) { if (write(kf, "on\n", 3) < 0) {} close(kf); } }
    if (unshare(CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWUTS | CLONE_NEWIPC)) { say("unshare: %s", strerror(errno)); return 71; }
    mount(0, "/", 0, MS_REC | MS_PRIVATE, 0);
    if (first_stage()) { say("preparação falhou; nada foi alterado"); return 70; }
    int gate[2], ready[2];
    own_net = !access(OWN_NET_FLAG, F_OK);
    if (pipe(gate) || pipe(ready)) return 71;
    pid = fork();
    if (pid < 0) return 71;
    if (pid == 0) {
        char *argv[] = { "/system/bin/init", "selinux_setup", 0 }, *envp[] = { "PATH=/system/bin:/system/xbin:/vendor/bin", 0 };
        char go, nb = 'n';
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        close(gate[1]); close(ready[0]);
        /* own network namespace first, so the parent can wire eth0 into it before Android starts */
        if (own_net && unshare(CLONE_NEWNET)) nb = 'x';
        if (write(ready[1], &nb, 1) != 1) _exit(122);
        close(ready[1]);
        /* wait until the parent has put this process in the device cgroup (no card/eMMC access from the start) */
        if (read(gate[0], &go, 1) != 1 || go != 'g') _exit(124);
        close(gate[0]);
        sethostname("android", 7);
        /* own mount namespace, so the root switch below does not touch sgo-android itself */
        if (unshare(CLONE_NEWNS)) _exit(123);
        mount(0, "/", 0, MS_REC | MS_PRIVATE, 0);
        /* proc must be mounted from inside the new PID namespace */
        if (mount("proc", R "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, "hidepid=2,gid=3009")) _exit(125);
        mount("/run/sgo-android/cmdline", R "/proc/cmdline", 0, MS_BIND, 0);
        /* container root stacked on "/" (see sgo_container.h: why not chroot, why not pivot_root) */
        if (sgo_container_enter(R)) _exit(126);
        execve(argv[0], argv, envp);
        _exit(127);
    }
    close(gate[0]); close(ready[1]);
    {
        char nb = 0;
        if (read(ready[0], &nb, 1) != 1) nb = 'x';
        close(ready[0]);
        if (own_net) {
            if (nb == 'n' && !own_net_up(pid)) say("rede própria do Android: eth0 (10.77.0.2 por DHCP, NAT pela conexão do RhOS); Wi-Fi fica com o RhOS");
            else { say("rede própria do Android falhou (%s); o Android segue sem rede", nb == 'n' ? strerror(errno) : "namespace de rede"); }
        }
    }
    android_init_pid = pid;
    if (deny_mmc(pid)) { say("sem o bloqueio do cartão/eMMC o Android não é iniciado"); kill(pid, SIGKILL); waitpid(pid, &st, 0); return 72; }
    if (write(gate[1], "g", 1) != 1) {}
    close(gate[1]);
    say("Android iniciado (PID no SGO: %d). Para voltar: HOME (ou POWER + VOLUME - por 2 s).", pid);
    r = exit_combo(pid);
    if (r < 0) { kill(pid, SIGKILL); while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {} r = 0; }
    if (own_net) own_net_down();
    if (booted) { store_export(0); store_selftest(); }   /* account may have been added during this run */
    say("Android encerrado (código %d%s)", r, r == 123 ? ": namespace de montagem" : r == 125 ? ": /proc" : r == 126 ? ": troca de raiz do contêiner" : r == 127 ? ": /system/bin/init ausente" : r == 129 ? ": o Android pediu reinício (veja abaixo)" : "");
    if (!booted) {   /* did not reach the home screen: keep the Android init messages of the kernel log for diagnosis */
        static char kb[1 << 19];
        int n = klogctl(3, kb, sizeof kb), lines = 0, start = 0;
        say("--- mensagens do Android no log do kernel (desta execução) ---");
        for (int i = n - 1; i > 0; --i) if (kb[i] == '\n' && ++lines > 3000) { start = i + 1; break; }
        {   /* only this run: from the last "Opening SELinux policy" (start of Android's init) on */
            char *last = 0;
            for (char *q = kb + start; n > 0 && (q = memmem(q, (size_t)(kb + n - q), "init: Opening SELinux policy", 28)); ++q) last = q;
            if (last) { while (last > kb && last[-1] != '\n') --last; start = (int)(last - kb); }
        }
        static char last_err[400], fatal[400], reason[200];
        last_err[0] = fatal[0] = reason[0] = 0;
        for (char *l = kb + start; n > 0 && l < kb + n; ) {
            char *e = memchr(l, '\n', (size_t)(kb + n - l));
            if (!e) break;
            *e = 0;
            /* diagnosis: the first fatal event of Android's init and the error line just before it */
            if (!fatal[0]) {
                if (strstr(l, "InitFatalReboot") || strstr(l, "LOG(FATAL)") || strstr(l, "Reboot start") || strstr(l, "reboot_on_failure") || (strstr(l, "exited with status") && strstr(l, "critical")))
                    snprintf(fatal, sizeof fatal, "%s", l);
                else if (!strstr(l, "avc:") && (strstr(l, "Failed") || strstr(l, "failed") || strstr(l, "Unable") || strstr(l, "Could not") || strstr(l, "error")))
                    snprintf(last_err, sizeof last_err, "%s", l);
            }
            { char *rr = strstr(l, "reason: "); if (rr && !reason[0]) snprintf(reason, sizeof reason, "%s", rr + 8); }
            /* SELinux access reports (avc) are noise here: Android runs permissive */
            if (!strstr(l, "avc:") && (strstr(l, "init") || strstr(l, "apexd") || strstr(l, "linker") || strstr(l, "servicemanager") || strstr(l, "fs_mgr") ||
                                       strstr(l, "reboot") || strstr(l, "Reboot") || strstr(l, "FATAL") || strstr(l, "Fatal") || strstr(l, "failed") || strstr(l, "Failed")))
                if (lg) fprintf(lg, "%s\n", l);
            l = e + 1;
        }
        /* ===== diagnosis block: where Android stopped, and what it means ===== */
        say("=== DIAGNÓSTICO ===");
        say("código de saída: %d", r);
        if (fatal[0]) say("erro fatal: %s", strstr(fatal, "] ") ? strstr(fatal, "] ") + 2 : fatal);
        if (last_err[0]) say("erro antes dele: %s", strstr(last_err, "] ") ? strstr(last_err, "] ") + 2 : last_err);
        if (reason[0]) say("motivo do reinício informado pelo Android: %s", reason);
        {   /* known causes -> explanation */
            const char *all = fatal[0] ? fatal : last_err;
            if (r == 126) say("causa provável: a troca de raiz do contêiner falhou antes do Android começar (sgo_container_enter)");
            else if (strstr(last_err, "bootstrap-apex") || strstr(last_err, "SetupMountNamespaces")) say("causa provável: raiz do contêiner não é a raiz do namespace de montagem (ver sgo_container.h)");
            else if (strstr(all, "apexd") || strstr(reason, "apexd")) say("causa provável: ativação dos APEX (apexd-bootstrap): nós /dev/block/loop*, /apex ou /bootstrap-apex");
            else if (strstr(all, "bpfloader") || strstr(reason, "bpf")) say("causa provável: carregador BPF do Android (bpffs em /sys/fs/bpf ou kernel antigo)");
            else if (strstr(all, "mount_all") || strstr(all, "fs_mgr") || strstr(reason, "mount")) say("causa provável: montagem de partições (fstab do contêiner)");
            else if (strstr(all, "SELinux") || strstr(all, "selinux")) say("causa provável: política SELinux (selinuxfs / modo permissivo)");
            else if (strstr(all, "property")) say("causa provável: serviço de propriedades (/dev/__properties__, /dev/socket)");
            else if (booted) say("o Android chegou à tela inicial");
            else if (!fatal[0] && !last_err[0]) say("nenhum erro do Android no log do kernel: o contêiner terminou antes do init dele falar");
        }
        say("=== fim do diagnóstico ===");
        {   /* the reason Android's init gave for restarting (it is saved as a persistent property before the reboot) */
            char pp[460], buf[16384];
            int pf;
            ssize_t m;
            snprintf(pp, sizeof pp, "%s/android/data/property/persistent_properties", data_root);
            if ((pf = open(pp, O_RDONLY | O_CLOEXEC)) >= 0) {
                m = read(pf, buf, sizeof buf - 1); close(pf);
                if (m > 0) {
                    buf[m] = 0;
                    for (char *q = buf; (q = memmem(q, (size_t)(buf + m - q), "boot.reason", 11)); q += 11) {
                        char v[96]; int k = 0;
                        char *s = q + 11;
                        while (s < buf + m && (unsigned char)*s < 0x20) ++s;      /* protobuf length/tag bytes */
                        while (s < buf + m && k < 95 && *s >= 0x20 && *s < 0x7f) v[k++] = *s++;
                        v[k] = 0;
                        say("motivo do reinício do Android (boot.reason): %s", v);
                    }
                }
            }
        }
    }
    { int kf = open("/proc/sys/kernel/printk_devkmsg", O_WRONLY | O_CLOEXEC); if (kf >= 0) { if (write(kf, "ratelimit\n", 10) < 0) {} close(kf); } }
    umount2(R, MNT_DETACH);
    if (lg) fflush(lg);
    {   /* copy of this log on the card (rhos/logs/android.log), readable on a PC */
        char from[400], b[8192];
        int i, o;
        ssize_t n;
        snprintf(from, sizeof from, "%s/android/sgo-android.log", data_root);
        mkdir("/sgo/sd/rhos/logs", 0755);
        if ((i = open(from, O_RDONLY | O_CLOEXEC)) >= 0) {
            if ((o = open("/sgo/sd/rhos/logs/android.log", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644)) >= 0) {
                while ((n = read(i, b, sizeof b)) > 0) if (write(o, b, (size_t)n) != n) break;
                close(o);
            }
            close(i);
        }
        sync();
    }
    return r;
}
