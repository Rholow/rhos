/* Reproduces what Android 15's init does in SetupMountNamespaces inside the RhOS container:
 * remember /proc/self/ns/mnt, unshare a new mount namespace, setns() back, bind-mount /bootstrap-apex.
 * With a chroot root the setns() drops the process back into the outer root (ENOENT, the 2.0.1 failure);
 * with pivot_root (what sgo-android does now) it works. Run as root: ./test_pivot <chroot|pivot> */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    const char *R = "/tmp/rhos-pivot/root";
    int pivot = argc > 1 && !strcmp(argv[1], "pivot");
    pid_t p;
    int st;
    if (unshare(CLONE_NEWNS)) { perror("unshare"); return 2; }
    mount(0, "/", 0, MS_REC | MS_PRIVATE, 0);
    mkdir("/tmp/rhos-pivot", 0755); mkdir(R, 0755);
    if (mount("tmpfs", R, "tmpfs", 0, "mode=0755")) { perror("tmpfs"); return 2; }
    mkdir("/tmp/rhos-pivot/root/bootstrap-apex", 0755); mkdir("/tmp/rhos-pivot/root/apex", 0755); mkdir("/tmp/rhos-pivot/root/proc", 0755);
    mount("tmpfs", "/tmp/rhos-pivot/root/bootstrap-apex", "tmpfs", 0, "mode=0755");
    if ((p = fork()) == 0) {
        int nsfd, r;
        if (unshare(CLONE_NEWNS)) _exit(10);
        mount(0, "/", 0, MS_REC | MS_PRIVATE, 0);
        mount("proc", "/tmp/rhos-pivot/root/proc", "proc", 0, 0);
        if (pivot) { if (chdir(R) || syscall(SYS_pivot_root, ".", ".") || umount2(".", MNT_DETACH) || chdir("/")) _exit(11); }
        else if (chroot(R) || chdir("/")) _exit(12);
        /* --- Android init: SetupMountNamespaces --- */
        nsfd = open("/proc/self/ns/mnt", O_RDONLY);
        if (nsfd < 0 || unshare(CLONE_NEWNS)) _exit(13);
        if (setns(nsfd, CLONE_NEWNS)) _exit(14);
        r = mount("/bootstrap-apex", "/apex", 0, MS_BIND | MS_REC, 0);
        printf("%s: bind /bootstrap-apex -> %s\n", pivot ? "pivot_root" : "chroot", r ? strerror(errno) : "ok");
        _exit(r ? 1 : 0);
    }
    waitpid(p, &st, 0);
    umount2(R, MNT_DETACH);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 3;
}
