/* SGO init: PID 1 of Switch Gaming OS.
 * Mounts the system, prepares storage and memory, installs bundled packages
 * through the real package manager, supervises the SGO interface and performs
 * clean shutdown. Never touches eMMC/NAND; never changes clocks or voltages. */
#define _GNU_SOURCE
#include "sgo_pkg.h"
#include "sgo_mem.h"
#include "sgo_audiod.h"
#include "sgo_clock.h"
#include "sgo_container.h"
#include <sched.h>
#include <sys/resource.h>
#include <dirent.h>
#include <sys/prctl.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <linux/loop.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/sysmacros.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/swap.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SGO_VERSION "2.6.0"
#define DATA "/sgo/data"

static FILE *logf;
static char cmdline[4096];

static void say(const char *fmt, ...)
{
    char b[400];
    va_list ap;
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    printf("[sgo-init] %s\n", b); fflush(stdout);
    if (logf) { fprintf(logf, "%s\n", b); fflush(logf); }
}

static int put(const char *path, const char *value)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC), ok;
    if (fd < 0) return -1;
    ok = write(fd, value, strlen(value)) == (ssize_t)strlen(value);
    close(fd);
    return ok ? 0 : -1;
}

static int mnt(const char *src, const char *dst, const char *type, unsigned long flags, const char *data)
{
    mkdir(dst, 0755);
    if (mount(src, dst, type, flags, data) && errno != EBUSY) { say("montagem de %s falhou: %s", dst, strerror(errno)); return -1; }
    return 0;
}

/* value of "key=" on the kernel command line, or 0 */
static const char *arg(const char *key, char *out, size_t n)
{
    size_t k = strlen(key);
    for (const char *p = cmdline; *p; ) {
        while (*p == ' ') ++p;
        if (!strncmp(p, key, k) && p[k] == '=') {
            size_t i = 0;
            for (p += k + 1; *p && *p != ' ' && *p != '\n' && i + 1 < n; ) out[i++] = *p++;
            out[i] = 0;
            return out;
        }
        while (*p && *p != ' ') ++p;
    }
    return 0;
}

static void status(const char *key, const char *value)
{
    FILE *f = fopen("/run/sgo/status", "a");
    if (f) { fprintf(f, "%s=%s\n", key, value); fclose(f); }
}

static int wait_for(const char *path, int tenths)
{
    struct timespec t = { 0, 100000000 };
    while (access(path, F_OK) && tenths-- > 0) nanosleep(&t, 0);
    return access(path, F_OK);
}

static int loop_fd = -1;

/* Loop devices over files of the FAT32 card: direct I/O (kernel >= 4.4) so the data is not cached twice
 * (once as the FAT file, once by the file system inside) - saves RAM on a 4 GB console and avoids a copy. */
#ifndef LOOP_SET_DIRECT_IO
#define LOOP_SET_DIRECT_IO 0x4C08
#endif
static void loop_tune(int fd, int num)
{
    char p[80];
    if (ioctl(fd, LOOP_SET_DIRECT_IO, 1UL) == 0) { static int said; if (!said++) say("loop: E/S direta ativada (sem cache duplicado)"); }
    snprintf(p, sizeof p, "/sys/block/loop%d/queue/read_ahead_kb", num);
    put(p, "256");
}

/* Attaches an image file to /dev/loop0 and mounts it as the data volume. */
static int mount_image(const char *image)
{
    int img = open(image, O_RDWR | O_CLOEXEC);
    if (img < 0) { say("imagem de dados %s: %s", image, strerror(errno)); return -1; }
    if (access("/dev/loop0", F_OK)) mknod("/dev/loop0", S_IFBLK | 0600, makedev(7, 0));
    loop_fd = open("/dev/loop0", O_RDWR | O_CLOEXEC);
    if (loop_fd < 0 || ioctl(loop_fd, LOOP_SET_FD, img)) {
        say("dispositivo de loop indisponível: %s", strerror(errno));
        if (loop_fd >= 0) { close(loop_fd); loop_fd = -1; }
        close(img);
        return -1;
    }
    close(img);
    if (mount("/dev/loop0", DATA, "ext4", MS_NOATIME | MS_NODEV | MS_NOSUID, "errors=remount-ro")) {
        say("imagem de dados não montou como ext4: %s", strerror(errno));
        ioctl(loop_fd, LOOP_CLR_FD, 0); close(loop_fd); loop_fd = -1;
        return -1;
    }
    return 0;
}

/* ---- big data volume: one ext4 file system stored as pieces rhos/vol/volNNN.img (<4 GiB each, FAT32 limit),
 *      joined in order with device-mapper "linear" into /dev/sgovol. No partitioning. ---- */
#include <linux/dm-ioctl.h>
static int g_persistent, dm_minor;
static int loop_attach_ro(const char *image, char *out, size_t n);
static int copy_tree(const char *from, const char *to);
/* Attaches an image read-write to a free loop device with autoclear. Returns the OPEN loop fd (or -1): the caller
 * must keep it open until a user (mount, device-mapper table) holds the device, then close it. With autoclear the
 * kernel detaches the loop on the last close, so closing it earlier leaves an empty device (I/O errors, size 0). */
static int loop_attach_rw(const char *image, dev_t *devno)
{
    int ctl, num, fd, img = open(image, O_RDWR | O_CLOEXEC);
    char p[32];
    struct stat st;
    if (img < 0) return -1;
    if (access("/dev/loop-control", F_OK)) mknod("/dev/loop-control", S_IFCHR | 0600, makedev(10, 237));
    ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC);
    num = ctl >= 0 ? ioctl(ctl, LOOP_CTL_GET_FREE) : -1;
    if (ctl >= 0) close(ctl);
    if (num < 0) { close(img); return -1; }
    snprintf(p, sizeof p, "/dev/loop%d", num);
    if (access(p, F_OK)) mknod(p, S_IFBLK | 0600, makedev(7, num));
    fd = open(p, O_RDWR | O_CLOEXEC);
    if (fd < 0 || ioctl(fd, LOOP_SET_FD, img)) { if (fd >= 0) close(fd); close(img); return -1; }
    close(img);
    if (fstat(fd, &st)) { ioctl(fd, LOOP_CLR_FD, 0); close(fd); return -1; }
    *devno = st.st_rdev;
    { struct loop_info64 li; memset(&li, 0, sizeof li); li.lo_flags = LO_FLAGS_AUTOCLEAR; ioctl(fd, LOOP_SET_STATUS64, &li); }
    loop_tune(fd, num);
    return fd;
}

static void dm_init(struct dm_ioctl *h, size_t size, const char *name)
{
    memset(h, 0, sizeof *h);    /* header only: the target specs after it must survive the re-init before TABLE_LOAD */
    h->version[0] = DM_VERSION_MAJOR; h->version[1] = 0; h->version[2] = 0;
    h->data_size = size; h->data_start = sizeof *h;
    snprintf(h->name, sizeof h->name, "%s", name);
}

