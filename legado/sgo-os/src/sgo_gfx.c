#include "sgo_gfx.h"
#include <fcntl.h>
#include <math.h>
#include <stddef.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

uint32_t *g_px;
static int fb_fd = -1, tty_fd = -1, rot, pw, ph, bpp, stride, dump, pages = 1, back;
static uint8_t *fb_mem;
static size_t fb_len;
static struct fb_var_screeninfo var;
static char info[160];

/* current render target: the screen surface or an off-screen buffer (cached artwork) */
static uint32_t *tg;
static int TW = LW, TH = LH;
void g_target(uint32_t *buf, int w, int h) { if (buf) { tg = buf; TW = w; TH = h; } else { tg = g_px; TW = LW; TH = LH; } }
uint32_t *g_target_buf(void) { return tg; }

int gfx_rotation(void) { return rot; }
const char *gfx_info(void) { return info; }
int gfx_phys_w(void) { return pw; }
int gfx_phys_h(void) { return ph; }

int gfx_open(int rotate)
{
    const char *geom = getenv("SGO_FB_GEOM");   /* test backend: "720x1280" */
    if (!g_px) g_px = calloc((size_t)LW * LH, 4);
    if (!g_px) return -1;
    if (!tg) g_target(0, 0, 0);
    if (geom) {
        if (sscanf(geom, "%dx%d", &pw, &ph) != 2 || pw < 64 || ph < 64 || pw > 4096 || ph > 4096) return -1;
        dump = 1; bpp = 32; stride = pw * 4; fb_len = (size_t)stride * ph;
        fb_mem = calloc(1, fb_len);
        if (!fb_mem) return -1;
    } else {
        struct fb_fix_screeninfo fix;
        const char *dev = getenv("SGO_FB_DEV");
        fb_fd = open(dev ? dev : "/dev/fb0", O_RDWR | O_CLOEXEC);
        if (fb_fd < 0) return -1;
        if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &var) || ioctl(fb_fd, FBIOGET_FSCREENINFO, &fix)) { close(fb_fd); fb_fd = -1; return -1; }
        pw = (int)var.xres; ph = (int)var.yres; bpp = (int)var.bits_per_pixel; stride = (int)fix.line_length;
        if ((bpp != 32 && bpp != 16) || pw < 64 || ph < 64) { close(fb_fd); fb_fd = -1; return -1; }
        /* double buffering: ask for two screens of virtual height, flip with FBIOPAN_DISPLAY on vsync */
        if (var.yres_virtual < var.yres * 2) {
            struct fb_var_screeninfo v2 = var;
            v2.yres_virtual = var.yres * 2;
            if (!ioctl(fb_fd, FBIOPUT_VSCREENINFO, &v2)) { ioctl(fb_fd, FBIOGET_VSCREENINFO, &var); ioctl(fb_fd, FBIOGET_FSCREENINFO, &fix); stride = (int)fix.line_length; }
        }
        pages = var.yres_virtual >= var.yres * 2 ? 2 : 1;
        fb_len = (size_t)stride * var.yres_virtual;
        if (fb_len < (size_t)stride * ph) fb_len = (size_t)stride * ph;
        if (fix.smem_len && fb_len > fix.smem_len) { fb_len = fix.smem_len; if (fb_len < (size_t)stride * ph * 2) pages = 1; }
        fb_mem = mmap(0, fb_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
        if (fb_mem == MAP_FAILED) { fb_mem = 0; close(fb_fd); fb_fd = -1; return -1; }
        ioctl(fb_fd, FBIOBLANK, FB_BLANK_UNBLANK);
        tty_fd = open("/dev/tty0", O_RDWR | O_CLOEXEC);
        if (tty_fd >= 0) ioctl(tty_fd, KDSETMODE, KD_GRAPHICS);   /* stop fbcon from drawing over us */
    }
    rot = rotate >= 0 && rotate <= 3 ? rotate : (pw < ph ? 3 : 0);
    snprintf(info, sizeof info, "%s %dx%d %dbpp rot=%d%s", dump ? "teste" : "fbdev", pw, ph, bpp, rot, pages == 2 ? " buffer duplo" : "");
    return 0;
}

