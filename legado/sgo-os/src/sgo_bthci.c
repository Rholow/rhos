/* sgo-bthci: Bluetooth for the Linux side of RhOS on the official LineageOS kernel.
 * That kernel has HCI-UART only with the TI "LL" protocol (no H4/Broadcom), so the BCM4356 controller on
 * /dev/ttyTHS3 is brought up here in user space, the same way the LineageOS Broadcom vendor library does it:
 *   rfkill power cycle -> HCI reset @115200 -> download minidriver -> send BCM4356A3.hcd (patchram)
 *   -> reset -> UART 3 Mbaud -> set a stable per-console BD address -> sleep mode off
 * then the controller is bridged to the kernel Bluetooth core through /dev/vhci (hci_vhci.ko built from the very
 * same kernel sources and configuration, CRC-verified), so BlueZ sees a normal hci0.
 * While Android runs (/run/sgo/android-active) the UART is handed to Android's own Bluetooth stack.
 * Log: /run/sgo/bthci.log. Never touches eMMC/NAND; never changes clocks or voltages. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <asm/termbits.h>
#include <asm/ioctls.h>

#define TTY "/dev/ttyTHS3"
#define HCD "/vendor/firmware/BCM4356A3.hcd"
static FILE *lg;
static const char *data_dir = "/sgo/data";

static void say(const char *fmt, ...)
{
    va_list ap;
    char b[300];
    va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (lg) { fprintf(lg, "%s\n", b); fflush(lg); }
}
static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }
static void msleep(int m) { struct timespec t = { m / 1000, (m % 1000) * 1000000L }; nanosleep(&t, 0); }

static int flowctl = 1;     /* hardware flow control (RTS/CTS); one bring-up variant tries without it */
static int set_baud(int fd, int baud)
{
    struct termios2 t;
    if (ioctl(fd, TCGETS2, &t)) return -1;
    t.c_iflag = 0; t.c_oflag = 0; t.c_lflag = 0;
    t.c_cflag &= ~(CBAUD | CSIZE | PARENB | CSTOPB | CRTSCTS);
    t.c_cflag |= BOTHER | CS8 | CLOCAL | CREAD | (flowctl ? CRTSCTS : 0);
    t.c_ispeed = t.c_ospeed = (speed_t)baud;
    t.c_cc[VMIN] = 0; t.c_cc[VTIME] = 0;
    return ioctl(fd, TCSETS2, &t);
}

static int rfkill(int on)
{
    DIR *d = opendir("/sys/class/rfkill");
    struct dirent *e;
    int done = -1;
    while (d && (e = readdir(d))) {
        char p[300], type[32] = "";
        FILE *f;
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "/sys/class/rfkill/%s/type", e->d_name);
        if ((f = fopen(p, "r"))) { if (!fgets(type, sizeof type, f)) type[0] = 0; fclose(f); }
        if (strncmp(type, "bluetooth", 9)) continue;
        snprintf(p, sizeof p, "/sys/class/rfkill/%s/state", e->d_name);
        if ((f = fopen(p, "w"))) { fputs(on ? "1" : "0", f); fclose(f); done = 0; }
    }
    if (d) closedir(d);
    return done;
}

/* BT_WAKE (bluedroid_pm ext-wake GPIO, /proc/bluetooth/sleep/btwake): the patched firmware may sleep unless the
   host asserts it (LineageOS's libbt drives it through "upio"); "1" = keep the controller awake */
static void btwake(int v)
{
    FILE *f = fopen("/proc/bluetooth/sleep/btwake", "w");
    if (f) { fputs(v ? "1" : "0", f); fclose(f); }
}