static int mount_volume(void)
{
    static char buf[16384];
    struct dm_ioctl *h = (struct dm_ioctl *)buf;
    char path[200];
    static int lfd[200];
    int ctl, n = 0, nl = 0, rc = -1;
    unsigned long long start = 0;
    size_t off = sizeof *h;
    if (access("/sgo/sd/rhos/vol/vol000.img", F_OK)) return -1;
    if (mount(0, "/sgo/sd", 0, MS_REMOUNT | MS_NOATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC, "")) { say("volume: cartão não remontou para escrita: %s", strerror(errno)); return -1; }
    if (access("/dev/mapper/control", F_OK)) { mkdir("/dev/mapper", 0755); mknod("/dev/mapper/control", S_IFCHR | 0600, makedev(10, 236)); }
    if ((ctl = open("/dev/mapper/control", O_RDWR | O_CLOEXEC)) < 0) { say("volume: device-mapper indisponível: %s", strerror(errno)); return -1; }
    dm_init(h, sizeof buf, "sgovol");
    for (n = 0; n < 200; ++n) {
        struct stat st;
        dev_t d;
        struct dm_target_spec *t = (struct dm_target_spec *)(buf + off);
        char *params = (char *)(t + 1);
        snprintf(path, sizeof path, "/sgo/sd/rhos/vol/vol%03d.img", n);
        if (stat(path, &st)) break;
        if (st.st_size % 512 || st.st_size == 0 || off + sizeof *t + 64 > sizeof buf) { say("volume: pedaço inválido %s", path); goto out; }
        if ((lfd[nl] = loop_attach_rw(path, &d)) < 0) { say("volume: sem loop para %s: %s", path, strerror(errno)); goto out; }
        ++nl;
        memset(t, 0, sizeof *t);
        t->sector_start = start; t->length = st.st_size / 512;
        snprintf(t->target_type, sizeof t->target_type, "linear");
        snprintf(params, 48, "%u:%u 0", major(d), minor(d));
        t->next = (sizeof *t + strlen(params) + 1 + 7) & ~7u;
        off += t->next;
        start += t->length;
    }
    if (!n) goto out;
    if (ioctl(ctl, DM_DEV_CREATE, h)) { say("volume: DM_DEV_CREATE: %s", strerror(errno)); goto out; }
    {   /* table: rebuild header (create may have changed it), keep the target specs */
        struct dm_ioctl keep = *h;
        dm_init(h, sizeof buf, "sgovol");
        h->target_count = n; h->data_size = off;
        if (ioctl(ctl, DM_TABLE_LOAD, h)) { say("volume: DM_TABLE_LOAD: %s", strerror(errno)); goto remove; }
        dm_init(h, sizeof *h, "sgovol");
        if (ioctl(ctl, DM_DEV_SUSPEND, h)) { say("volume: ativação: %s", strerror(errno)); goto remove; }
        mknod("/dev/sgovol", S_IFBLK | 0600, keep.dev);
        dm_minor = (int)minor(keep.dev);
    }
    rc = 0;
    goto out;
remove:
    dm_init(h, sizeof *h, "sgovol"); ioctl(ctl, DM_DEV_REMOVE, h);
out:
    /* the device-mapper table now holds every loop device; drop our handles (autoclear detaches them when the
       table goes away, or right now if the table was never loaded) */
    for (int i = 0; i < nl; ++i) close(lfd[i]);
    close(ctl);
    if (rc) return -1;
    /* first boot after the PC installer: the pieces are only reserved space; create the ext4 file system now,
       using mkfs.ext4 from the Linux runtime (read-only squashfs), lazy init so it takes seconds */
    if (!access("/sgo/sd/rhos/vol/.format", F_OK)) {
        char dev[32];
        int ok = 0;
        say("volume: primeira inicialização, criando o sistema de arquivos ext4 (%llu MiB)", start / 2048);
        mkdir("/run/mkfs", 0755);
        int sfd = loop_attach_ro("/sgo/sd/rhos/runtimes/linux.sqfs", dev, sizeof dev), mounted = 0;
        if (sfd >= 0) { mounted = !mount(dev, "/run/mkfs", "squashfs", MS_RDONLY, ""); if (!mounted) say("volume: squashfs do mkfs não montou: %s", strerror(errno)); close(sfd); }
        if (mounted) {
            mount("/dev", "/run/mkfs/dev", 0, MS_BIND, 0);
            pid_t pid = fork();
            if (pid == 0) {
                /* kernel 4.9: no orphan_file (5.15), large_dir (4.13), casefold (5.2), fast_commit (5.10) - e2fsprogs 1.47 knows
                   them all, so they are switched off explicitly. 128 MiB journal (the default would be 512 MiB written at
                   first boot), one inode per 32 KiB (games are big files), 1% reserved. */
                char *argv[] = { "/sbin/mkfs.ext4", "-F", "-q", "-L", "RhOS", "-m", "1", "-i", "32768",
                                 "-O", "^orphan_file,^large_dir,^casefold,^fast_commit,^stable_inodes,^metadata_csum_seed",
                                 "-E", "lazy_itable_init=1,nodiscard", "-J", "size=128", "/dev/sgovol", 0 };
                if (start < 16777216ULL) { argv[13] = "/dev/sgovol"; argv[14] = 0; }   /* < 8 GiB: default journal size */
                char *envp[] = { "PATH=/sbin:/usr/sbin:/bin:/usr/bin", 0 };
                if (chroot("/run/mkfs") || chdir("/")) _exit(126);
                execve(argv[0], argv, envp);
                _exit(127);
            }
            if (pid > 0) { int st; while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {} ok = WIFEXITED(st) && !WEXITSTATUS(st); }
            umount2("/run/mkfs/dev", MNT_DETACH); umount2("/run/mkfs", MNT_DETACH);
        }
        if (!ok) { say("volume: mkfs.ext4 falhou; dados ficam em memória nesta inicialização"); return -1; }
        unlink("/sgo/sd/rhos/vol/.format"); sync();
        say("volume: ext4 criado");
    }
    /* commit=30: fewer journal flushes on the SD card; noinit_itable: no background zeroing of inode tables
       (hundreds of MB of writes after the first boot that would slow every game load) */
    { char p[64]; snprintf(p, sizeof p, "/sys/block/dm-%d/queue/read_ahead_kb", dm_minor); put(p, "512"); }
    if (mount("/dev/sgovol", DATA, "ext4", MS_NOATIME | MS_NODEV | MS_NOSUID, "errors=remount-ro,commit=30,noinit_itable")) { say("volume: ext4 não montou: %s", strerror(errno)); return -1; }
    say("volume ext4 montado: %d pedaços, %llu MiB", n, start / 2048);
    { char b[48]; snprintf(b, sizeof b, "volume ext4 (%llu GiB)", start / 2097152); status("data_dev", b); status("data_fs", "ext4"); }
    return 0;
}