void gfx_close(void)
{
    if (tty_fd >= 0) { ioctl(tty_fd, KDSETMODE, KD_TEXT); close(tty_fd); tty_fd = -1; }
    if (dump) { free(fb_mem); }
    else if (fb_mem) munmap(fb_mem, fb_len);
    fb_mem = 0;
    if (fb_fd >= 0) { close(fb_fd); fb_fd = -1; }
}

/* Map a physical pixel back to the logical surface (scaled if sizes differ). */
static inline uint32_t sample(int fx, int fy)
{
    int lw = (rot & 1) ? ph : pw, lh = (rot & 1) ? pw : ph, x, y;
    switch (rot) {
    case 1:  x = fy;          y = lh - 1 - fx; break;   /* clockwise */
    case 2:  x = lw - 1 - fx; y = lh - 1 - fy; break;
    case 3:  x = lw - 1 - fy; y = fx;          break;   /* counter-clockwise (fbcon rotate:3) */
    default: x = fx;          y = fy;          break;
    }
    if (lw != LW) x = x * LW / lw;
    if (lh != LH) y = y * LH / lh;
    return g_px[y * LW + x];
}

/* Fast path for the Switch panel (physical portrait, logical landscape): tiled transpose in 64x16 blocks
 * (each block reads 16 source rows of 64 px = cache friendly on the A57 and writes 64 destination rows of 16 px). */
static void present_rot13(uint8_t *dst)
{
    const int BX = 16, BY = 64;
    for (int by = 0; by < ph; by += BY)
        for (int bx = 0; bx < pw; bx += BX) {
            int ey = by + BY < ph ? by + BY : ph, ex = bx + BX < pw ? bx + BX : pw;
            for (int fy = by; fy < ey; ++fy) {
                uint32_t *row = (uint32_t *)(dst + (size_t)fy * stride);
                if (rot == 3) { const uint32_t *col = g_px + (LW - 1 - fy); for (int fx = bx; fx < ex; ++fx) row[fx] = col[(size_t)fx * LW]; }
                else { const uint32_t *col = g_px + fy + (size_t)(LH - 1) * LW; for (int fx = bx; fx < ex; ++fx) row[fx] = col[-(ptrdiff_t)fx * LW]; }
            }
        }
}

void gfx_present(void)
{
    uint8_t *dst;
    if (!fb_mem) return;
    dst = fb_mem + (pages == 2 ? (size_t)back * stride * ph : 0);
    if (rot == 0 && pw == LW && ph == LH && bpp == 32) {
        for (int y = 0; y < LH; ++y) memcpy(dst + (size_t)y * stride, g_px + y * LW, LW * 4);
    } else if (bpp == 32 && (rot == 1 || rot == 3) && pw == LH && ph == LW) {
        present_rot13(dst);
    } else if (bpp == 32) {
        for (int y = 0; y < ph; ++y) {
            uint32_t *row = (uint32_t *)(dst + (size_t)y * stride);
            for (int x = 0; x < pw; ++x) row[x] = sample(x, y);
        }
    } else {
        for (int y = 0; y < ph; ++y) {
            uint16_t *row = (uint16_t *)(dst + (size_t)y * stride);
            for (int x = 0; x < pw; ++x) { uint32_t c = sample(x, y); row[x] = (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x1F)); }
        }
    }
    if (fb_fd >= 0) {
        unsigned zero = 0;
        if (pages == 2) {   /* flip on the vertical blank: tear-free, one frame of latency at most */
            var.xoffset = 0; var.yoffset = (unsigned)(back * ph);
            ioctl(fb_fd, FBIO_WAITFORVSYNC, &zero);
            ioctl(fb_fd, FBIOPAN_DISPLAY, &var);
            back ^= 1;
        } else ioctl(fb_fd, FBIO_WAITFORVSYNC, &zero);
    }
}

/* Screen power for suspend: 1 = on, 0 = off (panel and backlight). */
void gfx_power(int on)
{
    if (fb_fd >= 0) ioctl(fb_fd, FBIOBLANK, on ? FB_BLANK_UNBLANK : FB_BLANK_POWERDOWN);
}

