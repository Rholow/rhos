#include "sgo_input.h"
#include "sgo_gfx.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define MAXDEV 16
typedef struct {
    int fd, num;
    char name[64];
    int ax_min[6], ax_max[6];      /* ABS_X, ABS_Y, MT_X, MT_Y, ABS_RX, ABS_RY */
    int stick_x, stick_y, hat_x, hat_y, tx, ty, tdown, tpending;
} Dev;

static Dev dev[MAXDEV];
static int ndev;
static unsigned held;
static int touch_on, touch_x, touch_y;
static FILE *script;
static int script_wait;
static long last_scan;
static InEvent queue[32];
static int qh, qt;

static const char *names[IN_COUNT] = { "-", "CIMA", "BAIXO", "ESQUERDA", "DIREITA", "A", "B", "X", "Y", "L", "R", "START", "HOME", "TOQUE", "SHOT", "QUIT", "POWER", "TOQUE-INICIO", "VOL+", "VOL-", "MENOS", "ZL", "ZR", "CAPTURA", "L3 (analógico)", "R3 (analógico)" };
static int rep_type;            /* direction being auto-repeated */
static long rep_next;
const char *input_name(int t) { return t > 0 && t < IN_COUNT ? names[t] : "-"; }
int input_device_count(void) { return ndev; }
const char *input_device_name(int i) { return i >= 0 && i < ndev ? dev[i].name : ""; }
unsigned input_held(void) { return held; }
/* analog sticks, -100..100 (left = ABS_X/Y, right = ABS_RX/RY), for the controller test */
static int stick_v[4];
static int norm(int v, int mn, int mx) { long span = (long)mx - mn; if (span <= 0) return 0; long r = ((long)v - mn) * 200 / span - 100; return (int)(r < -100 ? -100 : r > 100 ? 100 : r); }
void input_stick(int right, int *x, int *y) { *x = stick_v[right ? 2 : 0]; *y = stick_v[right ? 3 : 1]; }
int input_touch(int *x, int *y) { if (x) *x = touch_x; if (y) *y = touch_y; return touch_on; }
int input_scripted(void) { return script != 0; }

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static void push(int type, int x, int y)
{
    int n = (qt + 1) % 32;
    if (n == qh) return;
    queue[qt].type = type; queue[qt].x = x; queue[qt].y = y; queue[qt].arg[0] = 0;
    qt = n;
}

static void set_held(int type, int down)
{
    if (down) {
        if (!(held & (1u << type))) {
            push(type, 0, 0);
            if (type >= IN_UP && type <= IN_RIGHT) { rep_type = type; rep_next = now_ms() + 330; }   /* hold-to-scroll */
        }
        held |= 1u << type;
    } else {
        held &= ~(1u << type);
        if (type == rep_type) rep_type = 0;
    }
}

static int key_map(int code)
{
    switch (code) {
    case KEY_UP: case BTN_DPAD_UP: return IN_UP;
    case KEY_DOWN: case BTN_DPAD_DOWN: return IN_DOWN;
    /* console volume buttons change the volume (sgo-audiod sets the codec; the interface shows the indicator) */
    case KEY_VOLUMEUP: return IN_VOLUP;
    case KEY_VOLUMEDOWN: return IN_VOLDOWN;
    case KEY_LEFT: case BTN_DPAD_LEFT: return IN_LEFT;
    case KEY_RIGHT: case BTN_DPAD_RIGHT: return IN_RIGHT;
    /* Nintendo layout: A is the east button, B the south one. KEY_POWER lets the
     * console be driven with volume +/- and power when no controller driver is up. */
    case KEY_ENTER: case KEY_SPACE: case BTN_EAST: return IN_A;
    case KEY_POWER: case KEY_SLEEP: return IN_POWER;          /* Switch behaviour: power button = sleep */
    case KEY_ESC: case KEY_BACKSPACE: case BTN_SOUTH: return IN_B;
    case KEY_X: case BTN_NORTH: return IN_X;
    case KEY_Y: case BTN_WEST: return IN_Y;
    case KEY_Q: case BTN_TL: return IN_L;
    case KEY_W: case BTN_TR: return IN_R;
    case KEY_1: case BTN_TL2: return IN_ZL;                   /* ZL / ZR are their own buttons (Joy-Con, Pro) */
    case KEY_2: case BTN_TR2: return IN_ZR;
    case KEY_TAB: case KEY_EQUAL: case BTN_START: return IN_START;     /* + */
    case KEY_HOME: case BTN_MODE: return IN_HOME;
    case KEY_MINUS: case BTN_SELECT: return IN_MINUS;                 /* - */
    case KEY_SYSRQ: case BTN_Z: return IN_CAPTURE;                    /* Joy-Con capture button */
    case BTN_THUMBL: return IN_L3;
    case BTN_THUMBR: return IN_R3;
    default: return 0;
    }
}

