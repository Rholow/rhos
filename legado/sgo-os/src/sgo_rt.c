/* sgo-rt: runs a program inside an SGO runtime (a full Linux userspace mounted by init at /sgo/rt/<name>).
 * The program gets its own PID and mount namespace: when it exits, every process it started is killed
 * and every mount it made is dropped, so the SGO interface always gets the screen and input back.
 * Usage: sgo-rt <runtime> <command> [args...]       (command is resolved inside the runtime)
 * Never touches eMMC/NAND; never changes clocks or voltages. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static int bind(const char *root, const char *src, const char *rel, unsigned long extra)
{
    char dst[400];
    snprintf(dst, sizeof dst, "%s%s", root, rel);
    mkdir(dst, 0755);
    if (mount(src, dst, 0, MS_BIND | MS_REC | extra, 0)) { fprintf(stderr, "sgo-rt: bind %s -> %s: %s\n", src, dst, strerror(errno)); return -1; }
    return 0;
}

static int valid_name(const char *s)
{
    if (!*s || strlen(s) > 32) return 0;
    for (; *s; ++s) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '-')) return 0;
    return 1;
}

int main(int argc, char **argv)
{
    char root[200], p[400], home[300];
    const char *data = getenv("SGO_ROOT") ? getenv("SGO_ROOT") : "/sgo/data";
    pid_t pid;
    int st;
    if (argc < 3 || !valid_name(argv[1])) { fprintf(stderr, "uso: sgo-rt <runtime> <comando> [args]\n"); return 64; }
    snprintf(root, sizeof root, "/sgo/rt/%s", argv[1]);
    snprintf(p, sizeof p, "%s/usr/lib/sgo/session", root);
    if (access(p, X_OK)) { fprintf(stderr, "sgo-rt: runtime %s não está montado\n", argv[1]); return 69; }
    if (unshare(CLONE_NEWNS | CLONE_NEWPID | CLONE_NEWUTS | CLONE_NEWIPC)) { perror("sgo-rt: unshare"); return 71; }
    mount(0, "/", 0, MS_REC | MS_PRIVATE, 0);
    pid = fork();
    if (pid < 0) { perror("sgo-rt: fork"); return 71; }
    if (pid > 0) {   /* outside the namespace: wait; the kernel kills the whole namespace when its PID 1 exits */
        while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
        return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
    }
    /* PID 1 of the runtime namespace */
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    sethostname("sgo", 3);
    if (bind(root, "/dev", "/dev", 0) || bind(root, "/sys", "/sys", 0)) _exit(71);
    {   /* runtimes never get raw access to the card/eMMC: Hekate, boot files and NAND stay out of reach */
        DIR *dd;
        struct dirent *de;
        snprintf(p, sizeof p, "%s/dev", root);
        if ((dd = opendir(p))) {
            while ((de = readdir(dd))) {
                char node[400];
                if (strncmp(de->d_name, "mmcblk", 6)) continue;
                snprintf(node, sizeof node, "%s/dev/%s", root, de->d_name);
                if (mount("/dev/null", node, 0, MS_BIND, 0)) fprintf(stderr, "sgo-rt: não foi possível ocultar %s\n", de->d_name);
            }
            closedir(dd);
        }
    }
    snprintf(p, sizeof p, "%s/proc", root); mkdir(p, 0555);
    if (mount("proc", p, "proc", MS_NOSUID | MS_NODEV | MS_NOEXEC, 0)) { perror("sgo-rt: proc"); _exit(71); }
    snprintf(p, sizeof p, "%s/run", root); mount("tmpfs", p, "tmpfs", MS_NOSUID | MS_NODEV, "size=64m,mode=0755");
    snprintf(p, sizeof p, "%s/tmp", root); mount("tmpfs", p, "tmpfs", MS_NOSUID | MS_NODEV, "size=512m,mode=1777");
    snprintf(p, sizeof p, "%s/dev/shm", root); mkdir(p, 01777); mount("tmpfs", p, "tmpfs", MS_NOSUID | MS_NODEV, "size=256m,mode=1777");
    snprintf(home, sizeof home, "%s/home/%s", data, argv[1]);
    mkdir(data, 0755); snprintf(p, sizeof p, "%s/home", data); mkdir(p, 0755); mkdir(home, 0755);
    if (bind(root, home, "/root", 0)) _exit(71);
    snprintf(p, sizeof p, "%s/sgo-run", root); mkdir(p, 0755);
    bind(root, "/run/sgo", "/sgo-run", MS_RDONLY);
    if (!access("/sgo/sd/rhos", F_OK)) { snprintf(p, sizeof p, "%s/sgo-sd", root); mkdir(p, 0755); bind(root, "/sgo/sd", "/sgo-sd", MS_RDONLY); }
    if (chroot(root) || chdir("/root")) { perror("sgo-rt: chroot"); _exit(71); }
    {
        char *env[] = { "PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin", "HOME=/root", "LANG=C.UTF-8",
                        "XDG_RUNTIME_DIR=/run/user/0", "TERM=linux", 0, 0, 0, 0, 0 };
        static char rot[32], app[80], tz[72];
        int n = 5;
        if (getenv("SGO_BG")) env[n++] = "SGO_BG=1";
        if (getenv("TZ") && strlen(getenv("TZ")) < 64) { snprintf(tz, sizeof tz, "TZ=%s", getenv("TZ")); env[n++] = tz; }
        if (getenv("SGO_ROTATE")) { snprintf(rot, sizeof rot, "SGO_ROTATE=%s", getenv("SGO_ROTATE")); env[n++] = rot; }
        if (getenv("SGO_APP_ID")) { snprintf(app, sizeof app, "SGO_APP_ID=%s", getenv("SGO_APP_ID")); env[n++] = app; }
        argv[1] = "/usr/lib/sgo/session";
        execve(argv[1], argv + 1, env);
        perror("sgo-rt: session");
        _exit(127);
    }
}