static int write_ppm(const char *path, const uint32_t *px, int w, int h, int st)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) { uint32_t c = *(const uint32_t *)((const uint8_t *)px + (size_t)y * st + x * 4); fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); }
    return fclose(f);
}
int gfx_shot(const char *path) { return write_ppm(path, g_px, LW, LH, LW * 4); }
int gfx_shot_phys(const char *path) { return fb_mem && bpp == 32 ? write_ppm(path, (uint32_t *)fb_mem, pw, ph, stride) : -1; }

void g_clear(uint32_t c) { for (int i = 0; i < TW * TH; ++i) tg[i] = c; }

void g_fill(int x, int y, int w, int h, uint32_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > TW) w = TW - x;
    if (y + h > TH) h = TH - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; ++j) { uint32_t *p = tg + (y + j) * TW + x; for (int i = 0; i < w; ++i) p[i] = c; }
}

static inline uint32_t mix(uint32_t d, uint32_t s, int a)
{
    uint32_t rb = ((s & 0xFF00FF) * a + (d & 0xFF00FF) * (255 - a)) >> 8, g = ((s & 0xFF00) * a + (d & 0xFF00) * (255 - a)) >> 8;
    return 0xFF000000u | (rb & 0xFF00FF) | (g & 0xFF00);
}
uint32_t g_mix(uint32_t a, uint32_t b, int t) { return mix(a, b, t < 0 ? 0 : t > 255 ? 255 : t); }
static inline void plot(int x, int y, uint32_t c, int a)
{
    if ((unsigned)x >= (unsigned)TW || (unsigned)y >= (unsigned)TH || a <= 0) return;
    uint32_t *d = tg + y * TW + x;
    *d = a >= 255 ? (c | 0xFF000000u) : mix(*d, c, a);
}

void g_blend(int x, int y, int w, int h, uint32_t c, int alpha)
{
    if (alpha <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > TW) w = TW - x;
    if (y + h > TH) h = TH - y;
    if (alpha >= 255) { g_fill(x, y, w, h, c); return; }
    for (int j = 0; j < h; ++j) { uint32_t *p = tg + (y + j) * TW + x; for (int i = 0; i < w; ++i) p[i] = mix(p[i], c, alpha); }
}

/* ---- anti-aliased shapes: coverage from the signed distance to the edge (1 px soft edge) ---- */
static inline int cov(float d) { return d >= 0.5f ? 0 : d <= -0.5f ? 255 : (int)((0.5f - d) * 255.0f); }

void g_rrect_aa(int x, int y, int w, int h, int r, uint32_t c, int alpha)
{
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    if (r < 1) { g_blend(x, y, w, h, c, alpha); return; }
    /* middle band without corners: plain spans */
    g_blend(x, y + r, w, h - 2 * r, c, alpha);
    for (int j = 0; j < r; ++j) {
        float cy = r - 0.5f - j;                        /* distance from the corner centre, vertically */
        for (int pass = 0; pass < 2; ++pass) {
            int yy = pass ? y + h - 1 - j : y + j;
            if (yy < 0 || yy >= TH) continue;
            /* corner pixels (AA), then the straight span between the corners */
            for (int i = 0; i < r; ++i) {
                float cx = r - 0.5f - i, d = sqrtf(cx * cx + cy * cy) - r;
                int a = cov(d) * alpha / 255;
                if (a) { plot(x + i, yy, c, a); plot(x + w - 1 - i, yy, c, a); }
            }
            if (alpha >= 255) g_fill(x + r, yy, w - 2 * r, 1, c); else g_blend(x + r, yy, w - 2 * r, 1, c, alpha);
        }
    }
}
void g_rrect_border_aa(int x, int y, int w, int h, int r, int t, uint32_t c, int alpha)
{
    /* ring between two rounded rectangles; drawn per pixel only near the edge band */
    if (w <= 0 || h <= 0) return;
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    for (int j = 0; j < h; ++j) {
        int yy = y + j;
        if (yy < 0 || yy >= TH) continue;
        int near_tb = j < r || j >= h - r || j < t + 1 || j >= h - t - 1;
        for (int i = 0; i < w; ++i) {
            if (!near_tb && i > t + 1 && i < w - t - 2) { i = w - t - 3; continue; }
            float px = i + 0.5f, py = j + 0.5f;
            float qx = px < r ? r - px : px > w - r ? px - (w - r) : 0, qy = py < r ? r - py : py > h - r ? py - (h - r) : 0;
            float dout = (qx > 0 || qy > 0) ? sqrtf(qx * qx + qy * qy) - r : -fminf(fminf(px, w - px), fminf(py, h - py));
            float din = dout + t;
            int a = cov(dout) - cov(din);
            if (a > 0) plot(x + i, yy, c, a * alpha / 255);
        }
    }
}

