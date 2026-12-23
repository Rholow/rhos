// Programa nosso para o teste do PS2 (tests/teste_ps2_disco.cpp), gravado na imagem de disco que o próprio teste monta.
// Liga a tela, manda uma textura de 8 bits com tabela de cores pelo caminho 3, carrega do disco o módulo de som do IOP
// (ps2-som.c), abre o controle e, a cada quadro, desenha um fundo, uma faixa com a textura, um quadrado transparente pelo
// caminho 2 e um cubo girando pela VU1 (caminho 1). Tudo direto nos registradores e nas chamadas do kernel.
// Montado por ps2-disco.sh, que grava ps2-disco.hpp.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;
typedef unsigned long long u64;
typedef int s32;
#define R32(a) (*(volatile u32*)(a))
#define R64(a) (*(volatile u64*)(a))
#define SEM(a) ((void*)((u32)(a) | 0x20000000))   // sem cache

void principal(void);
__asm__(".section .text.inicio,\"ax\"\n.globl _start\n_start:\n  lui $sp,0x01f0\n  j principal\n  nop\n"
        ".macro chama n,c\n.globl \\n\n\\n:\n  li $3,\\c\n  syscall\n  jr $31\n  nop\n.endm\n.set noreorder\n"
        "chama SetGsCrt,2\nchama SifSetDma,119\nchama FlushCache,100\n.set reorder\n.text\n");
void SetGsCrt(int, int, int);
int SifSetDma(void*, int);
void FlushCache(int);

static void letra(int c) { *(volatile u8*)0x1000F180 = (u8)c; }
static void texto(const char* s) { while (*s) letra(*s++); }

// ---------------------------------------------------------------- SIF
static u32 recebe[64] __attribute__((aligned(64))), pacote[32] __attribute__((aligned(64))), envia[256] __attribute__((aligned(64))), volta[64] __attribute__((aligned(64)));
static u32 lista[8] __attribute__((aligned(16)));
static void comando(int dados_de, u32 para, u32 tam) {
    volatile u32* p = SEM(pacote);
    p[0] = 64;
    int n = 0;
    (void)dados_de;
    if (tam) lista[0] = (u32)envia, lista[1] = para, lista[2] = tam, lista[3] = 0, n = 1;
    lista[4 * n] = (u32)pacote, lista[4 * n + 1] = R32(0x1000F210), lista[4 * n + 2] = 64, lista[4 * n + 3] = 0x44;
    FlushCache(0);
    SifSetDma(lista, n + 1);
}
static u32 ligar(u32 sid, u32* buf) {   // bind: devolve o servidor
    volatile u32 *p = SEM(pacote), *r = SEM(recebe);
    for (int vez = 0; vez < 1000; vez++) {
        p[2] = 0x80000009, p[3] = 0, p[4] = 1, p[5] = (u32)pacote, p[6] = 1, p[7] = 0, p[8] = sid;
        comando(0, 0, 0);
        while (!(R32(0x1000E010) & 32)) {}
        const u32 s = r[9];
        *buf = r[10];
        r[0] = 0, R32(0x1000E010) = 32;
        if (s) return s;
    }
    return 0;
}
static void chamar(u32 s, u32 buf, u32 f, u32 tam, u32 tam_volta) {
    volatile u32* p = SEM(pacote);
    p[2] = 0x8000000A, p[3] = 0, p[4] = 1, p[5] = (u32)pacote, p[6] = 1, p[7] = 0, p[8] = f, p[9] = tam, p[10] = (u32)volta, p[11] = tam_volta, p[12] = 0, p[13] = s;
    comando(1, buf, tam);
    while (p[2]) {}   // sem função de fim: o pacote volta a zero
}