static void setup_storage(void)
{
    char dev[96] = "", sd[96] = "/dev/mmcblk0p1", image[160] = "/sgo/sd/rhos/data.img";
    static const char *types[] = { "ext4", "f2fs", 0 }, *sdtypes[] = { "vfat", "exfat", "ext4", "ntfs", 0 };
    int persistent = 0, sd_ok = 0;
    mkdir("/sgo", 0755); mkdir(DATA, 0755); mkdir("/sgo/sd", 0755);
    /* The removable card is mounted read-only unless it carries the SGO data image. */
    arg("sgo.sd", sd, sizeof sd);
    if (!wait_for(sd, 30)) {
        for (int i = 0; sdtypes[i] && !sd_ok; ++i)
            if (!mount(sd, "/sgo/sd", sdtypes[i], MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOEXEC, "")) { sd_ok = 1; say("cartão %s montado (%s)", sd, sdtypes[i]); status("sd_fs", sdtypes[i]); }
        if (!sd_ok) { say("cartão %s: sistema de arquivos não suportado por este kernel", sd); status("sd_fs", "nao-suportado"); }
    } else status("sd_fs", "ausente");
    /* Without sgo.data=, use the Linux (ext4) partition that Hekate's partition manager creates, found by GPT name. */
    if (!arg("sgo.data", dev, sizeof dev)) {
        DIR *bd;
        struct dirent *be;
        wait_for("/sys/class/block/mmcblk0", 30);
        if ((bd = opendir("/sys/class/block"))) {
            while ((be = readdir(bd))) {
                char ue[300], line[128];
                FILE *uf;
                if (strncmp(be->d_name, "mmcblk0p", 8)) continue;
                snprintf(ue, sizeof ue, "/sys/class/block/%s/uevent", be->d_name);
                if (!(uf = fopen(ue, "r"))) continue;
                while (fgets(line, sizeof line, uf)) {
                    line[strcspn(line, "\n")] = 0;
                    if (!strcmp(line, "PARTNAME=l4t") || !strcmp(line, "PARTNAME=sgo")) { snprintf(dev, sizeof dev, "/dev/%s", be->d_name); say("partição Linux encontrada: %s (%s)", dev, line + 9); }
                }
                fclose(uf);
            }
            closedir(bd);
        }
    }
    if (dev[0]) {
        if (wait_for(dev, 50)) say("dispositivo de dados %s não apareceu", dev);
        else for (int i = 0; types[i] && !persistent; ++i)
            if (!mount(dev, DATA, types[i], MS_NOATIME | MS_NODEV | MS_NOSUID, "")) { persistent = 1; say("dados persistentes: %s (%s)", dev, types[i]); status("data_dev", dev); status("data_fs", types[i]); }
        if (!persistent) say("não foi possível montar %s", dev);
    }
    if (!persistent && sd_ok && !mount_volume()) persistent = 1;
    if (!persistent && sd_ok && !access(image, F_OK)) {
        if (mount(sd, "/sgo/sd", 0, MS_REMOUNT | MS_NOATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC, "")) say("cartão não pôde ser remontado para escrita: %s", strerror(errno));
        else if (!mount_image(image)) { persistent = 1; say("dados persistentes: imagem ext4 no cartão (rhos/data.img)"); status("data_dev", "cartao rhos/data.img"); status("data_fs", "ext4"); }
        else mount(sd, "/sgo/sd", 0, MS_REMOUNT | MS_RDONLY | MS_NODEV | MS_NOSUID | MS_NOEXEC, "");
    }
    if (!persistent) { say("sem volume de dados; usando memória (volátil)"); mnt("tmpfs", DATA, "tmpfs", MS_NODEV | MS_NOSUID, "size=256m,mode=0755"); }
    status("storage", persistent ? "persistente" : "volatil");
    g_persistent = persistent;
}

/* Attaches an image read-only to a free loop device (path in out) with autoclear. Returns the OPEN loop fd, or -1;
 * the caller closes it right after mount() (success or failure) - see loop_attach_rw. */
static int loop_attach_ro(const char *image, char *out, size_t n)
{
    int ctl, num, fd, img = open(image, O_RDONLY | O_CLOEXEC);
    if (img < 0) return -1;
    if (access("/dev/loop-control", F_OK)) mknod("/dev/loop-control", S_IFCHR | 0600, makedev(10, 237));
    ctl = open("/dev/loop-control", O_RDWR | O_CLOEXEC);
    num = ctl >= 0 ? ioctl(ctl, LOOP_CTL_GET_FREE) : -1;
    if (ctl >= 0) close(ctl);
    if (num < 0) { close(img); return -1; }
    snprintf(out, n, "/dev/loop%d", num);
    if (access(out, F_OK)) mknod(out, S_IFBLK | 0600, makedev(7, num));
    fd = open(out, O_RDONLY | O_CLOEXEC);
    if (fd < 0 || ioctl(fd, LOOP_SET_FD, img)) { if (fd >= 0) close(fd); close(img); return -1; }
    { struct loop_info64 li; memset(&li, 0, sizeof li); li.lo_flags = LO_FLAGS_AUTOCLEAR; ioctl(fd, LOOP_SET_STATUS64, &li); }
    close(img);
    loop_tune(fd, num);
    return fd;
}

/* Runtimes: full userspaces shipped as squashfs on the card (rhos/runtimes/<name>.sqfs), with a writable
 * overlay kept in the data volume. Mounted at /sgo/rt/<name>; programs run there through sgo-rt. */
static void setup_runtimes(void)
{
    DIR *d = opendir("/sgo/sd/rhos/runtimes");
    struct dirent *e;
    int n = 0;
    mkdir("/sgo/rt", 0755);
    if (!d) { status("runtimes", "0"); return; }
    while ((e = readdir(d))) {
        char name[40], img[300], dev[32], low[120], top[120], up[200], work[200], opt[500], fw[200];
        size_t len = strlen(e->d_name);
        if (len < 6 || len > 36 || strcmp(e->d_name + len - 5, ".sqfs")) continue;
        memcpy(name, e->d_name, len - 5); name[len - 5] = 0;
        snprintf(img, sizeof img, "/sgo/sd/rhos/runtimes/%s", e->d_name);
        snprintf(low, sizeof low, "/sgo/rt/.%s.ro", name);
        snprintf(top, sizeof top, "/sgo/rt/%s", name);
        int lf = loop_attach_ro(img, dev, sizeof dev), bad;
        if (lf < 0) { say("runtime %s: sem dispositivo de loop: %s", name, strerror(errno)); continue; }
        mkdir(low, 0755); mkdir(top, 0755);
        bad = mount(dev, low, "squashfs", MS_RDONLY | MS_NODEV, "");
        if (bad) say("runtime %s: squashfs não montou: %s", name, strerror(errno));
        close(lf);
        if (bad) continue;
        snprintf(up, sizeof up, DATA "/runtimes/%s/upper", name);
        snprintf(work, sizeof work, DATA "/runtimes/%s/work", name);
        sgo_mkdirs(up); sgo_mkdirs(work);
        snprintf(opt, sizeof opt, "lowerdir=%s,upperdir=%s,workdir=%s", low, up, work);
        if (mount("overlay", top, "overlay", MS_NODEV, opt)) { say("runtime %s: overlay falhou (%s); usando somente leitura", name, strerror(errno)); mount(low, top, 0, MS_BIND, 0); }
        say("runtime %s montado de %s", name, dev);
        {   /* runtime scripts and configs shipped in the initramfs (/sgo/rtfiles/<name>) replace the copies inside the
               squashfs at every boot: the RhOS services update without rewriting the 1.5 GB image */
            char from[120];
            int nf;
            snprintf(from, sizeof from, "/sgo/rtfiles/%s", name);
            if (!access(from, F_OK)) { nf = copy_tree(from, top); say("runtime %s: %d arquivos do RhOS atualizados", name, nf); }
            /* larger updates shipped on the card: rhos/runtimes/<name>.d/ mirrors the runtime tree */
            snprintf(from, sizeof from, "/sgo/sd/rhos/runtimes/%s.d", name);
            if (!access(from, F_OK)) { nf = copy_tree(from, top); if (nf) say("runtime %s: %d arquivos atualizados do cartão (%s.d)", name, nf, name); }
        }
        /* firmware (GPU microcode, Wi-Fi) and kernel modules shipped inside the runtime */
        snprintf(fw, sizeof fw, "%s/lib/firmware", top);
        if (!access(fw, F_OK) && access("/vendor/firmware", F_OK)) put("/sys/module/firmware_class/parameters/path", fw);
        ++n;
    }
    closedir(d);
    { char b[8]; snprintf(b, sizeof b, "%d", n); status("runtimes", b); }
}