void g_circle_aa(float cx, float cy, float r, uint32_t c, int alpha)
{
    int x0 = (int)(cx - r - 1), x1 = (int)(cx + r + 1), y0 = (int)(cy - r - 1), y1 = (int)(cy + r + 1);
    for (int y = y0; y <= y1; ++y) {
        if (y < 0 || y >= TH) continue;
        float dy = y + 0.5f - cy;
        for (int x = x0; x <= x1; ++x) {
            float dx = x + 0.5f - cx, d = sqrtf(dx * dx + dy * dy) - r;
            if (d < 0.5f) plot(x, y, c, cov(d) * alpha / 255);
        }
    }
}

/* arc of a ring: angles in degrees, 0 = top, clockwise; round caps */
void g_ring_aa(float cx, float cy, float r, float t, float a0, float a1, uint32_t c, int alpha)
{
    int x0 = (int)(cx - r - 1), x1 = (int)(cx + r + 1), y0 = (int)(cy - r - 1), y1 = (int)(cy + r + 1);
    float full = a1 - a0 >= 360.0f, rm = r - t / 2;
    while (a1 < a0) a1 += 360;
    for (int y = y0; y <= y1; ++y) {
        if (y < 0 || y >= TH) continue;
        float dy = y + 0.5f - cy;
        for (int x = x0; x <= x1; ++x) {
            float dx = x + 0.5f - cx, dist = sqrtf(dx * dx + dy * dy);
            float d = fabsf(dist - rm) - t / 2;
            if (d >= 0.5f) continue;
            if (!full) {
                float ang = atan2f(dx, -dy) * 57.29578f;
                if (ang < 0) ang += 360;
                while (ang < a0) ang += 360;
                if (ang > a1) {        /* outside the sweep: round caps at both ends */
                    float e0 = (a0) / 57.29578f, e1 = (a1) / 57.29578f;
                    float c0x = cx + rm * sinf(e0), c0y = cy - rm * cosf(e0), c1x = cx + rm * sinf(e1), c1y = cy - rm * cosf(e1);
                    float d0 = sqrtf((x + 0.5f - c0x) * (x + 0.5f - c0x) + (y + 0.5f - c0y) * (y + 0.5f - c0y)) - t / 2;
                    float d1 = sqrtf((x + 0.5f - c1x) * (x + 0.5f - c1x) + (y + 0.5f - c1y) * (y + 0.5f - c1y)) - t / 2;
                    d = fminf(d0, d1);
                    if (d >= 0.5f) continue;
                }
            }
            plot(x, y, c, cov(d) * alpha / 255);
        }
    }
}

/* thick line with round caps (icons use these for an even stroke) */
void g_line_aa(float x0, float y0, float x1, float y1, float w, uint32_t c, int alpha)
{
    float r = w / 2, vx = x1 - x0, vy = y1 - y0, l2 = vx * vx + vy * vy;
    int bx0 = (int)(fminf(x0, x1) - r - 1), bx1 = (int)(fmaxf(x0, x1) + r + 1), by0 = (int)(fminf(y0, y1) - r - 1), by1 = (int)(fmaxf(y0, y1) + r + 1);
    for (int y = by0; y <= by1; ++y) {
        if (y < 0 || y >= TH) continue;
        for (int x = bx0; x <= bx1; ++x) {
            float px = x + 0.5f - x0, py = y + 0.5f - y0, tt = l2 > 0 ? (px * vx + py * vy) / l2 : 0;
            if (tt < 0) tt = 0; else if (tt > 1) tt = 1;
            float dx = px - tt * vx, dy = py - tt * vy, d = sqrtf(dx * dx + dy * dy) - r;
            if (d < 0.5f) plot(x, y, c, cov(d) * alpha / 255);
        }
    }
}

