/* sgo-padd: joins the two Joy-Cons attached to the console rails (kernel driver joycon-serdev exposes them as two
 * half controllers, "Nintendo Switch Left/Right Joy-Con Serial") into ONE standard gamepad for games, with the
 * Xbox 360 layout every game, SDL, Wine/Proton and Steam know:
 *   face buttons by position (bottom = A/south ...), L/R = LB/RB, ZL/ZR = analog triggers LT/RT (0..255),
 *   - = Back, + = Start, HOME = Guide, stick clicks = L3/R3, D-pad = hat, both sticks full range.
 * The halves are grabbed (EVIOCGRAB) so games see only the joined pad; it runs inside the game session and ends
 * with it, so the RhOS interface and Android get the original devices back. Detaching/attaching is followed live.
 * Bluetooth Joy-Cons are joined by joycond and Pro Controllers are complete already: those are left alone. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <time.h>
#include <unistd.h>

typedef struct { int fd, num, side; struct input_absinfo ax[2]; } Half;     /* side 0 = left, 1 = right */
static Half half[2] = { { -1, -1, 0, {{0}} }, { -1, -1, 1, {{0}} } };
static int ui = -1;

static void emit(int type, int code, int value)
{
    struct input_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = (unsigned short)type; ev.code = (unsigned short)code; ev.value = value;
    if (write(ui, &ev, sizeof ev) != sizeof ev) {}
}

static int create_pad(void)
{
    struct uinput_user_dev u;
    static const int keys[] = { BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR, BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR };
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    ioctl(fd, UI_SET_EVBIT, EV_KEY); ioctl(fd, UI_SET_EVBIT, EV_ABS); ioctl(fd, UI_SET_EVBIT, EV_SYN);
    for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; ++i) ioctl(fd, UI_SET_KEYBIT, keys[i]);
    memset(&u, 0, sizeof u);
    snprintf(u.name, sizeof u.name, "Microsoft X-Box 360 pad (RhOS Joy-Con)");
    u.id.bustype = BUS_USB; u.id.vendor = 0x045e; u.id.product = 0x028e; u.id.version = 0x0110;
    for (int a = ABS_X; a <= ABS_RY; ++a) { if (a == ABS_Z) continue; ioctl(fd, UI_SET_ABSBIT, a); u.absmin[a] = -32768; u.absmax[a] = 32767; u.absflat[a] = 128; u.absfuzz[a] = 16; }
    ioctl(fd, UI_SET_ABSBIT, ABS_Z); u.absmin[ABS_Z] = 0; u.absmax[ABS_Z] = 255;
    ioctl(fd, UI_SET_ABSBIT, ABS_RZ); u.absmin[ABS_RZ] = 0; u.absmax[ABS_RZ] = 255;
    ioctl(fd, UI_SET_ABSBIT, ABS_HAT0X); u.absmin[ABS_HAT0X] = -1; u.absmax[ABS_HAT0X] = 1;
    ioctl(fd, UI_SET_ABSBIT, ABS_HAT0Y); u.absmin[ABS_HAT0Y] = -1; u.absmax[ABS_HAT0Y] = 1;
    if (write(fd, &u, sizeof u) != sizeof u || ioctl(fd, UI_DEV_CREATE)) { close(fd); return -1; }
    return fd;
}

static int scale(const struct input_absinfo *a, int v)
{
    long span = (long)a->maximum - a->minimum, r;
    if (span <= 0) return 0;
    r = ((long)v - a->minimum) * 65535 / span - 32768;
    return (int)(r < -32768 ? -32768 : r > 32767 ? 32767 : r);
}

/* attaches newly appeared rail Joy-Cons */
static void scan(void)
{
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    while (d && (e = readdir(d))) {
        char p[300], name[128] = "";
        int num, fd, side;
        if (sscanf(e->d_name, "event%d", &num) != 1) continue;
        if (half[0].num == num || half[1].num == num) continue;
        snprintf(p, sizeof p, "/dev/input/%s", e->d_name);
        if ((fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) < 0) continue;
        ioctl(fd, EVIOCGNAME(sizeof name), name);
        side = strstr(name, "Left Joy-Con Serial") ? 0 : strstr(name, "Right Joy-Con Serial") ? 1 : -1;
        if (side < 0 || half[side].fd >= 0 || ioctl(fd, EVIOCGRAB, 1)) { close(fd); continue; }
        half[side].fd = fd; half[side].num = num;
        ioctl(fd, EVIOCGABS(side ? ABS_RX : ABS_X), &half[side].ax[0]);
        ioctl(fd, EVIOCGABS(side ? ABS_RY : ABS_Y), &half[side].ax[1]);
        fprintf(stderr, "sgo-padd: Joy-Con %s ligado ao controle único\n", side ? "direito" : "esquerdo");
    }
    if (d) closedir(d);
}

