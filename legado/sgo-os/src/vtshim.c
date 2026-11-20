/* vtshim.so (LD_PRELOAD for Xorg in the RhOS Linux runtime).
 * The official LineageOS kernel has no virtual terminals (CONFIG_VT off): Xorg 1.20 refuses to start with
 * "xf86OpenConsole: Cannot open virtual console 1". Xorg only needs the VT to switch the console into graphics
 * mode and to coordinate VT switches - neither exists here: the display belongs to whoever runs (the RhOS
 * interface steps aside while an app runs). This library hands Xorg a pseudo-terminal in place of /dev/ttyN /
 * /dev/tty0 and answers the VT/KD ioctls on it as a single, always-active VT 1. Input comes from libinput/evdev
 * and video from the NVIDIA driver, both unaffected. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define MAXFAKE 8
static int fake[MAXFAKE] = { -1, -1, -1, -1, -1, -1, -1, -1 };

static int is_vt_path(const char *p)
{
    if (!p) return 0;
    if (!strncmp(p, "/dev/tty", 8) && p[8] >= '0' && p[8] <= '9') return 1;      /* /dev/tty0 .. /dev/tty63 */
    if (!strncmp(p, "/dev/vc/", 8)) return 1;
    return 0;
}
static int is_fake(int fd) { for (int i = 0; i < MAXFAKE; ++i) if (fake[i] == fd && fd >= 0) return 1; return 0; }
static int make_fake(int flags)
{
    static int (*real_open)(const char *, int, ...);
    int fd;
    if (!real_open) real_open = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open");
    fd = real_open("/dev/ptmx", (flags & ~O_ACCMODE) | O_RDWR | O_NOCTTY);
    if (fd < 0) fd = real_open("/dev/null", O_RDWR);          /* no devpts: termios calls then just fail quietly */
    if (fd < 0) return fd;
    for (int i = 0; i < MAXFAKE; ++i) if (fake[i] < 0) { fake[i] = fd; break; }
    return fd;
}

int open(const char *p, int flags, ...)
{
    static int (*real)(const char *, int, ...);
    mode_t m = 0;
    if (flags & O_CREAT) { va_list a; va_start(a, flags); m = (mode_t)va_arg(a, int); va_end(a); }
    if (is_vt_path(p)) return make_fake(flags);
    if (!real) real = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open");
    return real(p, flags, m);
}
int open64(const char *p, int flags, ...)
{
    static int (*real)(const char *, int, ...);
    mode_t m = 0;
    if (flags & O_CREAT) { va_list a; va_start(a, flags); m = (mode_t)va_arg(a, int); va_end(a); }
    if (is_vt_path(p)) return make_fake(flags);
    if (!real) real = (int (*)(const char *, int, ...))dlsym(RTLD_NEXT, "open64");
    return real(p, flags, m);
}
int __open_2(const char *p, int flags) { return open(p, flags); }
int __open64_2(const char *p, int flags) { return open64(p, flags); }
int openat(int dfd, const char *p, int flags, ...)
{
    static int (*real)(int, const char *, int, ...);
    mode_t m = 0;
    if (flags & O_CREAT) { va_list a; va_start(a, flags); m = (mode_t)va_arg(a, int); va_end(a); }
    if (is_vt_path(p)) return make_fake(flags);
    if (!real) real = (int (*)(int, const char *, int, ...))dlsym(RTLD_NEXT, "openat");
    return real(dfd, p, flags, m);
}
int close(int fd)
{
    static int (*real)(int);
    for (int i = 0; i < MAXFAKE; ++i) if (fake[i] == fd) fake[i] = -1;
    if (!real) real = (int (*)(int))dlsym(RTLD_NEXT, "close");
    return real(fd);
}

int ioctl(int fd, unsigned long req, ...)
{
    static int (*real)(int, unsigned long, ...);
    va_list a;
    void *arg;
    va_start(a, req); arg = va_arg(a, void *); va_end(a);
    if (is_fake(fd)) {
        switch (req) {
        case VT_OPENQRY: if (arg) *(int *)arg = 1; return 0;
        case VT_GETSTATE: if (arg) { struct vt_stat *s = arg; s->v_active = 1; s->v_signal = 0; s->v_state = 1 << 1; } return 0;
        case VT_GETMODE: if (arg) memset(arg, 0, sizeof(struct vt_mode)); return 0;
        case KDGETMODE: if (arg) *(int *)arg = KD_TEXT; return 0;
        case KDGKBMODE: if (arg) *(int *)arg = K_XLATE; return 0;
        case KDGKBTYPE: if (arg) *(char *)arg = KB_101; return 0;
        case VT_ACTIVATE: case VT_WAITACTIVE: case VT_SETMODE: case VT_RELDISP: case VT_DISALLOCATE:
        case KDSETMODE: case KDSKBMODE: case KDSETLED: case KDGETLED: case VT_LOCKSWITCH: case VT_UNLOCKSWITCH:
#ifdef KDSKBMUTE
        case KDSKBMUTE:
#endif
            return 0;
        case 0x4B51:   /* KDSKBMUTE (absent from older kernel headers) */
            return 0;
        }
    }
    if (!real) real = (int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl");
    return real(fd, req, arg);
}