/* reads one H4 packet (type + payload) with a deadline; returns its length or -1 */
static int read_full(int fd, uint8_t *b, int n, long deadline)
{
    int got = 0;
    while (got < n) {
        struct pollfd p = { fd, POLLIN, 0 };
        long left = deadline - ms();
        if (left <= 0 || poll(&p, 1, (int)left) <= 0) return -1;
        ssize_t r = read(fd, b + got, (size_t)(n - got));
        if (r < 0 && errno != EINTR && errno != EAGAIN) return -1;
        if (r > 0) got += (int)r;
    }
    return got;
}
static int read_packet(int fd, uint8_t *b, int max, int timeout_ms)
{
    long dl = ms() + timeout_ms;
    int hl, len;
    if (read_full(fd, b, 1, dl) != 1) return -1;
    switch (b[0]) {
    case 4: hl = 2; break;     /* event: code, len */
    case 2: hl = 4; break;     /* ACL: handle(2), len(2) */
    case 3: hl = 3; break;     /* SCO: handle(2), len(1) */
    default: return -2;        /* out of sync */
    }
    if (read_full(fd, b + 1, hl, dl) != hl) return -1;
    len = b[0] == 4 ? b[2] : b[0] == 2 ? (b[3] | b[4] << 8) : b[3];
    if (1 + hl + len > max) return -2;
    if (len && read_full(fd, b + 1 + hl, len, dl) != len) return -1;
    return 1 + hl + len;
}

/* sends an HCI command and waits for its Command Complete; returns status or -1 */
static int hci_cmd(int fd, uint16_t op, const uint8_t *par, uint8_t plen, int timeout_ms)
{
    uint8_t b[260];
    long dl = ms() + timeout_ms;
    b[0] = 1; b[1] = op & 0xff; b[2] = op >> 8; b[3] = plen;
    if (plen) memcpy(b + 4, par, plen);
    if (write(fd, b, 4u + plen) != 4 + plen) return -1;
    while (ms() < dl) {
        int n = read_packet(fd, b, sizeof b, (int)(dl - ms()));
        if (n == -2) { ioctl(fd, TCFLSH, TCIFLUSH); continue; }
        if (n < 0) return -1;
        if (b[0] == 4 && b[1] == 0x0e && n >= 7 && (b[4] | b[5] << 8) == op) return b[6];   /* command complete */
        if (b[0] == 4 && b[1] == 0x0f && n >= 7 && (b[5] | b[6] << 8) == op && b[3]) return b[3];   /* failed status */
    }
    return -1;
}