// ---------------------------------------------------------------- VU1
#define SUP(d, t, s, fd, op) ((u32)(d) << 21 | (t) << 16 | (s) << 11 | (fd) << 6 | (op))
#define SUPA(d, t, s, k) SUP(d, t, s, (k) >> 2, 0x3C | ((k) & 3))
#define NOPS 0x2FFu
#define FIM 0x40000000u
#define INF(op, d, t, s, i) ((u32)(op) << 25 | (u32)(d) << 21 | (t) << 16 | (s) << 11 | ((i) & 0x7FF))
#define IMM15(op, t, s, i) ((u32)(op) << 25 | ((u32)(i) >> 11 & 15) << 21 | (t) << 16 | (s) << 11 | ((i) & 0x7FF))
#define INF2(d, t, s, k) (0x80000000u | (u32)(d) << 21 | (t) << 16 | (s) << 11 | ((k) >> 2) << 6 | 0x3C | ((k) & 3))
#define NOPI 0x8000033Cu
#define XYZ 14
#define TODOS 15
static const u32 micro[] __attribute__((aligned(16))) = {
    NOPI, NOPS, INF2(0, 1, 0, 0x68), NOPS,                                       // XTOP vi1
    NOPI, NOPS, INF(4, 8, 2, 1, 4), NOPS,                                        // ILW.x vi2, 4(vi1)
    INF(0, TODOS, 1, 1, 0), NOPS, INF(0, TODOS, 2, 1, 1), NOPS,                  // a matriz
    INF(0, TODOS, 3, 1, 2), NOPS, INF(0, TODOS, 4, 1, 3), NOPS,
    INF(0, TODOS, 5, 1, 5), NOPS, IMM15(8, 3, 1, 200), NOPS,                     // etiqueta do GIF; saída
    INF(1, TODOS, 3, 5, 0), NOPS, IMM15(8, 4, 3, 1), NOPS,
    IMM15(8, 5, 1, 6), NOPS, NOPI, NOPS,
    // laço (palavra 14)
    INF(0, TODOS, 6, 5, 0), NOPS, INF(0, TODOS, 7, 5, 1), NOPS,
    NOPI, NOPS, NOPI, NOPS,
    NOPI, SUPA(TODOS, 6, 1, 24), NOPI, SUPA(TODOS, 6, 2, 9),                     // MULAx, MADDAy
    NOPI, SUPA(TODOS, 6, 3, 10), NOPI, SUP(TODOS, 0, 4, 8, 0x0B),                // MADDAz, MADDw vf8
    NOPI, NOPS, NOPI, NOPS, NOPI, NOPS,
    INF2(3 << 2 | 3, 8, 0, 0x38), NOPS, INF2(0, 0, 0, 0x3B), NOPS,               // DIV Q, vf0w, vf8w; WAITQ
    NOPI, SUP(XYZ, 0, 8, 8, 0x1C), NOPI, NOPS, NOPI, NOPS, NOPI, NOPS,           // MULq
    NOPI, SUPA(XYZ, 9, 8, 21), IMM15(9, 2, 2, 1), NOPS,                          // FTOI4 vf9; vi2--
    INF(1, TODOS, 4, 7, 0), NOPS, IMM15(8, 5, 5, 2), NOPS,
    INF(1, XYZ, 4, 9, 1), NOPS, IMM15(8, 4, 4, 2), NOPS,
    INF(0x29, 0, 2, 0, -24), NOPS, NOPI, NOPS,                                   // IBNE vi2, vi0, laço
    INF2(0, 0, 3, 0x6C), NOPS, NOPI, NOPS | FIM, NOPI, NOPS, NOPI, NOPS,         // XGKICK; fim
};

// ---------------------------------------------------------------- números
static float seno(u32 a) {   // 1.024 passos por volta
    float x = (float)(s32)(a & 255) * (1.5707963f / 256.f);
    if (a & 256) x = 1.5707963f - x;
    const float q = x * x, s = x * (1.f - q * (0.16666667f - q * (0.0083333f - q * 0.00019841f)));
    return a & 512 ? -s : s;
}
static u32 bits(float f) { union { float f; u32 u; } x = {f}; return x.u; }

// ---------------------------------------------------------------- listas
static u32 gif[2048] __attribute__((aligned(64))), vifl[2][1024] __attribute__((aligned(64)));
static u8 tex[4096] __attribute__((aligned(64)));
static u32 cores[256] __attribute__((aligned(64)));
static u32* g;
static u32* etiqueta(int n) { u32* e = g; g[0] = n | 0x8000, g[1] = 1u << 28, g[2] = 0xE, g[3] = 0, g += 4; return e; }
static void reg(u32 r, u32 b, u32 a) { g[0] = b, g[1] = a, g[2] = r, g[3] = 0, g += 4; }
static void mandar_gif(u32* de, u32 qwc) {
    FlushCache(0);
    R32(0x1000A010) = (u32)de, R32(0x1000A020) = qwc, R32(0x1000A000) = 0x101;
    while (R32(0x1000A000) & 0x100) {}
}
static void imagem(u32* d, u32 bp, u32 bw, u32 psm, int l, int a, u32 qwc) {
    g = gif;
    u32* e = etiqueta(4);
    e[0] &= ~0x8000u;
    reg(0x50, 0, bp | bw << 16 | psm << 24), reg(0x51, 0, 0), reg(0x52, l, a), reg(0x53, 0, 0);
    g[0] = qwc | 0x8000, g[1] = 2u << 26, g[2] = g[3] = 0;
    mandar_gif(gif, 6);
    mandar_gif(d, qwc);
}
#define XY(x, y) ((u32)((1728 + (x)) * 16) | (u32)((1824 + (y)) * 16) << 16)
#define ZBP (0x118000 / 2048 * 1)