/* ---- kernel modules from the LineageOS vendor image (same kernel build as the SGO kernel) ---- */
#include <sys/syscall.h>
#define VENDOR "/vendor"
static char mod_dep[2048][2][96];   /* name -> dependency line (space separated file names) */
static int n_dep;
static char mod_done[512][64];
static int n_done;

static void base_name(const char *path, char *out, size_t n)
{
    const char *b = strrchr(path, '/');
    snprintf(out, n, "%s", b ? b + 1 : path);
}
static int mod_loaded(const char *ko) { for (int i = 0; i < n_done; ++i) if (!strcmp(mod_done[i], ko)) return 1; return 0; }

static void load_deps(void)
{
    FILE *f = fopen(VENDOR "/lib/modules/modules.dep", "r");
    char line[1024];
    n_dep = 0;
    while (f && n_dep < 2048 && fgets(line, sizeof line, f)) {
        char *c = strchr(line, ':'), name[96];
        if (!c) continue;
        *c = 0; line[strcspn(c + 1, "\n") + (c + 1 - line)] = 0;
        base_name(line, name, sizeof name);
        snprintf(mod_dep[n_dep][0], 96, "%s", name);
        snprintf(mod_dep[n_dep][1], 96, "%.95s", c + 1);
        ++n_dep;
    }
    if (f) fclose(f);
}

/* insmod with dependencies first (modules.dep order is: deepest last) */
static int mod_load(const char *ko, int depth)
{
    char path[200], deps[96], *save = 0, *tok;
    int fd, r;
    if (depth > 8 || mod_loaded(ko)) return 0;
    for (int i = 0; i < n_dep; ++i) if (!strcmp(mod_dep[i][0], ko)) {
        snprintf(deps, sizeof deps, "%s", mod_dep[i][1]);
        /* load from the end (base modules) to the start */
        char *list[16]; int n = 0;
        for (tok = strtok_r(deps, " ", &save); tok && n < 16; tok = strtok_r(0, " ", &save)) list[n++] = tok;
        for (int k = n - 1; k >= 0; --k) { char b[64]; base_name(list[k], b, sizeof b); mod_load(b, depth + 1); }
        break;
    }
    {   /* LineageOS loads these for TV tuners / an obsolete USB WPAN; they only fail (missing videobuf) and cost boot time */
        static const char *skip[] = { "cx231xx", "em28xx", "ozwpan", 0 };
        for (int i = 0; skip[i]; ++i) if (!strncmp(ko, skip[i], strlen(skip[i]))) return 0;
    }
    snprintf(path, sizeof path, VENDOR "/lib/modules/%s", ko);
    if ((fd = open(path, O_RDONLY | O_CLOEXEC)) < 0) return -1;
    r = syscall(SYS_finit_module, fd, "", 0);
    close(fd);
    if (r && errno != EEXIST) { say("módulo %s: %s", ko, strerror(errno)); return -1; }
    if (n_done < 512) snprintf(mod_done[n_done++], 64, "%s", ko);
    return 0;
}

/* Mounts rhos/vendor.img (LineageOS vendor partition: kernel modules, firmware, Android HALs) and loads drivers. */
static void setup_vendor(void)
{
    static const char *first[] = { "pci-tegra.ko", "compat.ko", "cy_cfg80211.ko", "brcmutil.ko", "brcmfmac.ko", 0 };
    char dev[32], line[96];
    FILE *f;
    int ok = 0;
    if (access("/sgo/sd/rhos/vendor.img", R_OK)) { status("vendor", "ausente"); return; }
    int lf = loop_attach_ro("/sgo/sd/rhos/vendor.img", dev, sizeof dev), bad;
    if (lf < 0) { say("vendor: sem loop: %s", strerror(errno)); status("vendor", "falhou"); return; }
    mkdir(VENDOR, 0755);
    bad = mount(dev, VENDOR, "ext4", MS_RDONLY | MS_NODEV | MS_NOSUID, "");
    if (bad) say("vendor: não montou: %s", strerror(errno));
    close(lf);
    if (bad) { status("vendor", "falhou"); return; }
    put("/sys/module/firmware_class/parameters/path", VENDOR "/firmware");
    load_deps();
    for (int i = 0; first[i]; ++i) mod_load(first[i], 0);
    if ((f = fopen(VENDOR "/lib/modules/modules.load", "r"))) {
        while (fgets(line, sizeof line, f)) {
            char b[64];
            line[strcspn(line, " \r\n")] = 0;
            if (!line[0]) continue;
            base_name(line, b, sizeof b);
            if (!strstr(b, ".ko")) strncat(b, ".ko", sizeof b - strlen(b) - 1);
            if (!mod_load(b, 0)) ++ok;
        }
        fclose(f);
    }
    say("vendor montado; %d módulos carregados (GPU, Joy-Con, Wi-Fi, Bluetooth, áudio)", n_done);
    { char b[16]; snprintf(b, sizeof b, "%d", n_done); status("vendor_modules", b); }
    status("vendor", "ok");
}

/* GPU: nvgpu registers its devfreq (and so the clock cap) only on the first power-on, which normally happens when
 * a game opens the GPU. Opening the control node once powers it on now, so the Nintendo handheld limit is in place
 * before anything runs on the GPU, and the GPU firmware load is verified at boot. */
static void gpu_wake(void)
{
    int fd;
    if (wait_for("/dev/nvhost-ctrl-gpu", 30)) { say("GPU: /dev/nvhost-ctrl-gpu ausente (módulo nvgpu não carregou)"); status("gpu", "ausente"); return; }
    fd = open("/dev/nvhost-ctrl-gpu", O_RDWR | O_CLOEXEC);
    if (fd < 0) { say("GPU: não ligou: %s (firmware gm20b em /vendor/firmware?)", strerror(errno)); status("gpu", "falhou"); return; }
    close(fd);
    status("gpu", sgo_gpu_cap_now() ? "ok" : "ok-sem-devfreq");
}

/* Wi-Fi: brcmfmac loads its firmware asynchronously. If wlan0 does not show up, reload the driver once (the
 * PCIe link sometimes needs a second probe after a cold boot). Runs in the background: never delays the boot. */
static void wifi_watch(void)
{
    if (fork() != 0) return;
    if (wait_for("/sys/class/net/wlan0", 80)) {
        say("Wi-Fi: wlan0 não apareceu em 8 s; recarregando o brcmfmac");
        if (syscall(SYS_delete_module, "brcmfmac", O_NONBLOCK) == 0) {
            for (int i = 0; i < n_done; ++i) if (!strcmp(mod_done[i], "brcmfmac.ko")) mod_done[i][0] = 0;
            mod_load("brcmfmac.ko", 0);
        } else say("Wi-Fi: brcmfmac não pôde ser descarregado: %s", strerror(errno));
        if (wait_for("/sys/class/net/wlan0", 100)) { say("Wi-Fi: wlan0 ausente (veja brcmfmac em kernel.log)"); status("wifi", "ausente"); _exit(0); }
    }
    say("Wi-Fi: interface wlan0 pronta");
    status("wifi", "wlan0");
    _exit(0);
}

