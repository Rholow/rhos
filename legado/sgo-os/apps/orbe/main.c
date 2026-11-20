/* Orbe: original SGO arcade game. Guide the orb, collect sparks, avoid shards.
 * Runs on the SGO software surface; controls: d-pad/stick or touch, B to leave. */
#include "../../src/sgo_gfx.h"
#include "../../src/sgo_input.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAXS 24
typedef struct { float x, y, vx, vy; int r; } Shard;

static unsigned rng = 0x5607u;
static unsigned rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static float frand(float a, float b) { return a + (b - a) * (float)(rnd() % 10000) / 10000.0f; }

static float px, py, sx, sy;
static Shard sh[MAXS];
static int nsh, score, best, lives, over, inv, frame;

static void spark(void) { sx = frand(80, LW - 80); sy = frand(140, LH - 80); }
static void add_shard(void)
{
    Shard *s;
    if (nsh >= MAXS) return;
    s = &sh[nsh++];
    do { s->x = frand(60, LW - 60); s->y = frand(140, LH - 60); } while ((s->x - px) * (s->x - px) + (s->y - py) * (s->y - py) < 260 * 260);
    s->vx = frand(1.6f, 3.4f) * (rnd() & 1 ? 1 : -1); s->vy = frand(1.6f, 3.4f) * (rnd() & 1 ? 1 : -1); s->r = 12 + (int)(rnd() % 10);
}
static void reset(void) { px = LW / 2; py = LH / 2 + 40; nsh = 0; score = 0; lives = 3; over = 0; inv = 60; spark(); for (int i = 0; i < 3; ++i) add_shard(); }

static void load_best(char *path, size_t n)
{
    const char *d = getenv("SGO_APP_DATA");
    FILE *f;
    snprintf(path, n, "%s/recorde", d ? d : "/tmp");
    if ((f = fopen(path, "r"))) { if (fscanf(f, "%d", &best) != 1) best = 0; fclose(f); }
}

int main(void)
{
    const char *r = getenv("SGO_ROTATE"), *shots = getenv("SGO_SHOT_DIR");
    char bestp[400], b[96];
    struct timespec tick = { 0, 16000000 };
    if (gfx_open(r ? atoi(r) : -1)) return 3;
    input_open();
    if (getenv("SGO_TOUCH_ROT")) input_set_touch_rot(atoi(getenv("SGO_TOUCH_ROT")));
    load_best(bestp, sizeof bestp);
    reset();
    for (;;) {
        InEvent e;
        unsigned h;
        int tx, ty;
        float dx = 0, dy = 0;
        while (input_poll(&e, 0)) {
            if (e.type == IN_QUIT || e.type == IN_B || e.type == IN_HOME) goto done;
            if (e.type == IN_SHOT) { char p[300]; snprintf(p, sizeof p, "%s/%s.ppm", shots ? shots : "/tmp", e.arg); gfx_shot(p); }
            if (over && (e.type == IN_A || e.type == IN_TOUCH || e.type == IN_START)) reset();
        }
        h = input_held();
        if (!over) {
            if (h & (1u << IN_LEFT)) dx -= 1;
            if (h & (1u << IN_RIGHT)) dx += 1;
            if (h & (1u << IN_UP)) dy -= 1;
            if (h & (1u << IN_DOWN)) dy += 1;
            if (input_touch(&tx, &ty)) { dx = (float)tx - px; dy = (float)ty - py; float m = dx * dx + dy * dy; if (m > 36) { float k = 1.0f; while (k * k < m) k *= 1.2f; dx /= k; dy /= k; } else dx = dy = 0; }
            px += dx * 6.5f; py += dy * 6.5f;
            if (px < 22) px = 22;
            if (px > LW - 22) px = LW - 22;
            if (py < 122) py = 122;
            if (py > LH - 22) py = LH - 22;
            if ((px - sx) * (px - sx) + (py - sy) * (py - sy) < 34 * 34) { ++score; spark(); if (score % 3 == 0) add_shard(); }
            if (inv > 0) --inv;
            for (int i = 0; i < nsh; ++i) {
                Shard *s = &sh[i];
                s->x += s->vx; s->y += s->vy;
                if (s->x < s->r || s->x > LW - s->r) s->vx = -s->vx;
                if (s->y < 100 + s->r || s->y > LH - s->r) s->vy = -s->vy;
                if (!inv && (s->x - px) * (s->x - px) + (s->y - py) * (s->y - py) < (float)((s->r + 16) * (s->r + 16))) {
                    inv = 90;
                    if (--lives <= 0) { over = 1; if (score > best) { FILE *f = fopen(bestp, "w"); best = score; if (f) { fprintf(f, "%d\n", best); fclose(f); } } }
                }
            }
        }
        ++frame;
        g_clear(C_BG);
        g_fill(0, 0, LW, 100, C_PANEL); g_fill(0, 100, LW, 1, C_LINE);
        g_text(&font_l, 32, 30, "Orbe", C_TURQ);
        snprintf(b, sizeof b, "Pontos %d", score); g_text(&font_l, 300, 30, b, C_TEXT);
        snprintf(b, sizeof b, "Recorde %d", best); g_text(&font_m, 560, 38, b, C_DIM);
        for (int i = 0; i < 3; ++i) g_circle(LW - 60 - i * 44, 50, 14, i < lives ? C_TURQ : C_LINE);
        g_text(&font_s, 800, 42, "B  Sair", C_DIM);
        g_circle((int)sx, (int)sy, 10 + (frame / 6) % 4, C_OK); g_circle((int)sx, (int)sy, 5, C_TEXT);
        for (int i = 0; i < nsh; ++i) { g_circle((int)sh[i].x, (int)sh[i].y, sh[i].r, C_BAD); g_circle((int)sh[i].x, (int)sh[i].y, sh[i].r / 2, 0xFF7A1E1Eu); }
        if (!over && (!inv || (frame / 4) % 2)) { g_circle((int)px, (int)py, 20, C_TURQ); g_circle((int)px - 5, (int)py - 6, 7, C_TEXT); }
        if (over) {
            g_blend(0, 100, LW, LH - 100, 0xFF000000u, 150);
            g_text_center(&font_xl, 0, 250, LW, "Fim de jogo", C_TEXT);
            snprintf(b, sizeof b, "Você fez %d pontos. Recorde: %d", score, best); g_text_center(&font_m, 0, 340, LW, b, C_TURQ);
            g_text_center(&font_m, 0, 400, LW, "A  Jogar de novo      B  Sair", C_DIM);
        }
        gfx_present();
        nanosleep(&tick, 0);
    }
done:
    gfx_close(); input_close();
    return 0;
}