/* copies an off-screen image; mask (same size, 0..255) clips it, alpha fades it */
void g_blit(const uint32_t *src, int sw, int sh, int x, int y, const uint8_t *mask, int alpha)
{
    for (int j = 0; j < sh; ++j) {
        int yy = y + j;
        if (yy < 0 || yy >= TH) continue;
        const uint32_t *s = src + j * sw;
        const uint8_t *m = mask ? mask + j * sw : 0;
        uint32_t *d = tg + yy * TW;
        for (int i = 0; i < sw; ++i) {
            int xx = x + i, a = m ? m[i] : 255;
            if ((unsigned)xx >= (unsigned)TW || !a) continue;
            a = a * alpha / 255;
            d[xx] = a >= 255 ? s[i] : mix(d[xx], s[i], a);
        }
    }
}
/* scaled blit (bilinear-free nearest, for short focus zoom animations) */
void g_blit_scaled(const uint32_t *src, int sw, int sh, int x, int y, int dw, int dh, const uint8_t *mask, int alpha)
{
    if (dw <= 0 || dh <= 0) return;
    for (int j = 0; j < dh; ++j) {
        int yy = y + j, sy = j * sh / dh;
        if (yy < 0 || yy >= TH) continue;
        uint32_t *d = tg + yy * TW;
        for (int i = 0; i < dw; ++i) {
            int xx = x + i, sx = i * sw / dw, a = mask ? mask[sy * sw + sx] : 255;
            if ((unsigned)xx >= (unsigned)TW || !a) continue;
            a = a * alpha / 255;
            d[xx] = a >= 255 ? src[sy * sw + sx] : mix(d[xx], src[sy * sw + sx], a);
        }
    }
}

static int isqrt(int v) { int x = 0, b = 1 << 15; while (b) { int t = x | b; if (t * t <= v) x = t; b >>= 1; } return x; }
static int inset(int r, int j)   /* horizontal inset of a rounded corner at row j (0..r-1) */
{
    int dy = r - j;
    return r - isqrt(r * r - dy * dy);
}

/* ---- console-look primitives ---- */
void g_vgrad(int x, int y, int w, int h, uint32_t top, uint32_t bottom)
{
    for (int j = 0; j < h; ++j) g_fill(x, y + j, w, 1, mix(top, bottom, h > 1 ? j * 255 / (h - 1) : 0));
}
void g_hgrad(int x, int y, int w, int h, uint32_t left, uint32_t right)
{
    for (int i = 0; i < w; ++i) g_fill(x + i, y, 1, h, mix(left, right, w > 1 ? i * 255 / (w - 1) : 0));
}

/* rounded rectangle filled with a vertical gradient */
void g_rrect_vgrad(int x, int y, int w, int h, int r, uint32_t top, uint32_t bottom)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    for (int j = 0; j < h; ++j) {
        int in = j < r ? inset(r, j) : (j >= h - r ? inset(r, h - 1 - j) : 0);
        g_fill(x + in, y + j, w - 2 * in, 1, mix(top, bottom, h > 1 ? j * 255 / (h - 1) : 0));
    }
}

void g_rrect_a(int x, int y, int w, int h, int r, uint32_t c, int alpha) { g_rrect_aa(x, y, w, h, r, c, alpha); }

/* soft drop shadow / glow: concentric translucent rounded rects */
void g_glow(int x, int y, int w, int h, int r, uint32_t c, int spread, int alpha)
{
    for (int s = spread; s > 0; s -= 2) g_rrect_aa(x - s, y - s, w + 2 * s, h + 2 * s, r + s, c, alpha * (spread - s + 2) / (spread * 3));
}

