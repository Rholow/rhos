/* Host test of the touch mapping. The first block encodes what the 2026-11-16 hardware
 * video showed: the Switch panel reports upright landscape coordinates while the
 * framebuffer is 720x1280 portrait shown with rotation 3. */
#include "../src/sgo_gfx.h"
#include "../src/sgo_input.h"
#include <stdio.h>

static int fails;
static void expect(const char *name, int rot, int tw, int th, int tx, int ty, int ex, int ey)
{
    int x, y;
    input_map_touch(rot, tw, th, tx, ty, &x, &y);
    if (x < ex - 2 || x > ex + 2 || y < ey - 2 || y > ey + 2) { printf("FALHOU %s: obtido %d,%d esperado %d,%d\n", name, x, y, ex, ey); ++fails; }
}

int main(void)
{
    int r = input_touch_rot(3, 720, 1280, 1279, 719);        /* Switch: landscape touch, portrait fb */
    if (r != 0) { printf("FALHOU: Switch deveria usar identidade, obtido %d\n", r); ++fails; }
    expect("switch canto sup. esquerdo", r, 1279, 719, 0, 0, 0, 0);
    expect("switch canto inf. direito", r, 1279, 719, 1279, 719, 1279, 719);
    expect("switch menu Biblioteca", r, 1279, 719, 118, 177, 118, 177);
    expect("switch rodape centro", r, 1279, 719, 640, 700, 640, 700);
    /* the bug seen on hardware: with rotation 3 applied, a tap on the footer landed on the side menu */
    { int x, y; input_map_touch(3, 1279, 719, 640, 700, &x, &y); if (!(x < 236)) { printf("FALHOU: reprodução do defeito antigo\n"); ++fails; } }
    r = input_touch_rot(1, 720, 1280, 1279, 719);            /* user turned the image 180 degrees */
    expect("switch tela invertida", r, 1279, 719, 0, 0, 1279, 719);
    r = input_touch_rot(3, 720, 1280, 719, 1279);            /* a panel that reports in framebuffer coordinates */
    if (r != 3) { printf("FALHOU: painel retrato deveria seguir a tela\n"); ++fails; }
    expect("retrato: fb(0,1279) -> logico (0,0)", r, 719, 1279, 0, 1279, 0, 0);
    expect("retrato: fb(719,0) -> logico (1279,719)", r, 719, 1279, 719, 0, 1279, 719);
    r = input_touch_rot(0, 1280, 720, 1279, 719);            /* landscape fb, landscape touch */
    if (r != 0) { printf("FALHOU: paisagem/paisagem\n"); ++fails; }
    input_set_touch_rot(2);
    if (input_touch_rot(3, 720, 1280, 1279, 719) != 2) { printf("FALHOU: ajuste manual ignorado\n"); ++fails; }
    printf("TESTES TOQUE: %s (%d falhas)\n", fails ? "FALHA" : "ok", fails);
    return fails != 0;
}
