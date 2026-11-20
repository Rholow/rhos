/* RhOS graphics: software surface 1280x720 presented to Linux fbdev (any rotation)
 * or to an in-memory "dump" backend used by automated tests. Anti-aliased shapes, off-screen targets. */
#ifndef SGO_GFX_H
#define SGO_GFX_H
#include <stdint.h>

#define LW 1280
#define LH 720

/* RhOS palette: deep black + turquoise, neutral greys with a faint cyan tint */
#define C_BG      0xFF000000u
#define C_PANEL   0xFF0B1113u
#define C_PANEL2  0xFF121C1Fu
#define C_LINE    0xFF1E2E32u
#define C_TURQ    0xFF19D3C5u
#define C_TURQ_L  0xFF7FF3EAu
#define C_TURQ_D  0xFF0E7F78u
#define C_TURQ_DD 0xFF083F3Du
#define C_TEXT    0xFFEAF6F5u
#define C_DIM     0xFF8FA6A4u
#define C_FAINT   0xFF52696Au
#define C_WARN    0xFFFFB84Du
#define C_BAD     0xFFFF6464u
#define C_OK      0xFF53E39Bu

typedef struct { uint16_t off_lo, off_hi; uint8_t w, h; int8_t bx, by; uint8_t adv; } Glyph;
typedef struct { int height, ascent; const Glyph *g; const uint8_t *data; } Font;
extern const Font font_s, font_m, font_l, font_xl, font_xs, font_t;

extern uint32_t *g_px;

int  gfx_open(int rotate);          /* rotate: 0..3, or -1 = automatic */
void gfx_close(void);
void gfx_present(void);
int  gfx_rotation(void);
const char *gfx_info(void);
int  gfx_shot(const char *path);    /* PPM of the logical surface */
int  gfx_shot_phys(const char *path);
int  gfx_phys_w(void);
int  gfx_phys_h(void);
void gfx_power(int on);

/* render target: 0 = the screen; otherwise an off-screen buffer of w*h pixels */
void g_target(uint32_t *buf, int w, int h);
uint32_t *g_target_buf(void);
uint32_t g_mix(uint32_t a, uint32_t b, int t);   /* t = 0..255 from a to b */

void g_clear(uint32_t c);
void g_fill(int x, int y, int w, int h, uint32_t c);
void g_blend(int x, int y, int w, int h, uint32_t c, int alpha);
void g_rrect(int x, int y, int w, int h, int r, uint32_t c);
void g_rframe(int x, int y, int w, int h, int r, int t, uint32_t c, uint32_t inner);
void g_circle(int cx, int cy, int r, uint32_t c);
int  g_text(const Font *f, int x, int y, const char *s, uint32_t c);
int  g_textw(const Font *f, const char *s);
void g_text_fit(const Font *f, int x, int y, int maxw, const char *s, uint32_t c);
void g_text_fit_a(const Font *f, int x, int y, int maxw, const char *s, uint32_t c, int alpha);
void g_text_center(const Font *f, int x, int y, int w, const char *s, uint32_t c);
void g_vgrad(int x, int y, int w, int h, uint32_t top, uint32_t bottom);
void g_hgrad(int x, int y, int w, int h, uint32_t left, uint32_t right);
void g_rrect_a(int x, int y, int w, int h, int r, uint32_t c, int alpha);
void g_rrect_vgrad(int x, int y, int w, int h, int r, uint32_t top, uint32_t bottom);
void g_glow(int x, int y, int w, int h, int r, uint32_t c, int spread, int alpha);
void g_arc(int cx, int cy, int r, int t, int a0, int a1, uint32_t c);
int  g_text_a(const Font *f, int x, int y, const char *s, uint32_t c, int alpha);
void g_text_center_a(const Font *f, int x, int y, int w, const char *s, uint32_t c, int alpha);
/* anti-aliased */
void g_rrect_aa(int x, int y, int w, int h, int r, uint32_t c, int alpha);
void g_rrect_border_aa(int x, int y, int w, int h, int r, int t, uint32_t c, int alpha);
void g_circle_aa(float cx, float cy, float r, uint32_t c, int alpha);
void g_ring_aa(float cx, float cy, float r, float t, float a0, float a1, uint32_t c, int alpha);
void g_line_aa(float x0, float y0, float x1, float y1, float w, uint32_t c, int alpha);
void g_blit(const uint32_t *src, int sw, int sh, int x, int y, const uint8_t *mask, int alpha);
void g_blit_scaled(const uint32_t *src, int sw, int sh, int x, int y, int dw, int dh, const uint8_t *mask, int alpha);
#endif