static void axis_pair(int *state, int value, int neg, int pos)
{
    if (value == *state) return;
    if (*state < 0) set_held(neg, 0);
    if (*state > 0) set_held(pos, 0);
    *state = value;
    if (value < 0) set_held(neg, 1);
    if (value > 0) set_held(pos, 1);
}

static int tri(int v, int mn, int mx)
{
    int mid = (mn + mx) / 2, span = (mx - mn) / 2;
    if (span <= 0) return 0;
    return v < mid - span * 6 / 10 ? -1 : (v > mid + span * 6 / 10 ? 1 : 0);
}

static int touch_override = -1, raw_x, raw_y, raw_mx, raw_my;
void input_set_touch_rot(int r) { touch_override = r >= 0 && r <= 3 ? r : -1; }
int input_touch_raw(int *x, int *y, int *mx, int *my) { *x = raw_x; *y = raw_y; *mx = raw_mx; *my = raw_my; return raw_mx > 0; }

/* Rotation to undo for a touch panel. A panel whose axes have the same aspect as the
 * framebuffer reports in framebuffer coordinates and follows the display rotation.
 * A panel that already reports in the upright landscape orientation (the Switch FTM4
 * driver does: seen on hardware 2026-11-16) is aligned with display rotation 3. */
int input_touch_rot(int disp_rot, int fb_w, int fb_h, int t_w, int t_h)
{
    if (touch_override >= 0) return touch_override;
    return ((fb_w < fb_h) != (t_w < t_h)) ? (disp_rot + 1) % 4 : disp_rot;
}

void input_map_touch(int rot, int t_w, int t_h, int tx, int ty, int *x, int *y)
{
    long fx = t_w > 0 ? (long)tx * 10000 / t_w : 0, fy = t_h > 0 ? (long)ty * 10000 / t_h : 0, lx, ly;
    switch (rot) {
    case 1:  lx = fy;         ly = 10000 - fx; break;
    case 2:  lx = 10000 - fx; ly = 10000 - fy; break;
    case 3:  lx = 10000 - fy; ly = fx;         break;
    default: lx = fx;         ly = fy;         break;
    }
    if (lx < 0) lx = 0;
    if (lx > 10000) lx = 10000;
    if (ly < 0) ly = 0;
    if (ly > 10000) ly = 10000;
    *x = (int)(lx * (LW - 1) / 10000); *y = (int)(ly * (LH - 1) / 10000);
}

static void touch_logical(Dev *d, int *x, int *y)
{
    int w = d->ax_max[2] - d->ax_min[2], h = d->ax_max[3] - d->ax_min[3];
    raw_x = d->tx; raw_y = d->ty; raw_mx = d->ax_max[2]; raw_my = d->ax_max[3];
    input_map_touch(input_touch_rot(gfx_rotation(), gfx_phys_w(), gfx_phys_h(), w, h), w, h, d->tx - d->ax_min[2], d->ty - d->ax_min[3], x, y);
}