/* arc ring from angle a0 to a1 (degrees, 0 = top, clockwise), thickness t */
void g_arc(int cx, int cy, int r, int t, int a0, int a1, uint32_t c) { g_ring_aa((float)cx, (float)cy, (float)r, (float)t, (float)a0, (float)a1, c, 255); }

void g_rrect(int x, int y, int w, int h, int r, uint32_t c) { g_rrect_aa(x, y, w, h, r, c, 255); }

void g_rframe(int x, int y, int w, int h, int r, int t, uint32_t c, uint32_t inner)
{
    g_rrect(x, y, w, h, r, c);
    g_rrect(x + t, y + t, w - 2 * t, h - 2 * t, r > t ? r - t : 0, inner);
}

void g_circle(int cx, int cy, int r, uint32_t c) { g_circle_aa(cx + 0.5f, cy + 0.5f, (float)r + 0.5f, c, 255); }

static unsigned next_cp(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    unsigned c = *p++;
    if (c >= 0xC0 && c < 0xE0 && (*p & 0xC0) == 0x80) c = ((c & 31) << 6) | (*p++ & 63);
    else if (c >= 0xE0) { while ((*p & 0xC0) == 0x80) ++p; c = '?'; }
    *s = (const char *)p;
    return (c < 32 || c > 255) ? '?' : c;
}

int g_textw(const Font *f, const char *s)
{
    int w = 0;
    while (*s) w += f->g[next_cp(&s) - 32].adv;
    return w;
}

int g_text_a(const Font *f, int x, int y, const char *s, uint32_t c, int alpha)
{
    int x0 = x;
    if (alpha <= 0) return g_textw(f, s);
    while (*s) {
        const Glyph *g = &f->g[next_cp(&s) - 32];
        const uint8_t *a = f->data + (g->off_lo | ((uint32_t)g->off_hi << 16));
        for (int j = 0; j < g->h; ++j) {
            int py = y + f->ascent - g->by + j;
            if (py < 0 || py >= TH) continue;
            uint32_t *row = tg + py * TW;
            for (int i = 0; i < g->w; ++i) {
                int px = x + g->bx + i, al = a[j * g->w + i];
                if (!al || px < 0 || px >= TW) continue;
                if (alpha < 255) al = al * alpha / 255;
                row[px] = al == 255 ? (c | 0xFF000000u) : mix(row[px], c, al);
            }
        }
        x += g->adv;
    }
    return x - x0;
}
int g_text(const Font *f, int x, int y, const char *s, uint32_t c) { return g_text_a(f, x, y, s, c, 255); }

void g_text_fit(const Font *f, int x, int y, int maxw, const char *s, uint32_t c) { g_text_fit_a(f, x, y, maxw, s, c, 255); }
void g_text_fit_a(const Font *f, int x, int y, int maxw, const char *s, uint32_t c, int alpha)
{
    char buf[256];
    size_t n = strlen(s);
    if (n >= sizeof buf) n = sizeof buf - 1;
    memcpy(buf, s, n); buf[n] = 0;
    if (g_textw(f, buf) > maxw) {
        while (n > 1) {
            do --n; while (n > 0 && ((unsigned char)buf[n] & 0xC0) == 0x80);
            buf[n] = 0;
            while (n > 0 && buf[n - 1] == ' ') buf[--n] = 0;
            char t[260]; snprintf(t, sizeof t, "%s...", buf);
            if (g_textw(f, t) <= maxw) { g_text_a(f, x, y, t, c, alpha); return; }
        }
    }
    g_text_a(f, x, y, buf, c, alpha);
}

void g_text_center(const Font *f, int x, int y, int w, const char *s, uint32_t c) { g_text(f, x + (w - g_textw(f, s)) / 2, y, s, c); }
void g_text_center_a(const Font *f, int x, int y, int w, const char *s, uint32_t c, int alpha) { g_text_a(f, x + (w - g_textw(f, s)) / 2, y, s, c, alpha); }