static int hat_x[2], hat_y[2];   /* -1/0/1 contributions of the left D-pad buttons */
static long home_down;           /* HOME held 2 s = close the game (the halves are grabbed: nobody else sees it) */
static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }
static void handle(Half *h, const struct input_event *ev)
{
    if (ev->type == EV_KEY && ev->value != 2) {
        int v = ev->value != 0;
        if (ev->code == BTN_MODE) home_down = v ? now_ms() : 0;
        switch (ev->code) {
        case BTN_SOUTH: case BTN_EAST: case BTN_NORTH: case BTN_WEST:
        case BTN_TL: case BTN_TR: case BTN_SELECT: case BTN_START: case BTN_MODE:
        case BTN_THUMBL: case BTN_THUMBR: emit(EV_KEY, ev->code, v); break;
        case BTN_TL2: emit(EV_ABS, ABS_Z, v ? 255 : 0); break;
        case BTN_TR2: emit(EV_ABS, ABS_RZ, v ? 255 : 0); break;
        case BTN_DPAD_LEFT: hat_x[0] = v; emit(EV_ABS, ABS_HAT0X, hat_x[1] - hat_x[0]); break;
        case BTN_DPAD_RIGHT: hat_x[1] = v; emit(EV_ABS, ABS_HAT0X, hat_x[1] - hat_x[0]); break;
        case BTN_DPAD_UP: hat_y[0] = v; emit(EV_ABS, ABS_HAT0Y, hat_y[1] - hat_y[0]); break;
        case BTN_DPAD_DOWN: hat_y[1] = v; emit(EV_ABS, ABS_HAT0Y, hat_y[1] - hat_y[0]); break;
        default: return;          /* capture button: not part of the Xbox layout */
        }
    } else if (ev->type == EV_ABS) {
        if (h->side == 0 && ev->code == ABS_X) emit(EV_ABS, ABS_X, scale(&h->ax[0], ev->value));
        else if (h->side == 0 && ev->code == ABS_Y) emit(EV_ABS, ABS_Y, scale(&h->ax[1], ev->value));
        else if (h->side == 1 && ev->code == ABS_RX) emit(EV_ABS, ABS_RX, scale(&h->ax[0], ev->value));
        else if (h->side == 1 && ev->code == ABS_RY) emit(EV_ABS, ABS_RY, scale(&h->ax[1], ev->value));
        else return;
    } else if (ev->type == EV_SYN && ev->code == SYN_REPORT) {
        emit(EV_SYN, SYN_REPORT, 0);
    }
}

int main(void)
{
    long last_scan = 0;
    prctl(PR_SET_NAME, "sgo-padd");
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    signal(SIGPIPE, SIG_IGN);
    if ((ui = create_pad()) < 0) { fprintf(stderr, "sgo-padd: /dev/uinput indisponível (%s)\n", strerror(errno)); return 1; }
    for (;;) {
        struct pollfd p[2];
        int n = 0, idx[2];
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC, &t);
        if (t.tv_sec - last_scan >= 2) { last_scan = t.tv_sec; scan(); }
        for (int s = 0; s < 2; ++s) if (half[s].fd >= 0) { p[n].fd = half[s].fd; p[n].events = POLLIN; p[n].revents = 0; idx[n++] = s; }
        if (poll(p, (nfds_t)n, home_down ? 200 : n ? 1000 : 2000) < 0 && errno != EINTR) break;
        if (home_down && now_ms() - home_down >= 2000) {
            /* every process of this game session except its init (the session script, which then ends) */
            fprintf(stderr, "sgo-padd: HOME segurado 2 s - fechando o jogo\n");
            kill(-1, SIGTERM); sleep(1); kill(-1, SIGKILL);
            return 0;
        }
        for (int i = 0; i < n; ++i) {
            Half *h = &half[idx[i]];
            if (p[i].revents & (POLLERR | POLLHUP | POLLNVAL)) { close(h->fd); h->fd = -1; h->num = -1; fprintf(stderr, "sgo-padd: Joy-Con %s solto\n", idx[i] ? "direito" : "esquerdo"); continue; }
            if (p[i].revents & POLLIN) {
                struct input_event ev[32];
                ssize_t r = read(h->fd, ev, sizeof ev);
                if (r < 0 && errno == ENODEV) { close(h->fd); h->fd = -1; h->num = -1; continue; }
                for (int k = 0; r > 0 && k < (int)(r / (ssize_t)sizeof ev[0]); ++k) handle(h, &ev[k]);
            }
        }
    }
    ioctl(ui, UI_DEV_DESTROY);
    return 0;
}
