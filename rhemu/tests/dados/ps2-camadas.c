// Programa nosso para o teste das camadas do PS2 (tests/teste_ps2_disco.cpp, D-373): desenha a tela do jeito dos jogos, para
// medir e conferir o desenho por software. Quadro duplo com a troca no tratador do vsync, que acorda o principal por um
// semáforo; Z de 24 bits; limpeza da tela; fundo de tela cheia com textura de 8 bits filtrada, em tiras de 32 pixels;
// 5 camadas de tela cheia somadas ou misturadas; a tela copiada para um quarto do tamanho e de volta por cima (brilho);
// triângulos em leque com Gouraud e textura em perspectiva; e o circuito 1 e o 2 ligados juntos, como faz a biblioteca do
// console. Montado por ps2-disco.sh, que grava ps2-camadas.hpp.
typedef unsigned char u8;
typedef unsigned u32;
typedef unsigned long long u64;
#define R32(a) (*(volatile u32*)(a))
#define R64(a) (*(volatile u64*)(a))
__asm__(".section .text.inicio,\"ax\"\n.globl _start\n_start:\n  lui $sp,0x01f0\n  j principal\n  nop\n"
        ".macro chama n,c\n.globl \\n\n\\n:\n  li $3,\\c\n  syscall\n  jr $31\n  nop\n.endm\n.set noreorder\n"
        "chama SetGsCrt,2\nchama AddIntcHandler,16\nchama EnableIntc,20\nchama CreateSema,64\nchama iSignalSema,-67\nchama WaitSema,68\nchama FlushCache,100\n.set reorder\n.text\n");
void SetGsCrt(int, int, int);
int AddIntcHandler(int, int (*)(int), int);
int EnableIntc(int), CreateSema(void*), iSignalSema(int), WaitSema(int);
void FlushCache(int);

static u32 gif[8192] __attribute__((aligned(64)));
static u8 tex[128 * 128] __attribute__((aligned(64)));
static u32 cores[256] __attribute__((aligned(64)));
static u32 *g, semente = 1;
static volatile u32 mostrar;
static int sema;
static void reg(u32 r, u32 b, u32 a) { g[0] = b, g[1] = a, g[2] = r, g[3] = 0, g += 4; }
static void mandar(const u32* de, u32 qwc) {
    FlushCache(0);
    R32(0x1000A010) = (u32)de, R32(0x1000A020) = qwc, R32(0x1000A000) = 0x101;
    while (R32(0x1000A000) & 0x100) {}
}
static u32* comeca(void) { g = gif + 4; return gif; }
static void acaba(void) {
    const u32 n = (u32)(g - gif) / 4 - 1;
    gif[0] = n | 0x8000, gif[1] = 1u << 28, gif[2] = 0xE, gif[3] = 0;
    mandar(gif, n + 1);
}
static void imagem(const void* d, u32 bp, u32 bw, u32 psm, u32 l, u32 a, u32 qwc) {
    comeca();
    reg(0x50, 0, bp | bw << 16 | psm << 24), reg(0x51, 0, 0), reg(0x52, l, a), reg(0x53, 0, 0);
    acaba();
    gif[0] = qwc | 0x8000, gif[1] = 2u << 26, gif[2] = gif[3] = 0;
    mandar(gif, 1), mandar((const u32*)d, qwc);
}
static int vsync(int c) {
    (void)c;
    R64(0x12000070) = R64(0x12000090) = mostrar | 10u << 9;
    iSignalSema(sema);
    __asm__ volatile("sync.l\n");
    return 0;
}
#define XY(x, y) ((u32)((1728 + (x)) * 16) | (u32)((1824 + (y)) * 16) << 16)
#define TEX(bp, bw, psm, tw, th, cbp) reg(0x06, (bp) | (u32)(bw) << 14 | (u32)(psm) << 20 | (u32)(tw) << 26 | (u32)(th) << 30, (u32)(th) >> 2 | 1u << 2 | (u32)(cbp) << 5 | ((cbp) ? 1u << 29 : 0))
// Retângulo em tiras de 32 pixels, como a biblioteca do console faz para aproveitar a memória de texturas.
static void tiras(int l, int a, int u, int v) {
    for (int x = 0; x < l; x += 32) {
        reg(0x03, (u32)(x * u / l + 8) | 8u << 16, 0), reg(0x05, XY(x, 0), 0);
        reg(0x03, (u32)((x + 32) * u / l + 8) | (u32)(v + 8) << 16, 0), reg(0x05, XY(x + 32, a), 0);
    }
}
static u32 f(float x) { union { float f; u32 u; } c = {x}; return c.u; }