/* Modules shipped in the initramfs (/sgo/modules), built from the same kernel sources + configuration as the official
 * LineageOS kernel and checked against its symbol CRCs: hci_vhci (Bluetooth bridge), binfmt_misc (Box64). Then the
 * Bluetooth controller bring-up / bridge (sgo-bthci) runs in the background. */
static void rhos_modules(void)
{
    DIR *d = opendir("/sgo/modules");
    struct dirent *e;
    int vhci = 0;
    while (d && (e = readdir(d))) {
        char p[300];
        int fd;
        if (!strstr(e->d_name, ".ko")) continue;
        snprintf(p, sizeof p, "/sgo/modules/%s", e->d_name);
        if ((fd = open(p, O_RDONLY | O_CLOEXEC)) < 0) continue;
        if (syscall(SYS_finit_module, fd, "", 0) && errno != EEXIST) say("módulo RhOS %s: %s", e->d_name, strerror(errno));
        else { say("módulo RhOS %s carregado", e->d_name); if (!strncmp(e->d_name, "hci_vhci", 8)) vhci = 1; }
        close(fd);
    }
    if (d) closedir(d);
    if (!vhci) { status("bluetooth", "sem-vhci"); return; }
    /* RhOS 2.4: Bluetooth is "Parte 3" (the BCM4356 never answered after the firmware patch on this kernel, 2.0-2.2
     * logs). Off by default so it does not hold ttyTHS3 and retry forever; rhos/bluetooth-teste on the card turns
     * the experimental bridge on. */
    if (access("/sgo/sd/rhos/bluetooth-teste", F_OK)) { status("bluetooth", "desligado (em desenvolvimento)"); say("Bluetooth: desligado nesta versão (crie rhos/bluetooth-teste no cartão para testar)"); return; }
    if (fork() == 0) {
        char *argv[] = { "/sgo/bin/sgo-bthci", DATA, 0 }, *envp[] = { "PATH=/sgo/bin", 0 };
        int fd = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (fd >= 0) { dup2(fd, 0); dup2(fd, 1); dup2(fd, 2); }
        setsid();
        execve(argv[0], argv, envp);
        _exit(127);
    }
    say("Bluetooth: ponte do controlador BCM4356 iniciada (log em /run/sgo/bthci.log)");
}

/* Storage queue tuning for the SD card: deadline (no CFQ idling on flash), bigger read-ahead for game assets. */
static void io_tune(void)
{
    if (!put("/sys/block/mmcblk0/queue/scheduler", "deadline")) say("E/S: cartão com escalonador deadline");
    put("/sys/block/mmcblk0/queue/read_ahead_kb", "512");
    put("/sys/block/mmcblk0/queue/iosched/fifo_batch", "8");
    put("/sys/block/mmcblk0/queue/iosched/read_expire", "100");
}

/* Saves the logs to the card again shortly after boot and every 5 minutes (a forced power-off keeps a recent copy). */
static void save_logs(void);
static void log_saver(void)
{
    if (fork() != 0) return;
    prctl(PR_SET_NAME, "sgo-logsave");
    if (setpriority(PRIO_PROCESS, 0, 19)) {}       /* background chore: never competes with the interface or a game */
    sleep(40);
    for (;;) { save_logs(); sleep(60); }      /* every minute: a forced power-off keeps a recent copy */
}

/* Background service inside the Linux runtime (own namespaces through sgo-rt), restarted if it exits, at most
 * every 10 s. The supervisor is a small child of init, so the interface loop is never blocked. */
static void start_service(const char *name, const char *path)
{
    pid_t sup = fork();
    if (sup != 0) { say(sup > 0 ? "serviço %s iniciado" : "serviço %s: falha ao iniciar", name); status(name, sup > 0 ? "iniciado" : "falhou"); return; }
    prctl(PR_SET_NAME, "sgo-svc");
    for (int runs = 0;; ++runs) {
        time_t t0 = time(0);
        pid_t p = fork();
        int st;
        if (p == 0) {
            char *argv[] = { "/sgo/bin/sgo-rt", "linux", (char *)path, 0 }, *envp[] = { "SGO_ROOT=" DATA, "SGO_BG=1", 0 };
            if (setpriority(PRIO_PROCESS, 0, 5)) {}    /* network / Bluetooth services: below the interface and games */
            int fd = open("/dev/null", O_RDWR | O_CLOEXEC);
            if (fd >= 0) { dup2(fd, 0); dup2(fd, 1); dup2(fd, 2); }
            setsid();
            execve(argv[0], argv, envp);
            _exit(127);
        }
        if (p < 0) { sleep(10); continue; }
        while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
        say("serviço %s terminou (código %d); reiniciando", name, WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st));
        if (time(0) - t0 < 10) sleep(10);
    }
}

/* Loads the kernel modules listed in <runtime>/etc/sgo/modules using that runtime's modprobe. */
static void load_runtime_modules(const char *name)
{
    char list[200], line[80];
    FILE *f;
    snprintf(list, sizeof list, "/sgo/rt/%s/etc/sgo/modules", name);
    if (!(f = fopen(list, "r"))) return;
    while (fgets(line, sizeof line, f)) {
        pid_t pid;
        int st;
        line[strcspn(line, " \r\n#")] = 0;
        if (!line[0]) continue;
        if ((pid = fork()) == 0) {
            char root[120];
            char *argv[] = { "/sbin/modprobe", "-q", line, 0 }, *envp[] = { "PATH=/sbin:/bin:/usr/sbin:/usr/bin", 0 };
            snprintf(root, sizeof root, "/sgo/rt/%s", name);
            if (chroot(root) || chdir("/")) _exit(126);
            execve(argv[0], argv, envp);
            _exit(127);
        }
        if (pid > 0 && waitpid(pid, &st, 0) == pid) say("módulo %s: %s", line, WIFEXITED(st) && !WEXITSTATUS(st) ? "carregado" : "falhou");
    }
    fclose(f);
}

