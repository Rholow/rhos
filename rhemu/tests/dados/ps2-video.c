// Programa nosso para o teste dos vídeos do PS2 (tests/teste_ps2_video.cpp, D-118). Toca dois vídeos livres (ipu-video.py)
// pela IPU, como os jogos: o primeiro com a lista de DMA encadeada, o segundo com o DMA parado e religado a cada quadro
// (o jogo conta o que sobrou nas filas), trocando as matrizes e passando o quadro por CSC para a tela no meio.
// Escreve a soma de cada quadro; o teste compara com a mesma conta feita no PC. Montado por ps2-disco.sh.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;
typedef unsigned long long u64;
typedef short s16;
#define R32(a) (*(volatile u32*)(a))
#define R64(a) (*(volatile u64*)(a))

void principal(void);
__asm__(".section .text.inicio,\"ax\"\n.globl _start\n_start:\n  lui $sp,0x01f0\n  j principal\n  nop\n"
        ".macro chama n,c\n.globl \\n\n\\n:\n  li $3,\\c\n  syscall\n  jr $31\n  nop\n.endm\n.set noreorder\n"
        "chama SetGsCrt,2\nchama FlushCache,100\n.set reorder\n.text\n");
void SetGsCrt(int, int, int);
void FlushCache(int);
static void letra(int c) { *(volatile u8*)0x1000F180 = (u8)c; }
static void texto(const char* s) { while (*s) letra(*s++); }
static void hexa(u32 v) { for (int k = 28; k >= 0; k -= 4) letra("0123456789abcdef"[v >> k & 15]); }

#include VIDEOS

// ---------------------------------------------------------------- a IPU
#define TL 96
#define TA 64
static void ipu_cmd(u32 v) { R32(0x10002000) = v; }
static u32 ipu_resp(void) {
    while (R32(0x10002010) >> 31) {}
    return R32(0x10002000);
}
static void ipu_ctrl(u32 v) { R32(0x10002010) = v; }
static u32 ipu_bp(void) { return R32(0x10002020); }
static u32 ipu_fim(void) { return R32(0x10002010); }
static void ipu_pegar(void* d, u32 n) { R32(0x1000B010) = (u32)d, R32(0x1000B020) = n / 16, R32(0x1000B000) = 0x100; }
static void ipu_chegou(void) {
    while (R32(0x1000B000) & 0x100) {}
    while (R32(0x10002010) >> 31) {}
}
static void ipu_mandar(const void* d, u32 qwc) { R32(0x1000B410) = (u32)d, R32(0x1000B420) = qwc, R32(0x1000B400) = 0x101; }
#include "ipu-tocador.h"

static const u8 matriz[128] __attribute__((aligned(64))) = {
    8,  16, 16, 19, 16, 19, 22, 22, 22, 22, 22, 22, 26, 24, 26, 27, 27, 27, 26, 26, 26, 26, 27, 27, 27, 29, 29, 29, 34, 34, 34, 29,
    29, 29, 27, 27, 29, 29, 32, 32, 34, 34, 37, 38, 37, 35, 35, 34, 35, 38, 38, 40, 40, 40, 48, 48, 46, 46, 56, 56, 58, 69, 69, 83,
    16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
    16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16};
static void comecar(void) {
    R32(0x1000B400) = 0;
    ipu_ctrl(1u << 30), ipu_cmd(0), ipu_resp();
    ipu_mandar(matriz, 8);
    ipu_cmd(5u << 28), ipu_resp(), ipu_cmd(5u << 28 | 1u << 27), ipu_resp();
    while (R32(0x1000B400) & 0x100) {}
    ipu_cmd(0), ipu_resp();
    t_iniciar();
}
static void soma(const char* nome, int q) {
    const u8* b = (const u8*)&tq[q];
    u32 h = 2166136261u;
    for (u32 k = 0; k < sizeof tq[0]; k++) h = (h ^ b[k]) * 16777619u;
    texto(nome), hexa(h), letra('\n');
}