void principal(void) {
    R64(0x12001000) = 0x200;
    SetGsCrt(1, 2, 1);
    R64(0x12000000) = 0x8027 | 0x40, R64(0x12000020) = 1;   // os dois circuitos, metade de cada
    R64(0x12000080) = R64(0x120000A0) = (u64)(447u << 12 | 2559u) << 32 | 3u << 23 | 50u << 12 | 636u;
    R64(0x12000070) = R64(0x12000090) = 10u << 9, R64(0x120000E0) = 0;
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) semente = semente * 1103515245u + 12345u, tex[y * 128 + x] = (u8)(((x ^ y) & 0xF0) | (semente >> 16 & 15));
    for (u32 k = 0; k < 256; k++) cores[(k & 0xE7) | (k & 8) << 1 | (k & 16) >> 1] = k | (k * 3 & 255) << 8 | (255 - k) << 16 | (k >> 1) << 24;
    imagem(tex, 0x3900, 2, 19, 128, 128, 1024), imagem(cores, 0x3940, 1, 0, 16, 16, 64);
    u32 s[8] = {0, 1, 0, 0, 0, 0};
    sema = CreateSema(s);
    AddIntcHandler(2, vsync, -1), EnableIntc(2);
    for (u32 q = 0;; q++) {
        const u32 tela = q & 1 ? 140 : 0;
        comeca();
        reg(0x4C, tela | 10u << 16, 0), reg(0x4E, 280 | 1u << 24, 0), reg(0x18, 1728 << 4, 1824 << 4), reg(0x40, 639u << 16, 447u << 16);
        reg(0x47, 1u << 16 | 1u << 17, 0), reg(0x46, 1, 0), reg(0x1A, 1, 0), reg(0x3B, 0x80, 0), reg(0x08, 0, 0), reg(0x3F, 0, 0), reg(0x45, 0, 0);
        reg(0x00, 6, 0), reg(0x01, 0x80100804, f(1)), reg(0x05, XY(0, 0), 0), reg(0x05, XY(640, 448), 0);   // limpa cor e Z
        TEX(0x3900, 2, 19, 7, 7, 0x3940), reg(0x14, 0x60, 0);
        reg(0x47, 1u << 16 | 2u << 17, 0);
        reg(0x00, 6 | 16 | 256, 0), reg(0x01, 0x80808080, f(1)), tiras(640, 448, 2000, 2000);                // fundo
        reg(0x4E, 280 | 1u << 24, 1);
        for (u32 k = 0; k < 5; k++) {   // camadas
            reg(0x42, k & 1 ? 0x48 : 0x44, 0);
            reg(0x00, 6 | 64 | (k == 2 ? 0 : 16 | 256), 0), reg(0x01, 0x18404040 + k * 0x101010 + (q & 15) * 0x40000, f(1));
            tiras(640, 448, 1000 + 200 * (int)k, 1800);
        }
        reg(0x4E, 280 | 1u << 24, 0), reg(0x42, 0x44, 0);
        for (u32 k = 0; k < 24; k++) {   // leque em perspectiva
            static const short roda[9][2] = {{200, 0}, {141, 141}, {0, 200}, {-141, 141}, {-200, 0}, {-141, -141}, {0, -200}, {141, -141}, {200, 0}};
            const int cx = 60 + (int)(k * 97 + q * 3) % 520, cy = 60 + (int)(k * 61 + q) % 330;
            reg(0x00, 5 | 8 | 16 | (k & 1 ? 64 : 0), 0);
            reg(0x01, 0x60808080, f(1)), reg(0x02, f(0.5f), f(0.5f)), reg(0x05, XY(cx, cy), 5000 + k * 100);
            for (int i = 0; i < 9; i++) {
                const float w = 0.5f + 0.05f * (float)i;
                reg(0x01, 0x40000000 | (u32)(i * 28) << (k % 3) * 8 | 0x202020, f(w));
                reg(0x02, f((0.5f + (float)roda[i][0] / 400.f) * w), f((0.5f + (float)roda[i][1] / 400.f) * w));
                reg(0x05, XY(cx + roda[i][0] / 3, cy + roda[i][1] / 3), 4000 + k * 130 + (u32)i * 90);
            }
        }
        // brilho: a tela num quarto do tamanho, e de volta por cima, somada
        reg(0x4E, 280 | 1u << 24, 1), reg(0x47, 1u << 16 | 1u << 17, 0);
        reg(0x4C, 0x1A4 | 5u << 16, 0), reg(0x40, 319u << 16, 223u << 16), TEX(tela << 5, 10, 0, 10, 9, 0);
        reg(0x00, 6 | 16 | 256, 0), reg(0x01, 0x80808080, f(1)), tiras(320, 224, 640 * 16, 448 * 16);
        reg(0x4C, tela | 10u << 16, 0), reg(0x40, 639u << 16, 447u << 16), TEX(0x1A4 << 5, 5, 0, 9, 8, 0);
        reg(0x42, 0x68, 0x20), reg(0x00, 6 | 16 | 64 | 256, 0), tiras(640, 448, 320 * 16, 224 * 16);
        acaba();
        WaitSema(sema), mostrar = tela;
    }
}