/* Optional compressed RAM swap. Off unless requested: sgo.zram=<MiB>. */
__attribute__((unused)) static void setup_zram(void)
{
    char v[32], b[64];
    long mib;
    int fd;
    union { char page[4096]; struct { char boot[1024]; unsigned version, last_page, nr_bad; } h; } sw;
    if (!arg("sgo.zram", v, sizeof v) || (mib = atol(v)) < 64 || mib > 2048) { status("zram", "desligado"); return; }
    if (wait_for("/sys/block/zram0/disksize", 10)) { say("zram indisponível neste kernel"); status("zram", "indisponivel"); return; }
    put("/sys/block/zram0/comp_algorithm", "lz4");
    snprintf(b, sizeof b, "%ldM", mib);
    if (put("/sys/block/zram0/disksize", b)) { say("zram: disksize recusado"); status("zram", "falhou"); return; }
    snprintf(b, sizeof b, "%ldM", mib * 3 / 8 > 768 ? 768 : mib * 3 / 8 < 256 ? mib / 2 : mib * 3 / 8);
    put("/sys/block/zram0/mem_limit", b);
    memset(&sw, 0, sizeof sw);
    sw.h.version = 1; sw.h.last_page = (unsigned)(mib * 256 - 1);
    memcpy(sw.page + 4086, "SWAPSPACE2", 10);
    fd = open("/dev/zram0", O_WRONLY | O_CLOEXEC);
    if (fd < 0 || write(fd, &sw, sizeof sw) != sizeof sw) { if (fd >= 0) close(fd); say("zram: não foi possível preparar swap"); status("zram", "falhou"); return; }
    close(fd);
    if (swapon("/dev/zram0", (100 & SWAP_FLAG_PRIO_MASK) | SWAP_FLAG_PREFER)) { say("zram: swapon falhou: %s", strerror(errno)); status("zram", "falhou"); return; }
    put("/proc/sys/vm/swappiness", "100");
    snprintf(b, sizeof b, "%ld MiB lz4", mib);
    say("zram ativo: %s", b); status("zram", b);
}

static void install_preloads(void)
{
    DIR *d = opendir("/sgo/preload");
    struct dirent *e;
    int n = 0;
    if (!d) return;
    while ((e = readdir(d))) {
        char path[400], err[200], have[40];
        SgoPkg p;
        size_t len = strlen(e->d_name);
        if (len < 5 || strcmp(e->d_name + len - 4, ".sgo")) continue;
        snprintf(path, sizeof path, "/sgo/preload/%s", e->d_name);
        if (sgo_pkg_load(path, &p, err, sizeof err)) { say("pacote embutido recusado %s: %s", e->d_name, err); continue; }
        if (sgo_app_installed(DATA, p.id, have, sizeof have) && !strcmp(have, p.version)) { sgo_pkg_free(&p); continue; }
        if (sgo_pkg_install(&p, DATA, err, sizeof err)) say("instalação de %s falhou: %s", p.id, err);
        else { say("instalado %s %s", p.id, p.version); ++n; }
        sgo_pkg_free(&p);
    }
    closedir(d);
    say("pacotes embutidos instalados nesta inicialização: %d", n);
}