// ---------------------------------------------------------------- tela
static u32 gif[32] __attribute__((aligned(64))), rgb[TL * TA] __attribute__((aligned(64)));
static u8 mbs[TL * TA / 256 * 384] __attribute__((aligned(64)));
static void gif_dma(const void* d, u32 qwc) {
    R32(0x1000A010) = (u32)d, R32(0x1000A020) = qwc, R32(0x1000A000) = 0x101;
    while (R32(0x1000A000) & 0x100) {}
}
static void mostrar(int q) {
    const Quadro* f = &tq[q];
    u8* m = mbs;
    for (int y = 0; y < TA; y += 16) for (int x = 0; x < TL; x += 16) {
        for (int k = 0; k < 256; k++) *m++ = f->y[(y + (k >> 4)) * TL + x + (k & 15)];
        for (int c = 0; c < 2; c++) for (int k = 0; k < 64; k++) *m++ = f->c[c][(y / 2 + (k >> 3)) * TL / 2 + x / 2 + (k & 7)];
    }
    FlushCache(0);
    ipu_mandar(mbs, sizeof mbs / 16);
    ipu_pegar(rgb, sizeof rgb), ipu_cmd(7u << 28 | TL * TA / 256), ipu_chegou();
    for (int k = 0; k < TL * TA / 256; k++) {
        const u32 x = 272 + (u32)(k % (TL / 16)) * 16, y = 192 + (u32)(k / (TL / 16)) * 16;
        const u32 l[24] = {4, 1u << 28, 0xE, 0, 0, 10u << 16, 0x50, 0, 0, x | y << 16, 0x51, 0, 16, 16, 0x52, 0, 0, 0, 0x53, 0, 64 | 0x8000, 2u << 26, 0, 0};
        for (int i = 0; i < 24; i++) gif[i] = l[i];
        FlushCache(0);
        gif_dma(gif, 6), gif_dma(rgb + k * 256, 64);
    }
    R64(0x12001000) = 8;
    while (!(R32(0x12001000) & 8)) {}
}

static u32 lista[64] __attribute__((aligned(64)));
void principal(void) {
    R32(0x1000E000) = 1;
    R64(0x12001000) = 0x200;
    SetGsCrt(1, 2, 0);
    R64(0x12000000) = 0x66, R64(0x12000020) = 1;
    R64(0x120000A0) = (u64)(447u << 12 | 2559u) << 32 | 3u << 23 | 50u << 12 | 636u;
    R64(0x12000090) = 10u << 9;
    R64(0x120000E0) = 0;
    // ---- primeiro: a lista encadeada, em pedaços de tamanhos diferentes
    comecar();
    {
        const u32 total = sizeof kVideoCampos / 16;
        u32 *l = lista, o = 0, n = 1;
        while (o < total) {
            if (n > total - o) n = total - o;
            *l++ = n | (o + n == total ? 0u : 3u) << 28, *l++ = (u32)kVideoCampos + o * 16, *l++ = 0, *l++ = 0;
            o += n, n = n * 3 + 1;
        }
        FlushCache(0);
        R32(0x1000B420) = 0, R32(0x1000B430) = (u32)lista, R32(0x1000B400) = 0x105;
    }
    for (int c = -1, q; (q = t_quadro(&c)) != -2;) if (q >= 0) soma("campos ", q);
    soma("campos ", t.depois);
    // ---- segundo: a cada quadro o DMA para, a IPU faz outra coisa e o vídeo continua no mesmo bit
    comecar();
    ipu_mandar(kVideoMpeg1, sizeof kVideoMpeg1 / 16);
    for (int c = -1, q; (q = t_quadro(&c)) != -2;) {
        R32(0x1000B400) = 0;
        const u32 madr = R32(0x1000B410), qwc = R32(0x1000B420), bp = ipu_bp(), ctrl = ipu_fim(), n = (bp >> 8 & 15) + (bp >> 16 & 3);
        ipu_ctrl(1u << 30), ipu_cmd(0), ipu_resp();
        if (q >= 0) soma("mpeg1 ", q), mostrar(q);
        ipu_cmd(0), ipu_resp();
        ipu_mandar(matriz, 8), ipu_cmd(5u << 28), ipu_resp(), ipu_cmd(5u << 28 | 1u << 27), ipu_resp();
        while (R32(0x1000B400) & 0x100) {}
        ipu_cmd(bp & 127), ipu_resp();
        ipu_ctrl(ctrl);
        ipu_mandar((const u8*)madr - n * 16, qwc + n);
    }
    R32(0x1000B400) = 0, ipu_ctrl(1u << 30), ipu_cmd(0), ipu_resp();   // o enchimento do fim
    soma("mpeg1 ", t.depois), mostrar(t.depois);
    texto("fim\n");
    for (;;) {}
}
