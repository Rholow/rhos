/* Teste de Controles: shows exactly what the kernel reports for every button,
 * stick and touch. Useful to validate Joy-Con, touch panel and rotation on hardware. */
#include "../../src/sgo_gfx.h"
#include "../../src/sgo_input.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static char logv[8][64];
static int logn;

static void padw(int x, int y, int w, const char *label, int on)
{
    g_rframe(x, y, w, 52, 12, 2, on ? C_TURQ : C_LINE, on ? C_TURQ : C_PANEL);
    g_text_center(&font_s, x, y + 14, w, label, on ? 0xFF031413u : C_TEXT);
}
static void pad(int x, int y, const char *label, int on) { padw(x, y, 84, label, on); }

int main(void)
{
    const char *r = getenv("SGO_ROTATE"), *shots = getenv("SGO_SHOT_DIR");
    int b_frames = 0, total = 0;
    if (gfx_open(r ? atoi(r) : -1)) return 3;
    input_open();
    if (getenv("SGO_TOUCH_ROT")) input_set_touch_rot(atoi(getenv("SGO_TOUCH_ROT")));
    for (;;) {
        InEvent e;
        unsigned h;
        int tx, ty, t, y;
        char b[200];
        if (input_poll(&e, 33)) {
            if (e.type == IN_QUIT || e.type == IN_HOME) break;
            if (e.type == IN_SHOT) { char p[300]; snprintf(p, sizeof p, "%s/%s.ppm", shots ? shots : "/tmp", e.arg); gfx_shot(p); continue; }
            if (logn == 8) { memmove(logv, logv + 1, sizeof logv[0] * 7); --logn; }
            if (e.type == IN_TOUCH) snprintf(logv[logn++], sizeof logv[0], "#%d  TOQUE em %d, %d", ++total, e.x, e.y);
            else snprintf(logv[logn++], sizeof logv[0], "#%d  %s", ++total, input_name(e.type));
        }
        h = input_held();
        b_frames = (h & (1u << IN_B)) ? b_frames + 1 : 0;
        if (b_frames > 45) break;
        g_clear(C_BG);
        g_text(&font_l, 40, 28, "Teste de Controles", C_TURQ);
        g_text(&font_s, 40, 70, "Segure B por 1,5 s (ou pressione HOME) para sair.", C_DIM);
        /* left Joy-Con */
        pad(40, 104, "ZL", h & (1u << IN_ZL)); pad(136, 104, "L", h & (1u << IN_L)); pad(232, 104, "-", h & (1u << IN_MINUS));
        pad(136, 176, "CIMA", h & (1u << IN_UP)); pad(40, 236, "ESQ", h & (1u << IN_LEFT));
        pad(232, 236, "DIR", h & (1u << IN_RIGHT)); pad(136, 296, "BAIXO", h & (1u << IN_DOWN));
        g_text_center(&font_s, 120, 240, 116, "direcional", C_FAINT);
        /* analog sticks: live position (dot inside the circle) */
        for (int sidx = 0; sidx < 2; ++sidx) {
            int sx, sy, cx = 386, cy = sidx ? 330 : 200;
            input_stick(sidx, &sx, &sy);
            g_circle(cx, cy, 52, C_LINE); g_circle(cx, cy, 50, C_PANEL);
            g_fill(cx - 50, cy, 100, 1, C_LINE); g_fill(cx, cy - 50, 1, 100, C_LINE);
            g_circle(cx + sx / 2, cy + sy / 2, 12, (sx * sx + sy * sy > 400) ? C_TURQ : C_DIM);
            g_text_center(&font_s, cx - 60, cy + 56, 120, sidx ? "Analógico D" : "Analógico E", C_DIM);
        }
        pad(40, 368, "L3", h & (1u << IN_L3)); pad(136, 368, "CAPTURA", h & (1u << IN_CAPTURE));
        /* right Joy-Con */
        pad(456, 104, "+", h & (1u << IN_START)); pad(552, 104, "R", h & (1u << IN_R)); pad(648, 104, "ZR", h & (1u << IN_ZR));
        pad(552, 176, "X", h & (1u << IN_X)); pad(456, 236, "Y", h & (1u << IN_Y));
        pad(648, 236, "A", h & (1u << IN_A)); pad(552, 296, "B", h & (1u << IN_B));
        pad(552, 368, "HOME", h & (1u << IN_HOME)); pad(648, 368, "R3", h & (1u << IN_R3));
        /* console */
        pad(296, 430, "VOL-", h & (1u << IN_VOLDOWN)); pad(392, 430, "VOL+", h & (1u << IN_VOLUP));
        g_rframe(820, 110, 420, 300, 14, 1, C_LINE, C_PANEL);
        g_text(&font_s, 840, 122, "Eventos recebidos", C_DIM);
        for (int i = 0; i < logn; ++i) g_text_fit(&font_m, 840, 150 + i * 30, 380, logv[i], i == logn - 1 ? C_TEXT : C_DIM);
        g_rframe(820, 426, 420, 180, 14, 1, C_LINE, C_PANEL);
        g_text(&font_s, 840, 438, "Dispositivos de entrada", C_DIM);
        if (!input_device_count()) g_text(&font_m, 840, 466, input_scripted() ? "roteiro de teste" : "nenhum detectado", C_WARN);
        for (int i = 0; i < input_device_count() && i < 4; ++i) g_text_fit(&font_s, 840, 466 + i * 26, 380, input_device_name(i), C_TEXT);
        t = input_touch(&tx, &ty);
        { int rx, ry, mx, my; input_touch_raw(&rx, &ry, &mx, &my);
          snprintf(b, sizeof b, "Tela: %s   Toque: %s %d,%d   bruto %d,%d de %dx%d", gfx_info(), t ? "em" : "último", tx, ty, rx, ry, mx, my); }
        g_text(&font_s, 40, 500, b, C_TEXT);
        g_text(&font_s, 40, 530, "Os quatro cantos devem coincidir com os cantos físicos da tela:", C_DIM);
        y = 560;
        g_text(&font_s, 40, y, "sup. esquerdo = turquesa, sup. direito = verde, inf. esquerdo = âmbar, inf. direito = vermelho", C_DIM);
        g_fill(0, 0, 24, 24, C_TURQ); g_fill(LW - 24, 0, 24, 24, C_OK); g_fill(0, LH - 24, 24, 24, C_WARN); g_fill(LW - 24, LH - 24, 24, 24, C_BAD);
        if (t) { g_fill(tx - 30, ty - 1, 60, 3, C_TURQ); g_fill(tx - 1, ty - 30, 3, 60, C_TURQ); g_circle(tx, ty, 8, C_TEXT); }
        gfx_present();
    }
    gfx_close(); input_close();
    return 0;
}