void principal(void) {
    texto("programa\n");
    R32(0x1000E010) = 32;
    // ---- tela: 640×448, entrelaçada, cada campo com a sua metade das linhas
    R64(0x12001000) = 0x200;
    SetGsCrt(1, 2, 0);
    R64(0x12000000) = 0x66, R64(0x12000020) = 1;
    R64(0x120000A0) = (u64)(447u << 12 | 2559u) << 32 | 3u << 23 | 50u << 12 | 636u;
    R64(0x12000090) = 10u << 9;
    R64(0x120000E0) = 0;
    // ---- textura: xadrez com as cores da tabela
    for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) tex[y * 64 + x] = (u8)((x >> 3 ^ y >> 3) & 1 ? x << 2 : 255 - (y << 2));
    for (u32 k = 0; k < 256; k++) {
        const u32 c = k | (255 - k) << 8 | (k >> 1) << 16 | 0x80000000u, o = (k & 0xE7) | (k & 8) << 1 | (k & 16) >> 1;
        cores[o] = c;
    }
    imagem((u32*)tex, 0x3800, 1, 19, 64, 64, 256);
    imagem(cores, 0x3900, 1, 0, 16, 16, 64);
    // ---- SIF e som
    volatile u32* p = SEM(pacote);
    p[2] = 0x80000002, p[3] = 0, p[4] = (u32)recebe;
    comando(0, 0, 0);
    p[2] = 0x80000002, p[3] = 1;
    comando(0, 0, 0);
    while (!(R32(0x1000E010) & 32)) {}
    *(volatile u32*)SEM(recebe) = 0, R32(0x1000E010) = 32;
    u32 buf, s = ligar(0x80000006, &buf);
    {
        const char* n = "cdrom0:\\SOM.IRX;1";
        char* d = (char*)envia + 8;
        for (int k = 0; k < 504; k++) ((char*)envia)[k] = 0;
        while (*n) *d++ = *n++;
        chamar(s, buf, 0, 504, 8);
        texto((s32)((volatile u32*)SEM(volta))[0] > 0 ? "som.irx certo\n" : "som.irx FALHOU\n");
    }
    // ---- controle (módulo novo): abre a porta 0 e lê a área que o IOP enche
    static u8 area[256] __attribute__((aligned(64)));
    s = ligar(0x80000100, &buf);
    envia[0] = 1, envia[1] = 0, envia[2] = 0, envia[3] = 0, envia[4] = (u32)area;
    chamar(s, buf, 1, 128, 128);
    // ---- VU1
    {
        u32* v = vifl[0];
        const u32 n = sizeof micro / 8;
        *v++ = 0, *v++ = 0x01000404, *v++ = 0x03000000, *v++ = 0x02000000 | 512;   // STCYCL, BASE, OFFSET
        *v++ = 0, *v++ = 0, *v++ = 0, *v++ = 0x4A000000 | n << 16;
        for (u32 k = 0; k < 2 * n; k++) *v++ = micro[k];
        while ((v - vifl[0]) & 3) *v++ = 0;
        FlushCache(0);
        R32(0x10009010) = (u32)vifl[0], R32(0x10009020) = (u32)(v - vifl[0]) / 4, R32(0x10009000) = 0x101;
        while (R32(0x10009000) & 0x100) {}
    }
    texto("quadros\n");
    u32 antes = 0;
    for (u32 q = 0;; q++) {
        const u32 tela = q & 1;   // desenha numa, mostra a outra
        g = gif;
        const int regs = 24;
        etiqueta(regs);
        reg(0x4C, (tela ? 140 : 0) | 10u << 16, 0);             // FRAME_1: 640*448*4 = 140 páginas
        reg(0x4E, 280 | 1u << 24, 0);                           // ZBUF_1, 24 bits
        reg(0x18, 1728 << 4, 1824 << 4);                        // XYOFFSET_1
        reg(0x40, 639u << 16, 447u << 16);                      // SCISSOR_1
        reg(0x47, 1u << 16 | 1u << 17, 0);                      // TEST_1: sempre passa
        reg(0x46, 1, 0), reg(0x1A, 1, 0), reg(0x3B, 0x80, 0), reg(0x42, 0x44, 0);
        reg(0x00, 6 | 1 << 3, 0), reg(0x01, 0x80402010, 0x3F800000);                                       // fundo
        reg(0x05, XY(0, 0), 0), reg(0x05, XY(640, 448), 0);
        reg(0x06, 0x3800 | 1u << 14 | 19u << 20 | 6u << 26 | 6u << 30, 6u >> 2 | 1u << 2 | 1u << 3 | 0x3900u << 5 | 1u << 29);   // TEX0_1
        reg(0x14, 0, 0), reg(0x08, 0, 0), reg(0x3F, 0, 0);
        reg(0x00, 6 | 1 << 4 | 1 << 8, 0), reg(0x01, 0x80808080, 0x3F800000);                              // faixa com a textura
        reg(0x03, 0, 0), reg(0x05, XY(0, 368), 0), reg(0x03, (640 * 16) | (64 * 16) << 16, 0), reg(0x05, XY(640, 432), 0);
        reg(0x47, 1u << 16 | 2u << 17, 0);                      // daqui em diante, o que está na frente
        mandar_gif(gif, regs + 1);

        // ---- o cubo pela VU1: matriz já com a perspectiva e o meio da tela
        const u32 a = q * 8, b = q * 5;
        const float sa = seno(a), ca = seno(a + 256), sb = seno(b), cb = seno(b + 256);
        const float m[4][3] = {{ca, sa * sb, -sa * cb}, {0, cb, sb}, {sa, -ca * sb, ca * cb}, {0, 0, 4}};
        u32* v = vifl[tela];
        u32* const ini = v;
        *v++ = 0, *v++ = 0, *v++ = 0, *v++ = 0x6C008000 | (6 + 72) << 16;   // UNPACK V4-32, no TOPS
        for (int k = 0; k < 4; k++) {
            const float w = m[k][2];
            *v++ = bits(m[k][0] * 500.f + w * 2048.f), *v++ = bits(m[k][1] * 460.f + w * 2048.f), *v++ = bits(k == 3 ? 200000.f : 0.f), *v++ = bits(w);
        }
        *v++ = 36, *v++ = 0, *v++ = 0, *v++ = 0;
        *v++ = 36 | 0x8000, *v++ = 1u << 14 | (3u | 1u << 3) << 15 | 2u << 28, *v++ = 0x51, *v++ = 0;
        for (int f = 0; f < 6; f++) {
            static const signed char canto[6][2] = {{-1, -1}, {1, -1}, {-1, 1}, {1, -1}, {1, 1}, {-1, 1}};
            for (int k = 0; k < 6; k++) {
                float c[3];
                c[f >> 1] = f & 1 ? 1.f : -1.f, c[((f >> 1) + 1) % 3] = canto[k][0], c[((f >> 1) + 2) % 3] = canto[k][1];
                for (int i = 0; i < 3; i++) *v++ = bits(c[i]);
                *v++ = bits(1.f);
                const u32 claro = canto[k][0] > 0 ? 255 : 96;
                *v++ = (f + 1) & 1 ? claro : 32, *v++ = (f + 1) & 2 ? claro : 32, *v++ = (f + 1) & 4 ? claro : 32, *v++ = 0x80;
            }
        }
        *v++ = 0x14000000, *v++ = 0x11000000, *v++ = 0, *v++ = 0x50000006;   // MSCAL, FLUSH; DIRECT pelo caminho 2
        g = v;
        etiqueta(5);
        reg(0x47, 1u << 16 | 1u << 17, 0), reg(0x00, 6 | 1 << 6, 0), reg(0x01, 0x40FFFFFF, 0x3F800000);
        reg(0x05, XY(32, 32), 0), reg(0x05, XY(224, 160), 0);
        FlushCache(0);
        R32(0x10009010) = (u32)ini, R32(0x10009020) = (u32)(g - ini) / 4, R32(0x10009000) = 0x101;
        while (R32(0x10009000) & 0x100) {}

        const u8* c = SEM(area);
        const u32 bt = (c[2] | (u32)c[3] << 8) ^ 0xFFFF;
        if (c[1] && bt != antes && bt != 0xFFFF) { texto("controle "); for (int k = 12; k >= 0; k -= 4) letra("0123456789abcdef"[bt >> k & 15]); letra('\n'); antes = bt; }
        R64(0x12001000) = 8;
        while (!(R32(0x12001000) & 8)) {}
        R64(0x12000090) = (tela ? 70u : 0u) | 10u << 9;
    }
}