/* Copies the boot log, the kernel log and the Android log to the card (rhos/logs/) so they can be read on a PC. */
#include <sys/klog.h>
static void copy_file(const char *from, const char *to)
{
    char b[8192];
    ssize_t n;
    int i = open(from, O_RDONLY | O_CLOEXEC), o;
    if (i < 0) return;
    o = open(to, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    while (o >= 0 && (n = read(i, b, sizeof b)) > 0) if (write(o, b, (size_t)n) != n) break;
    if (o >= 0) close(o);
    close(i);
}
/* recursive copy (files keep their mode, existing files are replaced atomically); returns files copied */
static int copy_tree(const char *from, const char *to)
{
    DIR *d = opendir(from);
    struct dirent *e;
    int n = 0;
    if (!d) return 0;
    mkdir(to, 0755);
    while ((e = readdir(d))) {
        char s[512], t[512], tmp[520];
        struct stat st;
        if (e->d_name[0] == '.' && (!e->d_name[1] || (e->d_name[1] == '.' && !e->d_name[2]))) continue;
        snprintf(s, sizeof s, "%s/%s", from, e->d_name); snprintf(t, sizeof t, "%s/%s", to, e->d_name);
        if (lstat(s, &st)) continue;
        if (S_ISDIR(st.st_mode)) { n += copy_tree(s, t); continue; }
        if (!S_ISREG(st.st_mode)) continue;
        {   /* unchanged since the last boot (same size and time): skip - big files (DepotDownloader) cost seconds */
            struct stat dt;
            /* initramfs files carry mtime 0 (deterministic cpio): those are small and always copied */
            if (st.st_mtime > 0 && !stat(t, &dt) && dt.st_size == st.st_size && dt.st_mtime == st.st_mtime) continue;
        }
        snprintf(tmp, sizeof tmp, "%s.rhos-new", t);
        copy_file(s, tmp);
        if (chmod(tmp, st.st_mode & 07777) || rename(tmp, t)) { unlink(tmp); continue; }
        {   struct timespec ts[2] = { st.st_atim, st.st_mtim }; utimensat(AT_FDCWD, t, ts, 0); }
        ++n;
    }
    closedir(d);
    return n;
}
static void save_logs(void)
{
    static char kb[1 << 20];
    int n, fd;
    if (access("/sgo/sd/rhos", F_OK)) return;
    mount(0, "/sgo/sd", 0, MS_REMOUNT | MS_NOATIME | MS_NODEV | MS_NOSUID | MS_NOEXEC, "");   /* logs are worth a rw card */
    mkdir("/sgo/sd/rhos/logs", 0755);
    copy_file("/run/sgo/boot.log", "/sgo/sd/rhos/logs/boot.log");
    copy_file("/run/sgo/status", "/sgo/sd/rhos/logs/status.txt");
    copy_file(DATA "/android/sgo-android.log", "/sgo/sd/rhos/logs/android.log");
    copy_file(DATA "/home/linux/.sgo-session.log", "/sgo/sd/rhos/logs/linux-session.log");
    copy_file(DATA "/home/linux/.rhos-net/netd.log", "/sgo/sd/rhos/logs/wifi.log");
    {   /* the most recent Steam download log (DepotDownloader output) */
        DIR *sd = opendir(DATA "/home/linux/.sgo-steam");
        struct dirent *se;
        char best[300] = "";
        time_t bt = 0;
        while (sd && (se = readdir(sd))) {
            char p[400];
            struct stat st;
            if (strncmp(se->d_name, "install-", 8)) continue;
            snprintf(p, sizeof p, DATA "/home/linux/.sgo-steam/%s", se->d_name);
            if (!stat(p, &st) && st.st_mtime >= bt) { bt = st.st_mtime; snprintf(best, sizeof best, "%s", p); }
        }
        if (sd) closedir(sd);
        if (best[0]) copy_file(best, "/sgo/sd/rhos/logs/steam-download.log");
    }
    copy_file(DATA "/home/linux/.rhos-bt/btd.log", "/sgo/sd/rhos/logs/bluetooth.log");
    copy_file("/run/sgo/bthci.log", "/sgo/sd/rhos/logs/bluetooth-hci.log");
    copy_file(DATA "/home/linux/.sgo-steam/runner.log", "/sgo/sd/rhos/logs/steam-jogos.log");
    /* video of Linux apps (x11-app): full Xorg logs of the NVIDIA try and of the fbdev fallback */
    copy_file(DATA "/home/linux/.sgo-xorg-nvidia.log", "/sgo/sd/rhos/logs/xorg-nvidia.log");
    copy_file(DATA "/home/linux/.sgo-xorg-fbdev.log", "/sgo/sd/rhos/logs/xorg-fbdev.log");
    /* 2.6: why the NVIDIA driver could not start (device nodes + failing calls traced with strace), last game run */
    copy_file(DATA "/home/linux/.sgo-xorg-nvidia-diag.txt", "/sgo/sd/rhos/logs/xorg-nvidia-diagnostico.txt");
    copy_file(DATA "/home/linux/.sgo-steam/last-run.log", "/sgo/sd/rhos/logs/steam-ultimo-jogo.log");
    copy_file(DATA "/home/linux/.sgo-steam/last-install.log", "/sgo/sd/rhos/logs/steam-ultimo-download.log");
    copy_file(DATA "/home/linux/.rhos-play/play.log", "/sgo/sd/rhos/logs/loja.log");     /* native store test */
    {   /* hardware snapshot: what the kernel sees right now */
        static const char *src[][2] = { { "/proc/modules", "módulos" }, { "/proc/asound/cards", "placas de som" }, { "/proc/swaps", "swap" },
                                        { "/proc/meminfo", "memória" }, { "/proc/pressure/memory", "PSI memória" }, { "/run/sgo/gpu_mode", "GPU" },
                                        { "/run/sgo/volume", "volume" }, { "/proc/bus/input/devices", "entrada" }, { 0, 0 } };
        FILE *o = fopen("/sgo/sd/rhos/logs/hardware.txt", "w");
        for (int i = 0; o && src[i][0]; ++i) {
            char line[256];
            FILE *f = fopen(src[i][0], "r");
            fprintf(o, "=== %s (%s)\n", src[i][1], src[i][0]);
            while (f && fgets(line, sizeof line, f)) fputs(line, o);
            if (f) fclose(f);
        }
        if (o) {
            DIR *d;
            struct dirent *e;
            fprintf(o, "=== rede\n");
            if ((d = opendir("/sys/class/net"))) { while ((e = readdir(d))) if (e->d_name[0] != '.') fprintf(o, "%s\n", e->d_name); closedir(d); }
            fprintf(o, "=== bluetooth\n");
            if ((d = opendir("/sys/class/bluetooth"))) { while ((e = readdir(d))) if (e->d_name[0] != '.') fprintf(o, "%s\n", e->d_name); closedir(d); }
            fclose(o);
        }
    }
    if ((n = klogctl(3, kb, sizeof kb)) > 0 && (fd = open("/sgo/sd/rhos/logs/kernel.log", O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644)) >= 0) {
        if (write(fd, kb, (size_t)n) < 0) {}
        close(fd);
    }
    sync();
}

/* "RhOS" still frame as soon as the display driver is up (built into the kernel: well before the vendor drivers
   and the interface), so the boot shows the RhOS mark instead of bootloader text. */
static int splash_shown;
static void early_splash(void)
{
    char rot[8] = "3", env[32];
    pid_t p;
    if (wait_for("/dev/fb0", 30)) return;
    arg("sgo.rotate", rot, sizeof rot);
    snprintf(env, sizeof env, "SGO_ROTATE=%s", rot);
    if ((p = fork()) == 0) {
        char *argv[] = { "/sgo/bin/sgo-ui", "--splash", 0 }, *envp[] = { env, 0 };
        execve(argv[0], argv, envp);
        _exit(127);
    }
    if (p > 0) { int st; while (waitpid(p, &st, 0) < 0 && errno == EINTR) {} splash_shown = WIFEXITED(st) && !WEXITSTATUS(st); }
}

static void halt(int how)
{
    say(how == RB_POWER_OFF ? "desligando" : "reiniciando");
    sgo_clock_save();
    save_logs();
    sync();
    kill(-1, SIGTERM); sleep(1); kill(-1, SIGKILL);
    swapoff("/dev/zram0");
    {   /* runtimes before the data volume (their overlays live there) */
        DIR *d = opendir("/sgo/rt");
        struct dirent *e;
        char p[300];
        while (d && (e = readdir(d))) {
            if (e->d_name[0] == '.' && (!e->d_name[1] || e->d_name[1] == '.')) continue;
            if (e->d_name[0] != '.') { snprintf(p, sizeof p, "/sgo/rt/%s", e->d_name); umount2(p, MNT_DETACH); }
        }
        if (d) { rewinddir(d); while ((e = readdir(d))) if (e->d_name[0] == '.' && e->d_name[1] && e->d_name[1] != '.') { snprintf(p, sizeof p, "/sgo/rt/%s", e->d_name); umount2(p, MNT_DETACH); } closedir(d); }
        sync();
    }
    if (umount("/sgo/data")) { mount(0, "/sgo/data", 0, MS_REMOUNT | MS_RDONLY, ""); umount2("/sgo/data", MNT_DETACH); }
    if (loop_fd >= 0) { ioctl(loop_fd, LOOP_CLR_FD, 0); close(loop_fd); }
    if (!access("/dev/sgovol", F_OK)) {     /* release the joined volume; its loops detach automatically */
        int ctl = open("/dev/mapper/control", O_RDWR | O_CLOEXEC);
        struct dm_ioctl h;
        if (ctl >= 0) { dm_init(&h, sizeof h, "sgovol"); ioctl(ctl, DM_DEV_REMOVE, &h); close(ctl); }
    }
    sync();
    if (umount("/sgo/sd")) { mount(0, "/sgo/sd", 0, MS_REMOUNT | MS_RDONLY, ""); umount2("/sgo/sd", MNT_DETACH); }
    sync();
    reboot(how);
    for (;;) pause();
}

static int run_ui(char *const envp[])
{
    pid_t pid = fork(), r;
    int st = 0;
    if (pid < 0) return 125;
    if (pid == 0) {
        char *argv[] = { "/sgo/bin/sgo-ui", 0 };
        setsid();
        execve(argv[0], argv, envp);
        _exit(127);
    }
    while ((r = wait(&st)) != pid) if (r < 0 && errno != EINTR) return 125;   /* also reaps orphans */
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

int main(void)
{
    char rot[8] = "-1", env_rot[32], v[16];
    int fd, crashes = 0, test;
    FILE *f;
    if (getpid() != 1) { fprintf(stderr, "sgo-init: requer PID 1\n"); return 64; }
    mnt("devtmpfs", "/dev", "devtmpfs", MS_NOSUID, "mode=0755");
    fd = open("/dev/console", O_RDWR);
    if (fd >= 0) { dup2(fd, 0); dup2(fd, 1); dup2(fd, 2); if (fd > 2) close(fd); }
    else {
        /* The LineageOS kernel has no virtual terminals: console=tty0 does not exist, the kernel starts init with
           fds 0-2 closed ("unable to open an initial console"). Left closed, the next files init opens would get
           those numbers and every printf would land inside them (seen in the 2.0 test: a log line inside
           status.txt). stdin = /dev/null, stdout/stderr = the kernel log (rhos/logs/kernel.log). */
        int nul = open("/dev/null", O_RDWR), km = open("/dev/kmsg", O_WRONLY);
        if (nul >= 0) dup2(nul, 0);
        if (km >= 0) { dup2(km, 1); dup2(km, 2); } else if (nul >= 0) { dup2(nul, 1); dup2(nul, 2); }
        if (nul > 2) close(nul);
        if (km > 2) close(km);
        setvbuf(stdout, 0, _IOLBF, 0);           /* one kernel log record per line */
    }
    mnt("proc", "/proc", "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, "");
    /* devtmpfs has no /dev/fd: bash process substitution "<(...)" in the runtime scripts needs it (rhos-update
       failed with "/dev/fd/63: No such file or directory"); the runtimes bind this /dev */
    if (symlink("/proc/self/fd", "/dev/fd")) {}
    if (symlink("/proc/self/fd/0", "/dev/stdin")) {}
    if (symlink("/proc/self/fd/1", "/dev/stdout")) {}
    if (symlink("/proc/self/fd/2", "/dev/stderr")) {}
    mnt("sysfs", "/sys", "sysfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "");
    mnt("tmpfs", "/run", "tmpfs", MS_NOSUID | MS_NODEV, "size=16m,mode=0755");
    mnt("tmpfs", "/tmp", "tmpfs", MS_NOSUID | MS_NODEV, "size=64m,mode=1777");
    mkdir("/dev/pts", 0755); mount("devpts", "/dev/pts", "devpts", MS_NOSUID | MS_NOEXEC, "mode=0620");
    mkdir("/run/sgo", 0755);
    logf = fopen("/run/sgo/boot.log", "w");
    if ((f = fopen("/proc/cmdline", "r"))) { if (!fgets(cmdline, sizeof cmdline, f)) cmdline[0] = 0; fclose(f); }
    sethostname("sgo", 3);
    signal(SIGINT, SIG_IGN);
    say("RhOS " SGO_VERSION " iniciando (aarch64)");
    status("version", SGO_VERSION);
    test = arg("sgo.boot_test", v, sizeof v) && v[0] == '1';
    if (!test) early_splash();
    setup_storage();
    sgo_clock_restore(DATA, say);       /* real time before anything uses TLS (Steam, Play Store, Wi-Fi WPA3) */
    {   /* memory: zram (default half of RAM), swapfile on persistent data, VM tuning, sgo-oomd, GPU cap by dock */
        char v[32];
        long z = arg("sgo.zram", v, sizeof v) ? atol(v) : -1, s = arg("sgo.swapfile", v, sizeof v) ? atol(v) : -1;
        sgo_mem_setup(DATA, g_persistent, z, s, say);
        status("zram", z == 0 ? "desligado" : "ativo");
    }
    io_tune();
    install_preloads();
    setup_vendor();
    if (!access(VENDOR "/lib/modules/modules.load", F_OK)) {
        gpu_wake();
        wifi_watch();
        sgo_audiod_start(DATA, say);
        rhos_modules();
    }
    setup_runtimes();
    if (access(VENDOR "/lib/modules/modules.load", F_OK)) load_runtime_modules("linux");
    /* Wi-Fi service: always (networks are added from the interface; an old rhos/wifi.conf is imported once).
       SGO_BG: no display/audio/input services in its namespace. Restarted by bt/net supervisor below if it dies. */
    if (!access("/sgo/rt/linux/usr/lib/sgo/netd", X_OK)) start_service("netd", "/usr/lib/sgo/netd");
    if (!access("/sgo/rt/linux/usr/lib/sgo/btd", X_OK) && !access("/sgo/sd/rhos/bluetooth-teste", F_OK)) start_service("btd", "/usr/lib/sgo/btd");
    if (test) {
        static SgoApp apps[32];
        int n = sgo_app_list(DATA, apps, 32);
        for (int i = 0; i < n; ++i) say("app: %s %s (%s)", apps[i].id, apps[i].version, apps[i].name);
        say(n > 0 ? "SGO_BOOT_OK apps=%d" : "SGO_BOOT_FAIL apps=%d", n);
        {   /* Android container root, checked from the real initramfs root (rootfs) like on the console:
               enter the root as sgo-android does, then do what Android 15's init does (setns + bind /bootstrap-apex) */
            pid_t cp = fork();
            int cst = 0;
            if (cp == 0) {
                int nsfd;
                if (unshare(CLONE_NEWNS)) _exit(10);
                mount(0, "/", 0, MS_REC | MS_PRIVATE, 0);
                mkdir("/run/ctest", 0755);
                if (mount("tmpfs", "/run/ctest", "tmpfs", 0, "mode=0755")) _exit(11);
                mkdir("/run/ctest/bootstrap-apex", 0755); mkdir("/run/ctest/apex", 0755); mkdir("/run/ctest/proc", 0755);
                mount("tmpfs", "/run/ctest/bootstrap-apex", "tmpfs", 0, "mode=0755");
                if (sgo_container_enter("/run/ctest")) _exit(12);
                if (mount("proc", "/proc", "proc", 0, 0)) _exit(13);
                if ((nsfd = open("/proc/self/ns/mnt", O_RDONLY)) < 0 || unshare(CLONE_NEWNS) || setns(nsfd, CLONE_NEWNS)) _exit(14);
                _exit(mount("/bootstrap-apex", "/apex", 0, MS_BIND | MS_REC, 0) ? 15 : 0);
            }
            if (cp > 0) waitpid(cp, &cst, 0);
            say(cp > 0 && WIFEXITED(cst) && !WEXITSTATUS(cst) ? "SGO_CONTAINER_ROOT_OK" : "SGO_CONTAINER_ROOT_FAIL código %d", WIFEXITED(cst) ? WEXITSTATUS(cst) : -1);
        }
        if (!arg("sgo.boot_test_ui", v, sizeof v)) halt(RB_POWER_OFF);
    }
    /* Display drivers may finish probing after init starts. */
    if (wait_for("/dev/fb0", 100)) say("aviso: /dev/fb0 não apareceu em 10 s");
    else say("framebuffer /dev/fb0 presente");
    save_logs();
    log_saver();
    sgo_clock_keeper();
    arg("sgo.rotate", rot, sizeof rot);
    snprintf(env_rot, sizeof env_rot, "SGO_ROTATE=%s", rot);
    static char tz[64] = "TZ=<-03>3";   /* interface clock: <data>/state/tz (POSIX TZ string), default Brasília (UTC-3) */
    {
        FILE *tf = fopen(DATA "/state/tz", "r");
        char line[56];
        if (tf) { if (fgets(line, sizeof line, tf)) { line[strcspn(line, "\r\n")] = 0; if (line[0] && !strpbrk(line, " /")) snprintf(tz, sizeof tz, "TZ=%s", line); } fclose(tf); }
    }
    for (;;) {
        char *envp[] = { "PATH=/sgo/bin", "HOME=/sgo/data", "SGO_ROOT=" DATA, env_rot, tz, splash_shown ? "SGO_SPLASH_SHOWN=1" : 0, 0 };
        time_t t0 = time(0);
        int r = run_ui(envp);
        if (r == 10) halt(RB_POWER_OFF);
        if (r == 11) halt(RB_AUTOBOOT);
        say("interface encerrou com código %d", r);
        save_logs();
        if (time(0) - t0 < 10) ++crashes; else crashes = 0;
        if (crashes >= 5) break;
        sleep(1);
    }
    /* Recovery hold: keep the console readable, change nothing, wait for power key reset. */
    say("SGO_RECOVERY: a interface falhou 5 vezes seguidas. Nada persistente foi alterado.");
    say("Segure POWER por 20 s para desligar. Diagnóstico em /run/sgo/boot.log");
    {
        static const char *paths[] = { "/proc/fb", "/proc/version", "/proc/bus/input/devices", 0 };
        char line[200];
        for (int i = 0; paths[i]; ++i) {
            int n = 0;
            say("--- %s", paths[i]);
            if (!(f = fopen(paths[i], "r"))) { say("(indisponível)"); continue; }
            while (n++ < 24 && fgets(line, sizeof line, f)) { line[strcspn(line, "\n")] = 0; if (line[0]) say("%s", line); }
            fclose(f);
        }
    }
    for (;;) { while (waitpid(-1, 0, WNOHANG) > 0) {} sleep(5); }
}