static void handle(Dev *d, const struct input_event *ev)
{
    if (ev->type == EV_KEY) {
        if (ev->code == BTN_TOUCH) { d->tdown = ev->value; d->tpending = 1; return; }
        int m = key_map(ev->code);
        if (m && ev->value != 2) set_held(m, ev->value);
    } else if (ev->type == EV_ABS) {
        switch (ev->code) {
        case ABS_HAT0X: axis_pair(&d->hat_x, ev->value < 0 ? -1 : ev->value > 0, IN_LEFT, IN_RIGHT); break;
        case ABS_HAT0Y: axis_pair(&d->hat_y, ev->value < 0 ? -1 : ev->value > 0, IN_UP, IN_DOWN); break;
        case ABS_X: if (d->ax_max[2] > d->ax_min[2] && d->ax_max[0] == d->ax_max[2]) { d->tx = ev->value; break; }
                    stick_v[0] = norm(ev->value, d->ax_min[0], d->ax_max[0]);
                    axis_pair(&d->stick_x, tri(ev->value, d->ax_min[0], d->ax_max[0]), IN_LEFT, IN_RIGHT); break;
        case ABS_Y: if (d->ax_max[3] > d->ax_min[3] && d->ax_max[1] == d->ax_max[3]) { d->ty = ev->value; break; }
                    stick_v[1] = norm(ev->value, d->ax_min[1], d->ax_max[1]);
                    axis_pair(&d->stick_y, tri(ev->value, d->ax_min[1], d->ax_max[1]), IN_UP, IN_DOWN); break;
        case ABS_RX: stick_v[2] = norm(ev->value, d->ax_min[4], d->ax_max[4]); break;
        case ABS_RY: stick_v[3] = norm(ev->value, d->ax_min[5], d->ax_max[5]); break;
        case ABS_MT_POSITION_X: d->tx = ev->value; d->tpending = 1; break;
        case ABS_MT_POSITION_Y: d->ty = ev->value; d->tpending = 1; break;
        case ABS_MT_TRACKING_ID: d->tdown = ev->value >= 0; d->tpending = 1; break;
        }
    } else if (ev->type == EV_SYN && ev->code == SYN_REPORT && d->tpending) {
        d->tpending = 0;
        if (d->ax_max[2] > d->ax_min[2]) {
            int was = touch_on;
            touch_logical(d, &touch_x, &touch_y);
            touch_on = d->tdown;
            if (!was && touch_on) push(IN_TOUCH_DOWN, touch_x, touch_y);   /* instant visual feedback */
            if (was && !touch_on) push(IN_TOUCH, touch_x, touch_y);        /* tap = release */
        }
    }
}