static int load_bdaddr(uint8_t a[6])
{
    char p[300];
    FILE *f;
    unsigned v[6];
    snprintf(p, sizeof p, "%s/state/bt_addr", data_dir);
    if ((f = fopen(p, "r"))) {
        int ok = fscanf(f, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6;
        fclose(f);
        if (ok) { for (int i = 0; i < 6; ++i) a[i] = (uint8_t)v[i]; return 0; }
    }
    /* first boot: a random, locally administered unicast address, kept forever on the data volume */
    { int r = open("/dev/urandom", O_RDONLY | O_CLOEXEC); if (r < 0 || read(r, a, 6) != 6) { if (r >= 0) close(r); return -1; } close(r); }
    a[0] = (uint8_t)((a[0] & 0xfc) | 0x02);
    snprintf(p, sizeof p, "%s/state", data_dir); mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/state/bt_addr", data_dir);
    if ((f = fopen(p, "w"))) { fprintf(f, "%02X:%02X:%02X:%02X:%02X:%02X\n", a[0], a[1], a[2], a[3], a[4], a[5]); fclose(f); }
    return 0;
}

/* variant 0: firmware at 115200 with RTS/CTS (LineageOS libbt order); 1: firmware at 3 Mbaud
   (brcm_patchram_plus --use_baudrate_for_download, the NVIDIA Jetson way for this chip); 2: no flow control */
static int variant;
static void log_lines(int fd, const char *when)
{
    int m = 0;
    if (!ioctl(fd, TIOCMGET, &m)) say("linhas da serial %s: CTS=%d RTS=%d DSR=%d CD=%d", when, !!(m & TIOCM_CTS), !!(m & TIOCM_RTS), !!(m & TIOCM_DSR), !!(m & TIOCM_CD));
}
static int bring_up(int fd)
{
    uint8_t b[260];
    int hcd, st;
    static int told;
    if (!told++) say("linha de despertar BT (/proc/bluetooth/sleep/btwake): %s", access("/proc/bluetooth/sleep/btwake", W_OK) ? "ausente" : "presente");
    set_baud(fd, 115200);
    ioctl(fd, TCFLSH, TCIOFLUSH);
    if ((st = hci_cmd(fd, 0x0c03, 0, 0, 2000)) != 0) { say("reset @115200 falhou (%d)", st); return -1; }
    say("tentativa com variante %d (%s)", variant, variant == 1 ? "firmware a 3 Mbaud" : variant == 2 ? "sem controle de fluxo" : "firmware a 115200");
    if (variant == 1) {
        uint8_t p[6] = { 0, 0, 0xC0, 0xC6, 0x2D, 0x00 };
        if (hci_cmd(fd, 0xfc18, p, 6, 1000) == 0) { msleep(10); set_baud(fd, 3000000); say("download a 3 Mbaud"); }
    }
    /* patchram */
    if ((hcd = open(getenv("SGO_BT_HCD") ? getenv("SGO_BT_HCD") : HCD, O_RDONLY | O_CLOEXEC)) < 0) { say("sem %s: %s", HCD, strerror(errno)); return -1; }
    if (hci_cmd(fd, 0xfc2e, 0, 0, 2000) != 0) { say("download minidriver recusado"); close(hcd); return -1; }
    msleep(50);
    {
        int n = 0;
        for (;;) {
            uint8_t h[3];
            ssize_t r = read(hcd, h, 3);
            if (r == 0) break;
            if (r != 3 || read(hcd, b, h[2]) != h[2]) { say("arquivo .hcd truncado"); close(hcd); return -1; }
            if (hci_cmd(fd, (uint16_t)(h[0] | h[1] << 8), b, h[2], 2000) != 0) { say("patch: comando %d recusado", n); close(hcd); return -1; }
            ++n;
        }
        close(hcd);
        say("firmware BCM4356A3.hcd enviado (%d blocos)", n);
    }
    log_lines(fd, "após o firmware");
    /* "Launch RAM" (last .hcd record) reboots the controller with the patch. It normally comes back at 115200, but
       the patch configuration may set another default speed and the restart can take a while: log whatever it
       sends, then probe the usual speeds a few times (test 1 on hardware: a single reset at 115200 got no answer) */
    {
        uint8_t raw[64];
        int got = 0;
        long dl = ms() + 400;
        while (ms() < dl && got < (int)sizeof raw) {
            struct pollfd p = { fd, POLLIN, 0 };
            if (poll(&p, 1, (int)(dl - ms())) <= 0) break;
            ssize_t r = read(fd, raw + got, sizeof raw - (size_t)got);
            if (r > 0) got += (int)r;
        }
        if (got) {
            char hx[200]; int k = 0;
            for (int i = 0; i < got && k < (int)sizeof hx - 4; ++i) k += snprintf(hx + k, sizeof hx - (size_t)k, "%02x ", raw[i]);
            say("após o patch o controlador enviou %d bytes: %s", got, hx);
        }
    }
    {
        static const int speeds[] = { 115200, 3000000, 921600, 2000000, 1500000, 460800 };
        int up = 0;
        for (int round = 0; round < 6 && !up; ++round) {
            int wake = round < 3 ? 1 : 0;              /* wake line polarity is not documented: try both */
            btwake(wake);
            for (unsigned s = 0; s < sizeof speeds / sizeof speeds[0] && !up; ++s) {
                set_baud(fd, speeds[s]); msleep(20); ioctl(fd, TCFLSH, TCIOFLUSH);
                if (hci_cmd(fd, 0x0c03, 0, 0, 700) == 0) { up = 1; say("controlador respondeu após o patch a %d baud (tentativa %d, btwake=%d)", speeds[s], round + 1, wake); }
            }
            if (!up) msleep(300);
        }
        if (up) { FILE *f = fopen("/run/sgo/bt-wake-ok", "w"); if (f) fclose(f); }
        if (!up) { say("reset após o patch falhou (nenhuma velocidade respondeu)"); return -1; }
    }
    {   uint8_t p[6] = { 0, 0, 0xC0, 0xC6, 0x2D, 0x00 };     /* 3000000 baud, little endian */
        if (hci_cmd(fd, 0xfc18, p, 6, 1000) == 0) { msleep(10); set_baud(fd, 3000000); say("UART em 3 Mbaud"); }
        else say("UART fica em 115200"); }
    {   uint8_t a[6], p[6];
        if (!load_bdaddr(a)) { for (int i = 0; i < 6; ++i) p[i] = a[5 - i]; if (hci_cmd(fd, 0xfc01, p, 6, 1000) == 0) say("endereço %02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]); } }
    {   uint8_t p[12] = { 0 };                       /* sleep mode off: the controller stays awake (no wake GPIO juggling) */
        hci_cmd(fd, 0xfc27, p, 12, 1000); }
    return 0;
}

/* tty <-> vhci until Android takes over, the controller dies, or vhci closes */
static int bridge(int tty)
{
    uint8_t b[1100];
    int vh = open("/dev/vhci", O_RDWR | O_CLOEXEC), n;
    long last_check = 0;
    if (vh < 0) { say("/dev/vhci: %s (hci_vhci.ko carregado?)", strerror(errno)); return -1; }
    b[0] = 0xff; b[1] = 0x00;                    /* create a BR/EDR primary controller */
    if (write(vh, b, 2) != 2) { say("vhci: criação falhou"); close(vh); return -1; }
    if ((n = (int)read(vh, b, sizeof b)) >= 4 && b[0] == 0xff) say("hci%d criado (ponte H4 <-> vhci)", b[2] | b[3] << 8);
    { FILE *f = fopen("/run/sgo/status", "a"); if (f) { fputs("bluetooth=ok\n", f); fclose(f); } }
    for (;;) {
        struct pollfd p[2] = { { tty, POLLIN, 0 }, { vh, POLLIN, 0 } };
        if (ms() - last_check > 1000) { last_check = ms(); if (!access("/run/sgo/android-active", F_OK)) { say("Android assumiu o Bluetooth"); break; } if (!access("/run/sgo/bt-off", F_OK)) { say("Bluetooth desligado pelo usuário"); break; } }
        if (poll(p, 2, 1000) < 0 && errno != EINTR) break;
        if (p[1].revents & (POLLERR | POLLHUP)) break;
        if (p[1].revents & POLLIN) {             /* host -> controller: vhci gives one packet per read, already H4 */
            n = (int)read(vh, b, sizeof b);
            if (n <= 0) break;
            if (b[0] >= 1 && b[0] <= 3 && write(tty, b, (size_t)n) != n) { say("UART: escrita falhou"); break; }
        }
        if (p[0].revents & POLLIN) {             /* controller -> host: reassemble H4 packets */
            n = read_packet(tty, b, sizeof b, 500);
            if (n == -2) { ioctl(tty, TCFLSH, TCIFLUSH); continue; }
            if (n < 0) { say("UART: pacote incompleto"); continue; }
            if (write(vh, b, (size_t)n) != n) { say("vhci: escrita falhou"); break; }
        }
    }
    close(vh);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1) data_dir = argv[1];
    signal(SIGPIPE, SIG_IGN);
    prctl(PR_SET_NAME, "sgo-bthci");
    lg = fopen(getenv("SGO_BT_LOG") ? getenv("SGO_BT_LOG") : "/run/sgo/bthci.log", "a");
    for (int fails = 0;;) {
        int tty;
        while (!access("/run/sgo/android-active", F_OK)) sleep(1);
        if (!access("/run/sgo/bt-off", F_OK)) { rfkill(0); sleep(1); continue; }     /* switched off by the user */
        rfkill(0); msleep(100); rfkill(1); btwake(1); msleep(300);
        if ((tty = open(getenv("SGO_BT_TTY") ? getenv("SGO_BT_TTY") : TTY, O_RDWR | O_NOCTTY | O_CLOEXEC)) < 0) { say("%s: %s", TTY, strerror(errno)); sleep(5); continue; }
        variant = fails % 3; flowctl = variant != 2;
        if (bring_up(tty) == 0) { fails = 0; if (bridge(tty) < 0) { close(tty); rfkill(0); sleep(30); continue; } }
        else if (++fails >= 3) { say("controlador não respondeu 3 vezes; nova tentativa em 60 s"); close(tty); rfkill(0); sleep(60); fails = 0; continue; }
        close(tty);
        rfkill(0);
        sleep(1);
    }
}