static void scan(void)
{
    DIR *dir = opendir("/dev/input");
    struct dirent *de;
    last_scan = now_ms();
    if (!dir) return;
    while ((de = readdir(dir)) && ndev < MAXDEV) {
        int num, known = 0;
        char path[64];
        if (sscanf(de->d_name, "event%d", &num) != 1) continue;
        for (int i = 0; i < ndev; ++i) known |= dev[i].num == num;
        if (known) continue;
        snprintf(path, sizeof path, "/dev/input/%s", de->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        Dev *d = &dev[ndev++];
        memset(d, 0, sizeof *d);
        d->fd = fd; d->num = num;
        if (ioctl(fd, EVIOCGNAME(sizeof d->name), d->name) < 0) snprintf(d->name, sizeof d->name, "event%d", num);
        static const int codes[6] = { ABS_X, ABS_Y, ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_RX, ABS_RY };
        for (int i = 0; i < 6; ++i) { struct input_absinfo ai; if (!ioctl(fd, EVIOCGABS(codes[i]), &ai)) { d->ax_min[i] = ai.minimum; d->ax_max[i] = ai.maximum; } }
    }
    closedir(dir);
}

void input_open(void)
{
    const char *s = getenv("SGO_INPUT_SCRIPT");
    held = 0; touch_on = 0; qh = qt = 0;
    if (s) { if (!script) { script = fopen(s, "r"); script_wait = 0; } if (script) return; }
    scan();
}

void input_close(void)
{
    for (int i = 0; i < ndev; ++i) close(dev[i].fd);
    ndev = 0; held = 0; touch_on = 0;
    /* the script stream stays open: a launched app continues reading the same file */
}

/* Script lines: "key a", "hold left 12", "wait 5" (loop turns), "sleep 2" (seconds), "touch 640 360", "shot name", "quit". */
static int script_step(InEvent *e)
{
    char line[128], cmd[16], a[64];
    static int hold_type, hold_left;
    if (hold_left > 0 && --hold_left == 0) held &= ~(1u << hold_type);
    if (script_wait > 0) { --script_wait; return 0; }
    for (;;) {
        int n = 0;
        if (!fgets(line, sizeof line, script)) { e->type = IN_QUIT; return 1; }
        a[0] = 0;
        if (sscanf(line, "%15s %63s %d", cmd, a, &n) < 1 || cmd[0] == '#') continue;
        if (!strcmp(cmd, "wait")) { script_wait = atoi(a); return 0; }
        if (!strcmp(cmd, "sleep")) { sleep((unsigned)atoi(a)); continue; }   /* real seconds: lets background jobs finish */
        if (!strcmp(cmd, "quit")) { e->type = IN_QUIT; return 1; }
        if (!strcmp(cmd, "shot")) { e->type = IN_SHOT; snprintf(e->arg, sizeof e->arg, "%s", a); return 1; }
        if (!strcmp(cmd, "touch")) { e->type = IN_TOUCH; e->x = atoi(a); e->y = n; return 1; }
        if (!strcmp(cmd, "key") || !strcmp(cmd, "hold")) {
            for (int t = 1; t < IN_COUNT; ++t) {
                static const char *k[IN_COUNT] = { "", "up", "down", "left", "right", "a", "b", "x", "y", "l", "r", "start", "home", 0, 0, 0, "power", 0, "volup", "voldown", "minus", "zl", "zr", "capture", "l3", "r3" };
                if (k[t] && !strcmp(k[t], a)) {
                    if (cmd[0] == 'h') { hold_type = t; hold_left = n > 0 ? n : 1; held |= 1u << t; }
                    e->type = t; return 1;
                }
            }
        }
    }
}

int input_poll(InEvent *e, int timeout_ms)
{
    memset(e, 0, sizeof *e);
    if (script) {
        if (timeout_ms > 0) { struct timespec t = { 0, 2000000 }; nanosleep(&t, 0); }
        return script_step(e);
    }
    if (qh == qt && rep_type && (held & (1u << rep_type))) {        /* auto-repeat of a held direction */
        long now = now_ms(), wait = rep_next - now;
        if (wait <= 0) { rep_next = now + 85; push(rep_type, 0, 0); }
        else if (timeout_ms < 0 || wait < timeout_ms) timeout_ms = (int)wait;
    }
    if (qh == qt) {
        struct pollfd p[MAXDEV];
        if (now_ms() - last_scan > 2000) scan();
        for (int i = 0; i < ndev; ++i) { p[i].fd = dev[i].fd; p[i].events = POLLIN; p[i].revents = 0; }
        if (ndev == 0) { if (timeout_ms > 0) usleep((useconds_t)timeout_ms * 1000); return 0; }
        if (poll(p, (nfds_t)ndev, timeout_ms) > 0) {
            for (int i = 0; i < ndev; ++i) {
                struct input_event ev[32];
                ssize_t n;
                if (p[i].revents & (POLLERR | POLLHUP | POLLNVAL)) { close(dev[i].fd); dev[i] = dev[--ndev]; --i; held = 0; continue; }
                if (!(p[i].revents & POLLIN)) continue;
                while ((n = read(dev[i].fd, ev, sizeof ev)) > 0)
                    for (size_t k = 0; k < (size_t)n / sizeof ev[0]; ++k) handle(&dev[i], &ev[k]);
            }
        }
    }
    if (qh == qt) return 0;
    *e = queue[qh]; qh = (qh + 1) % 32;
    return 1;
}
