// RH-Emu — programa de teste do Dreamcast (Prompt 5 da v0.3), nosso, montado por tools/gerar-teste-dc.sh.
// Cenas sorteadas com o que o PowerVR2 faz, mais controle, VMU, som (com o ARM7), interrupção, relógio e leitura do disco.
// Escolher a cena: gatilho direito apertado e o número em A, B, X, Y, Start, Cima e Esquerda (bits 0 a 6).
// Gatilho esquerdo: som. Baixo: música do disco (CD-DA). O que a máquina respondeu fica em 0x8C200000.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
#define R32(a) (*(volatile u32*)(a))
#define R16(a) (*(volatile u16*)(a))
#define PVR(o) R32(0xA05F8000 + (o))
#define NOTA ((volatile u32*)0xAC200000)
enum { Quadros, Teclas, Eixos, Cena, Antes, Depois, Arm, DiscoPio, DiscoDma, Toc, Relogio, Unidade, Pronto, RegPio, RegDma, RegToc, RegErro, RegModo, RegEstado };

extern char tabela[];
__asm__(
    ".section .inicio,\"ax\"\n"
    "    mov.l 1f, r0\n    lds r0, fpscr\n    mov.l 2f, r15\n    mov.l 3f, r0\n    ldc r0, vbr\n    mov.l 4f, r0\n    jsr @r0\n    nop\n"
    "9:  bra 9b\n    nop\n    .align 2\n1:  .long 0x00040001\n2:  .long 0x8C00F000\n3:  .long tabela\n4:  .long principal\n"
    // A interrupção do vídeo: conta e reconhece.
    "    .align 8\n    .globl tabela\ntabela:\n    .space 0x600\n"
    "    mov.l r0, @-r15\n    mov.l r1, @-r15\n    mov.l 5f, r1\n    mov #8, r0\n    mov.l r0, @r1\n    mov.l @r1, r0\n    mov.l 6f, r1\n    mov.l @r1, r0\n    add #1, r0\n    mov.l r0, @r1\n"
    "    mov.l @r15+, r1\n    mov.l @r15+, r0\n    rte\n    nop\n    .align 2\n5:  .long 0xA05F6900\n6:  .long 0xAC200000\n    .text\n");

static u32 semente;
static u32 sorte(void) { semente = semente * 1103515245 + 12345; return semente >> 16 & 0x7FFF; }
static u32 ate(u32 n) { return sorte() * n >> 15; }
static float real(float a, float b) { return a + (b - a) * (float)(s32)sorte() * (1.0f / 32768.0f); }
static u32 bits(float f) { union { float f; u32 u; } x; x.f = f; return x.u; }

// ---------------------------------------------------------------- TA
static u32 fila[8], *const sq = (u32*)0xE0000000;
static u32 cano;
static void bloco(const u32* p) {
    u32* d = sq + (cano ^= 8);
    for (int k = 0; k < 8; k++) d[k] = p[k];
    __asm__ volatile("pref @%0" : : "r"(d));
}
static void par(u32 a, u32 b, u32 c, u32 d, u32 e, u32 f, u32 g, u32 h) {
    fila[0] = a, fila[1] = b, fila[2] = c, fila[3] = d, fila[4] = e, fila[5] = f, fila[6] = g, fila[7] = h;
    bloco(fila);
}
enum { Opaca, OpacaVol, Transp, TranspVol, Furada };
#define PCW(lista, x) (4u << 29 | (u32)(lista) << 24 | 1 << 23 | 2 << 18 | (x))
#define FIM (1u << 28)
static void fim_da_lista(void) { par(0, 0, 0, 0, 0, 0, 0, 0); }

#define TEX 0x400000
static u32 tw(u32 x, u32 y) { u32 r = 0; for (int k = 0; k < 10; k++) r |= (y >> k & 1) << 2 * k | (x >> k & 1) << (2 * k + 1); return r; }
static u32 desenho(u32 x, u32 y) { return ((x ^ y) & 8 ? 0x1F : 0) | (x >> 1 & 31) << 11 | (y >> 1 & 31) << 6; }
static void texturas(void) {
    volatile u16* t = (volatile u16*)(0xA4000000 + TEX);
    for (u32 y = 0; y < 64; y++) for (u32 x = 0; x < 64; x++) {
        const u32 k = tw(x, y), c = desenho(x, y), dx = x - 32, dy = y - 32, dentro = dx * dx + dy * dy < 700;
        t[k] = c;
        t[0x1000 + k] = (dentro ? 0x8000 : 0) | (c >> 1 & 0x7FE0) | (c & 31);
        t[0x2000 + k] = (dentro ? 0xF000 : (x & 15) << 12) | (x >> 2) << 8 | (y >> 2) << 4 | ((x + y) >> 3 & 15);
        t[0x3000 + k] = (x * 4) << 8 | (x & 1 ? y * 4 : 255 - y * 4);
        t[0x4000 + k] = ((x * 5 + y) & 63) << 8 | (y * 3 & 255);
    }
    for (u32 k = 0; k < 4096; k++) t[0x5000 + k] = k * 0x1357 ^ k >> 3;             // paleta de 4 bits, 128×128
    for (u32 k = 0; k < 2048; k++) t[0x6000 + k] = (k * 3 & 255) << 8 | (k >> 2 & 255);   // paleta de 8 bits, 64×64
    for (u32 k = 0; k < 1024; k++) t[0x7000 + k] = (k >> 2) * 0x0841 + (k & 3) * 0x1000;  // VQ: tabela e 64×64 índices
    for (u32 k = 0; k < 2048; k++) t[0x7400 + k] = (k & 255) << 8 | ((k * 5) >> 2 & 255);
    for (u32 k = 0; k < 6000; k++) t[0x8000 + k] = k < 3 ? 0xFFFF : k < 11 ? 0xF800 : k < 43 ? 0x07E0 : k < 171 ? 0x001F : k < 683 ? 0xFFE0 : k < 1366 ? 0xF81F : desenho(k & 63, k >> 6);
    for (u32 k = 0; k < 1024; k++) t[0xA000 + k] = 0x8000 | (k >> 2) * 0x0421 | (k & 1) << 14;   // VQ com mipmap, 64×64
    for (u32 k = 0; k < 700; k++) t[0xA400 + k] = k * 0x0103 + (k >> 5);
    for (u32 k = 0; k < 8192; k++) t[0xC000 + k] = desenho(k & 127, k >> 7);              // em linha, 128×64
    for (u32 k = 0; k < 6144; k++) t[0xE000 + k] = 0xF000 | ((k & 95) >> 2) << 8 | (k >> 9) << 4 | (k & 15);   // com passo de 96
    for (u32 y = 0; y < 32; y++) for (u32 x = 0; x < 128; x++) t[0x10000 + (x >> 5) * 1024 + tw(x & 31, y)] = desenho(x, y) ^ 0xFFFF;   // 128×32
    for (u32 k = 0; k < 1024; k++) PVR(0x1000 + 4 * k) = k * 0x9E3779B1u;
}
// tcw e tamanho de cada textura
static const u32 kTex[13][2] = {
    {1u << 27 | (TEX + 0x0000) >> 3, 3 << 3 | 3}, {0u << 27 | (TEX + 0x2000) >> 3, 3 << 3 | 3}, {2u << 27 | (TEX + 0x4000) >> 3, 3 << 3 | 3},
    {3u << 27 | (TEX + 0x6000) >> 3, 3 << 3 | 3}, {4u << 27 | (TEX + 0x8000) >> 3, 3 << 3 | 3}, {5u << 27 | (TEX + 0xA000) >> 3, 4 << 3 | 4},
    {6u << 27 | (TEX + 0xC000) >> 3, 3 << 3 | 3}, {1u << 30 | 1u << 27 | (TEX + 0xE000) >> 3, 4 << 3 | 4}, {1u << 31 | 1u << 27 | (TEX + 0x10000) >> 3, 3 << 3 | 3},
    {1u << 31 | 1u << 30 | (TEX + 0x14000) >> 3, 3 << 3 | 3}, {1u << 27 | 1 << 26 | (TEX + 0x18000) >> 3, 4 << 3 | 3},
    {2u << 27 | 3 << 25 | (TEX + 0x1C000) >> 3, 4 << 3 | 3}, {1u << 27 | (TEX + 0x20000) >> 3, 4 << 3 | 2},
};

static u32 cor(void) { return sorte() << 17 ^ sorte() << 8 ^ sorte(); }
static void vertice(u32 pcw, float x, float y, float z, float u, float v, u32 c, u32 o) { par(7u << 29 | pcw, bits(x), bits(y), bits(z), bits(u), bits(v), c, o); }

// Uma tira com a cor e a textura pedidas; o tipo do vértice sai do PCW.
static void tira(u32 pcw, u32 isp, u32 tsp, u32 tex, float cx, float cy, float tam, int n) {
    const u32 tipo = pcw >> 4 & 3, com = pcw >> 3 & 1, tcw = com ? kTex[tex][0] | (tex == 5 ? ate(64) << 21 : tex == 6 ? ate(4) << 25 : 0) : 0;
    if (com) tsp = (tsp & ~63u) | kTex[tex][1];
    if (tipo == 2) {
        const u32 longo = pcw & 4;
        par(pcw, isp, tsp, tcw, longo ? 0 : bits(1.0f), longo ? 0 : bits(real(0, 1)), longo ? 0 : bits(real(0, 1)), longo ? 0 : bits(real(0, 1)));
        if (longo) par(bits(1.0f), bits(real(0, 1)), bits(real(0, 1)), bits(real(0, 1)), bits(real(0, 1)), bits(real(0, 1)), bits(real(0, 1)), bits(real(0, 1)));
    } else par(pcw, isp, tsp, tcw, 0, 0, 0, 0);
    const float z0 = real(0.02f, 0.9f);
    for (int k = 0; k < n; k++) {
        const float x = cx + tam * (float)(k >> 1) + real(-8, 8), y = cy + (k & 1 ? tam : 0) + real(-8, 8), z = z0 * real(0.7f, 1.4f);
        const float u = (float)(k >> 1) * real(0.5f, 1.5f), v = k & 1 ? real(0.6f, 2.0f) : real(-0.5f, 0.2f);
        const u32 p = k == n - 1 ? FIM : 0;
        const u32 uv = bits(u) & 0xFFFF0000u, vv = bits(v) >> 16;
        if (tipo == 1) {
            if (com) {
                par(7u << 29 | p, bits(x), bits(y), bits(z), pcw & 1 ? uv | vv : bits(u), pcw & 1 ? 0 : bits(v), 0, 0);
                par(bits(real(0, 1.2f)), bits(real(0, 1)), bits(real(0, 1)), bits(real(-0.2f, 1)), bits(real(0, 1)), bits(real(0, 1)), bits(real(0, 1)), bits(real(0, 1)));
            } else par(7u << 29 | p, bits(x), bits(y), bits(z), bits(real(0, 1.2f)), bits(real(0, 1)), bits(real(0, 1)), bits(real(-0.2f, 1)));
        } else if (tipo >= 2) {
            if (com) par(7u << 29 | p, bits(x), bits(y), bits(z), pcw & 1 ? uv | vv : bits(u), pcw & 1 ? 0 : bits(v), bits(real(0, 1)), bits(real(0, 1)));
            else par(7u << 29 | p, bits(x), bits(y), bits(z), 0, 0, bits(real(0, 1)), 0);
        } else if (com) vertice(p, x, y, z, 0, 0, cor() | 0x60000000, cor()), (void)0;
        else par(7u << 29 | p, bits(x), bits(y), bits(z), 0, 0, cor() | 0x40000000, 0);
    }
}
static void tira_tex(u32 pcw, u32 isp, u32 tsp, u32 tex, float cx, float cy, float tam, int n) {   // cor empacotada
    const u32 tcw = kTex[tex][0] | (tex == 5 ? ate(64) << 21 : tex == 6 ? ate(4) << 25 : 0);
    const u32 vol = pcw & 0x40, t2 = ate(3);
    tsp = (tsp & ~63u) | kTex[tex][1];
    par(pcw | 8, isp, tsp, tcw, vol ? (tsp & ~63u) | kTex[t2][1] : 0, vol ? kTex[t2][0] : 0, 0, 0);
    const float z0 = real(0.02f, 0.9f);
    for (int k = 0; k < n; k++) {
        const float x = cx + tam * (float)(k >> 1) + real(-8, 8), y = cy + (k & 1 ? tam : 0) + real(-8, 8), z = z0 * real(0.7f, 1.4f);
        const float u = (float)(k >> 1) * real(0.5f, 1.5f), v = k & 1 ? real(0.6f, 2.0f) : real(-0.5f, 0.2f);
        const u32 p = 7u << 29 | (k == n - 1 ? FIM : 0), c = cor() | 0x60000000, o = cor();
        const u32 u16v = (bits(u) & 0xFFFF0000u) | bits(v) >> 16;
        if (pcw & 1) par(p, bits(x), bits(y), bits(z), u16v, 0, c, o);
        else vertice(k == n - 1 ? FIM : 0, x, y, z, u, v, c, o);
        if (vol) { if (pcw & 1) par(u16v, 0, cor() | 0x80000000, cor(), 0, 0, 0, 0); else par(bits(v), bits(u), cor() | 0x80000000, cor(), 0, 0, 0, 0); }
    }
}
// Um prisma fechado, como o volume de uma sombra.
static void volume(u32 lista, float x, float y, float l, int exclui) {
    const float za = 2.0f, zb = 0.001f;
    const float vx[4] = {x, x + l, x + l * 0.8f, x + l * 0.1f}, vy[4] = {y, y + l * 0.2f, y + l, y + l * 0.9f};
    u32 k = 0;
    const u32 n = 12;
    for (int f = 0; f < 6; f++) for (int m = 0; m < 2; m++, k++) {
        int i[3], j[3];
        if (f < 4) { const int a = f, b = (f + 1) & 3; if (!m) i[0] = a, j[0] = 0, i[1] = b, j[1] = 0, i[2] = a, j[2] = 1; else i[0] = b, j[0] = 0, i[1] = b, j[1] = 1, i[2] = a, j[2] = 1; }
        else { i[0] = 0, i[1] = m ? 2 : 1, i[2] = m ? 3 : 2; j[0] = j[1] = j[2] = f - 4; }
        if (k == 0) par(4u << 29 | lista << 24, 0, 0, 0, 0, 0, 0, 0);
        if (k == n - 1) par(4u << 29 | lista << 24 | 0x40, (exclui ? 2u : 1u) << 29, 0, 0, 0, 0, 0, 0);
        par(7u << 29 | FIM, bits(vx[i[0]]), bits(vy[i[0]]), bits(j[0] ? zb : za), bits(vx[i[1]]), bits(vy[i[1]]), bits(j[1] ? zb : za), bits(vx[i[2]]));
        par(bits(vy[i[2]]), bits(j[2] ? zb : za), 0, 0, 0, 0, 0, 0);
    }
}
static void figura(u32 lista, u32 tsp, u32 tex, float x, float y, float l, float a, float z) {   // sprite: retângulo
    par(5u << 29 | lista << 24 | 1 << 23 | 2 << 18 | 8 | 4 | 1, 4u << 29, (tsp & ~63u) | kTex[tex][1], kTex[tex][0], cor() | 0x80000000, cor(), 0, 0);
    par(7u << 29 | FIM, bits(x), bits(y), bits(z), bits(x + l), bits(y), bits(z), bits(x + l));
    par(bits(y + a), bits(z), bits(x), bits(y + a), 0, bits(0.0f), bits(1.0f) , bits(1.0f) | bits(1.0f) >> 16);
}
static void corte(u32 a, u32 b, u32 c, u32 d) { par(1u << 29, 0, 0, 0, a, b, c, d); }

// Memória de vídeo (endereços de 32 bits): a tela, até 640×480 de 32 bits, em 0; as texturas começam em 0x200000.
#define PARAM 0x160000
#define OPB 0x130000
#define REGIAO 0x12C000
#define FUNDO 0x1F6000
static void regioes(u32 listas, u32 ordem) {
    volatile u32* r = (volatile u32*)(0xA5000000 + REGIAO);
    for (u32 y = 0; y < 15; y++) for (u32 x = 0; x < 20; x++) {
        const u32 n = y * 20 + x;
        *r++ = (n == 299 ? 1u << 31 : 0) | ordem << 29 | y << 8 | x << 2;
        for (u32 l = 0; l < 5; l++) *r++ = listas >> l & 1 ? OPB + l * 300 * 64 + n * 64 : 0x80000000;
    }
}
static const u32 kBase = 6u << 29, kCor = 1 << 29 | 2 << 22, kMix = 4u << 29 | 5 << 26 | 2 << 22 | 1 << 20;   // comparar "maior ou igual"; mistura 1, 0; sem névoa; mistura pelo alfa

static void desenhar(u32 cena) {
#ifdef DUAS_TELAS   // pinta uma enquanto mostra a outra, como os jogos (16 bits por ponto)
    static u32 vez;
    const u32 tela = (vez++ & 1) * 0x96000;
#else
    const u32 tela = 0;
#endif
    const u32 tipo = cena - (cena * 171 >> 11) * 12;
    semente = cena * 7919 + 17;
    u32 fb = 1, larg = 640, volumes = 0x180, tex_ctl = 3, escala = 0x400, cfg = 0x00800408;
    PVR(0x0B0) = 0x00FF8040, PVR(0x0B4) = 0x002060FF, PVR(0x0B8) = 0xFF05, PVR(0x0BC) = 0xFFFFFFFF, PVR(0x0C0) = 0;
    PVR(0x108) = cena * 171 >> 11 & 3, PVR(0x11C) = 0x40;
    for (u32 k = 0; k < 128; k++) PVR(0x200 + 4 * k) = (k * 2) << 8 | (k * 2 + 1 > 255 ? 255 : k * 2 + 1);
    PVR(0x124) = OPB, PVR(0x128) = PARAM, PVR(0x12C) = PARAM, PVR(0x130) = 0x1F0000, PVR(0x13C) = 14 << 16 | 19, PVR(0x140) = 0x22222, PVR(0x164) = OPB + 5 * 300 * 64;
    PVR(0x144) = 0x80000000;
    (void)PVR(0x144);
    par(1u << 29, 0, 0, 0, 0, 0, 19, 14);
    u32 listas = 0, ordem = 0;
#define FECHAR(l) (fim_da_lista(), listas |= 1u << (l))
#define POR(n) for (u32 k = 0; k < (n); k++)
#define LUGAR real(-30, 520), real(-30, 380), real(40, 170), 3 + (int)ate(8)
    // O chão, sempre
    POR(8) tira(PCW(Opaca, 2), kBase, kCor, 0, (float)(s32)(k & 3) * 160, k & 4 ? 240 : 0, 160, 4);
    switch (tipo) {
        case 0: POR(24) tira(PCW(Opaca, ate(4) << 4 | (sorte() & 2)), (3 + ate(5)) << 29 | ate(4) << 27 | (ate(5) == 0) << 26, kCor | 1 << 20, 0, LUGAR); FECHAR(Opaca); break;
        case 1: POR(24) tira_tex(PCW(Opaca, 2 | (sorte() & 5)), kBase, kCor | ate(4) << 17 | ate(4) << 15 | ate(3) << 13 | ate(4) << 6 | (sorte() & 3) << 19, ate(5) == 4 ? 12 : ate(4), LUGAR); FECHAR(Opaca); break;
        case 2: tex_ctl = 3; POR(24) tira_tex(PCW(Opaca, 2 | (sorte() & 5)), kBase, kCor | ate(2) << 13 | ate(4) << 6 | (4 + ate(8)) << 8, 7 + ate(5), LUGAR); FECHAR(Opaca); break;
        case 3: POR(24) tira_tex(PCW(Opaca, 2 | (sorte() & 5)), kBase, kCor | ate(2) << 13 | ate(4) << 6 | 1 << 19, 5 + ate(2), LUGAR); FECHAR(Opaca); break;
        case 4: FECHAR(Opaca); POR(20) tira(PCW(Transp, ate(4) << 4 | 2), kBase, ate(8) << 29 | ate(8) << 26 | 2 << 22 | 1 << 20 | ate(2) << 21, 0, LUGAR); FECHAR(Transp); break;
        case 5:
            FECHAR(Opaca); POR(8) tira_tex(PCW(Transp, 2), kBase, kMix | 3 << 6 | ate(2) << 13, 1 + ate(2), LUGAR); FECHAR(Transp);
            POR(12) tira_tex(PCW(Furada, 2), kBase, kMix | 3 << 6 | ate(2) << 13, 1 + ate(2), LUGAR); FECHAR(Furada); break;
        case 6:
            volumes = cena & 1 ? 0x160 : 0x60;
            POR(14) tira_tex(PCW(Opaca, 2 | 0x80 | (volumes & 0x100 ? 0 : 0x40) | (sorte() & 5)), kBase, kCor | 1 << 6, ate(3), LUGAR);
            FECHAR(Opaca); POR(5) volume(OpacaVol, real(0, 450), real(0, 300), real(60, 260), ate(4) == 0); FECHAR(OpacaVol); break;
        case 7: POR(24) tira_tex(PCW(Opaca, 2 | 4 | (sorte() & 1)), kBase, (kCor ^ 2 << 22) | ate(4) << 22 | ate(4) << 6 | ate(2) << 13, k & 7 ? ate(3) : 4, LUGAR); FECHAR(Opaca); break;
        case 8:
            POR(12) figura(Opaca, kCor | ate(4) << 17 | 1 << 6 | ate(2) << 13, ate(3), real(0, 500), real(0, 380), real(20, 200), real(20, 160), real(0.1f, 1)); FECHAR(Opaca);
            POR(10) figura(Transp, kMix | 3 << 6 | ate(2) << 13, 1 + ate(2), real(0, 500), real(0, 380), real(20, 200), real(20, 160), real(0.1f, 1)); FECHAR(Transp); break;
        case 9:
            ordem = 1, cfg |= 1;
            POR(8) { corte(ate(10), ate(8), 10 + ate(10), 8 + ate(7)); tira(PCW(Opaca, 2 | (2 + ate(2)) << 16), kBase, kCor, 0, LUGAR); }
            FECHAR(Opaca); POR(14) tira(PCW(Transp, 2), 7u << 29 | 1 << 26, kMix, 0, LUGAR); FECHAR(Transp); break;
        case 10:
            volumes = 0x140;
            FECHAR(Opaca); POR(10) tira_tex(PCW(Transp, 2 | 0x80), kBase, kMix | 3 << 6, 1 + ate(2), LUGAR); FECHAR(Transp);
            POR(3) volume(TranspVol, real(0, 450), real(0, 300), real(60, 260), 0); FECHAR(TranspVol); break;
        default:
            fb = cena < 24 ? 1 | 8 : cena < 36 ? 0 : cena < 48 ? 4 : cena < 60 ? 6 : 1;
            POR(16) tira_tex(PCW(Opaca, 2), kBase, kCor | 1 << 6, ate(3), LUGAR); FECHAR(Opaca); break;
    }
    // As listas que ficaram sem nada não são fechadas: o console também não espera por elas.
    regioes(listas, ordem);
    volatile u32* f = (volatile u32*)(0xA5000000 + FUNDO);
    f[0] = kBase | 1 << 23 | 1 << 26, f[1] = kCor, f[2] = 0;
    for (u32 k = 0; k < 3; k++) f[3 + 4 * k] = bits(k == 1 ? 640.0f : 0), f[4 + 4 * k] = bits(k == 2 ? 480.0f : 0), f[5 + 4 * k] = bits(0.0001f), f[6 + 4 * k] = 0xFF204060 + (k == 2 ? 0x6000 : 0);
    const u32 bpp = (fb & 7) == 4 ? 3 : (fb & 7) == 6 ? 4 : 2;
    PVR(0x020) = PARAM, PVR(0x02C) = REGIAO, PVR(0x030) = 0x101, PVR(0x048) = fb, PVR(0x04C) = larg * bpp >> 3, PVR(0x060) = tela, PVR(0x064) = tela;
    PVR(0x068) = (larg - 1) << 16, PVR(0x06C) = 479 << 16, PVR(0x074) = volumes, PVR(0x078) = bits(1.0f), PVR(0x07C) = 0x0027DF77, PVR(0x080) = 7, PVR(0x084) = 0;
    PVR(0x088) = bits(0.0001f), PVR(0x08C) = (FUNDO - 0x100000) >> 2 << 3 | 1 << 24, PVR(0x098) = cfg, PVR(0x0E4) = tex_ctl, PVR(0x0F4) = escala;
    R32(0xA05F6900) = 7;
    PVR(0x014) = 0xFFFFFFFF;
    while (!(R32(0xA05F6900) & 4)) {}
    const u32 q = NOTA[Quadros];
    while (NOTA[Quadros] == q) {}
    PVR(0x050) = tela, PVR(0x054) = tela;
    PVR(0x05C) = 1 << 20 | 479 << 10 | ((larg * bpp >> 2) - 1);
    PVR(0x044) = 0x00800001 | (bpp == 3 ? 2 : bpp == 4 ? 3 : (fb & 7) == 0 ? 0 : 1) << 2;
}

// ---------------------------------------------------------------- maple
static u32 maple_[1200] __attribute__((aligned(32)));
#define LIVRE(p) ((volatile u32*)((u32)(p) | 0x20000000))
static volatile u32* maple(u32 dest, u32 cmd, const u32* d, u32 n) {
    volatile u32 *m = LIVRE(maple_), *r = LIVRE(maple_ + 512);
    m[0] = 1u << 31 | n, m[1] = (u32)r & 0x1FFFFFFF, m[2] = cmd | dest << 8 | n << 24;
    for (u32 k = 0; k < n; k++) m[3 + k] = d[k];
    r[0] = 0;
    R32(0xA05F6C8C) = 0x6155404F, R32(0xA05F6C10) = 0, R32(0xA05F6C80) = 0xC3500000, R32(0xA05F6C14) = 1, R32(0xA05F6C04) = (u32)m & 0x1FFFFFFF;
    R32(0xA05F6C18) = 1;
    while (R32(0xA05F6C18) & 1) {}
    return r;
}
static void vmu(void) {
    static u32 d[34];
    d[0] = 0x02000000, d[1] = 100u << 24;
    volatile u32* r = maple(1, 11, d, 2);
    NOTA[Antes] = (r[0] & 0xFF) == 8 ? r[3] : 0xFFFFFFFF;
    for (u32 f = 0; f < 4; f++) {
        d[1] = 100u << 24 | f << 8;
        for (u32 k = 0; k < 32; k++) d[2 + k] = 0x03020100u + 0x04040404u * k + 0x80808080u * f;
        maple(1, 12, d, 34);
    }
    d[1] = 100u << 24 | 4 << 8;
    maple(1, 13, d, 2);
    d[1] = 100u << 24;
    r = maple(1, 11, d, 2);
    u32 s = 0;
    for (u32 k = 0; k < 128; k++) s = s * 31 + r[3 + k];
    NOTA[Depois] = (r[0] & 0xFF) == 8 ? s : 0;
}

// ---------------------------------------------------------------- disco: as chamadas da BIOS
typedef int (*Bios)(u32, void*, u32, u32);
static int gd(u32 a, void* b, u32 f) { return (*(Bios*)0x8C0000BC)(a, b, 0, f); }
static int comando(u32 c, u32* p) {
    static u32 st[4];
    const int id = gd(c, p, 0);
    int r;
    do gd(0, 0, 2), r = gd((u32)id, st, 1); while (r == 1);
    return r;
}
// ---------------------------------------------------------------- o leitor pelos registradores, como os jogos de Windows CE (D-384)
#define LEITOR8(o) (*(volatile u8*)(0xA05F7000 + (o)))
#define LEITOR16 (*(volatile u16*)0xA05F7080)
#define EXTERNA (R32(0xA05F6904) & 1)
static int pedido(const u8* c, u32 dma) {   // manda um pacote e espera a interrupção do leitor
    while (LEITOR8(0x18) & 0x88) {}
    LEITOR8(0x84) = (u8)dma, LEITOR8(0x90) = 0, LEITOR8(0x94) = 0x80, LEITOR8(0x9C) = 0xA0;
    while ((LEITOR8(0x18) & 0x88) != 8) {}
    for (u32 k = 0; k < 12; k += 2) LEITOR16 = (u16)(c[k] | c[k + 1] << 8);
    if (dma) return 0;
    while (!EXTERNA) {}
    return LEITOR8(0x9C);
}
static u32 pela_porta(volatile u16* d) {   // tudo o que ele mandar; devolve os bytes
    u32 n = 0;
    for (u8 e = LEITOR8(0x18); e & 8; e = LEITOR8(0x9C)) {
        const u32 k = LEITOR8(0x90) | LEITOR8(0x94) << 8;
        for (u32 j = 0; j < k; j += 2) *d++ = LEITOR16;
        n += k;
        while (!EXTERNA) {}
    }
    LEITOR8(0x9C);
    return n;
}
static u32 soma(volatile u32* l, u32 n) { u32 s = 0; for (u32 k = 0; k < n; k++) s = s * 31 + l[k]; return s; }
static void leitor(u32 onde) {
    static u32 dados[1024] __attribute__((aligned(32)));
    volatile u32* l = LIVRE(dados);
    static u8 le[12] = {0x30, 0x20, 0, 0, 0, 0, 0, 0, 0, 0, 2};
    le[2] = (u8)(onde >> 16), le[3] = (u8)(onde >> 8), le[4] = (u8)onde;
    pedido(le, 0);
    NOTA[RegPio] = pela_porta((volatile u16*)l) == 4096 ? soma(l, 1024) : 0xFFFFFFFF;
    for (u32 k = 0; k < 1024; k++) l[k] = 0;
    R32(0xA05F6900) = 0x4000;
    R32(0xA05F7404) = (u32)dados & 0x1FFFFFFF, R32(0xA05F7408) = 4096, R32(0xA05F740C) = 1, R32(0xA05F7414) = 1;
    pedido(le, 1);
    R32(0xA05F7418) = 1;
    while (!(R32(0xA05F6900) & 0x4000)) {}
    NOTA[RegDma] = R32(0xA05F74F8) == 4096 && !R32(0xA05F7418) && EXTERNA && !(LEITOR8(0x9C) & 0x89) && !EXTERNA ? soma(l, 1024) : 0xFFFFFFFF;
    static const u8 toc[12] = {0x14, 1, 0, 408 >> 8, 408 & 255};
    pedido(toc, 0);
    NOTA[RegToc] = pela_porta((volatile u16*)l) == 408 ? l[2] : 0;
    static const u8 ruim[12] = {0x7F}, motivo[12] = {0x13, 0, 0, 0, 10};
    const u32 e = (u32)pedido(ruim, 0) & 1;
    pedido(motivo, 0);
    pela_porta((volatile u16*)l);
    NOTA[RegErro] = e << 16 | (l[0] >> 16 & 15) << 8 | (l[2] & 0xFF);
    static const u8 poe[12] = {0x12, 0, 0, 0, 10}, tira[12] = {0x11, 0, 4, 0, 6};
    pedido(poe, 0);
    for (u32 k = 0; k < 5; k++) LEITOR16 = (u16)(0x1111 * k);
    while (!EXTERNA) {}
    LEITOR8(0x9C);
    pedido(tira, 0);
    pela_porta((volatile u16*)l);
    NOTA[RegModo] = l[0];
    static const u8 est[12] = {0x10, 0, 0, 0, 10};
    pedido(est, 0);
    pela_porta((volatile u16*)l);
    NOTA[RegEstado] = l[0];
}
static void disco(void) {
    static u32 p[4], toc[102], un[2];
    static u32 dados[1024] __attribute__((aligned(32)));
    gd(0, 0, 3);
    comando(24, p);
    gd((u32)un, 0, 4);
    NOTA[Unidade] = un[0] | un[1] << 8;
    const u32 onde = R32(0x8C008100);   // o teste escreve aqui o setor do arquivo
    volatile u32* l = LIVRE(dados);
    for (u32 v = 0; v < 2; v++) {
        for (u32 k = 0; k < 1024; k++) l[k] = 0;
        p[0] = onde, p[1] = 2, p[2] = v ? (u32)dados & 0x1FFFFFFF : (u32)l, p[3] = 0;
        const int r = comando(v ? 17 : 16, p);
        u32 s = 0;
        for (u32 k = 0; k < 1024; k++) s = s * 31 + l[k];
        NOTA[DiscoPio + v] = r == 2 ? s : 0xFFFFFFFF;
    }
    p[0] = 1, p[1] = (u32)toc;
    if (comando(19, p) == 2) NOTA[Toc] = toc[2];
    leitor(onde);
}

// ---------------------------------------------------------------- som
#define SOM ((volatile u32*)0xA0800000)
#define AICA(o) R32(0xA0700000 + (o))
static const u32 kArm[5] = {0xE3A00A02, 0xE3A01000, 0xE2811001, 0xE5801000, 0xEAFFFFFC};   // conta em 0x2000
static void som_pronto(void) {
    AICA(0x2C00) = 1;
    for (u32 k = 0; k < 5; k++) SOM[k] = kArm[k];
    SOM[0x2000 >> 2] = 0;
    for (u32 k = 0; k < 25; k++) SOM[0x3000 / 4 + k] = k < 12 ? 0x50505050 : k == 12 ? 0xB0B05050 : 0xB0B0B0B0;   // 8 bits, 100 amostras
    for (u32 k = 0; k < 25; k++) SOM[0x4000 / 4 + k] = k < 12 ? 0x50005000 : k == 12 ? 0xB0005000 : 0xB000B000;   // 16 bits, 50 amostras
    AICA(0x2800) = 0xF;
    AICA(0x2C00) = 0;
}
static void voz(u32 n, u32 controle, u32 onde, u32 fim, u32 lado) {
    const u32 b = n * 128;
    AICA(b + 4) = onde, AICA(b + 8) = 0, AICA(b + 12) = fim, AICA(b + 16) = 0x1F, AICA(b + 20) = 0x1F, AICA(b + 24) = 0, AICA(b + 28) = 0;
    AICA(b + 36) = 0xF00 | lado, AICA(b + 40) = 0x24;
    AICA(b) = 0xC200 | controle;
}

void principal(void) {
    for (u32 k = 0; k < 64; k++) NOTA[k] = 0;
    R32(0xFF000038) = 0x10, R32(0xFF00003C) = 0x10;   // as filas de escrita apontam para o TA
    // Vídeo VGA de 640×480
    PVR(0x008) = 0;
    PVR(0x0E8) = 0x00160008, PVR(0x0D0) = 0x100, PVR(0x0D4) = 0x007E0345, PVR(0x0D8) = 0x020C0359, PVR(0x0DC) = 0x00280208, PVR(0x0E0) = 0x03F1933F;
    PVR(0x0EC) = 0xA8, PVR(0x0F0) = 0x00280028, PVR(0x0C8) = 0x03450000, PVR(0x0CC) = 0x00150208, PVR(0x040) = 0, PVR(0x0E8) = 0x00160000;
    R32(0xA05F6910) = R32(0xA05F6920) = 0, R32(0xA05F6930) = 8, R32(0xA05F6900) = 0xFFFFFFFF;
    __asm__ volatile("stc sr, r0\n and %0, r0\n or %1, r0\n ldc r0, sr" : : "r"(0xEFFFFF0F), "r"(0) : "r0");
    texturas();
    som_pronto();
    vmu();
    if (R32(0x8C008000) == 0x41474553) disco();
    R16(0xFFD80010) = 0, R32(0xFFD80008) = 0xFFFFFFFF, R32(0xFFD8000C) = 0xFFFFFFFF, *(volatile u8*)0xFFD80004 = 1;   // TMU0 a 12,5 MHz
    u32 cena = 0, tocando = 0, musica = 0;
    desenhar(0);
    NOTA[Pronto] = 1;
#ifdef DUAS_TELAS
    for (;;) desenhar((cena += 12) % 24);
#endif
    for (;;) {
        const u32 q = NOTA[Quadros];
        while (NOTA[Quadros] == q) {}
        NOTA[Relogio] = 0xFFFFFFFF - R32(0xFFD8000C);
        const u32 f = 0x01000000;
        volatile u32* r = maple(0x20, 9, &f, 1);
        if ((r[0] & 0xFF) != 8) continue;
        const u32 b = ~r[2] & 0xFFFF, e = r[2] >> 16, x = r[3];
        NOTA[Teclas] = b, NOTA[Eixos] = e | x << 16, NOTA[Arm] = SOM[0x2000 >> 2];
        if ((e & 0xFF) > 128) {
            const u32 n = (b >> 2 & 1) | (b >> 1 & 1) << 1 | (b >> 10 & 1) << 2 | (b >> 9 & 1) << 3 | (b >> 3 & 1) << 4 | (b >> 4 & 1) << 5 | (b >> 6 & 1) << 6;
            if (n < 72) desenhar(cena = n);
        }
        NOTA[Cena] = cena;
        const u32 quer = (e >> 8 & 0xFF) > 128;
        if (quer && !tocando) voz(0, 1 << 7, 0x3000, 100, 0x1F), voz(1, 0, 0x4000, 50, 0xF);
        if (!quer && tocando) AICA(0) = 0x8000, AICA(128) = 0;
        tocando = quer;
        if (R32(0x8C008000) == 0x41474553) {
            const u32 m = b >> 5 & 1;
            static u32 p[4];
            if (m && !musica) AICA(0x2040) = 0xF1F, AICA(0x2044) = 0xF0F, p[0] = 2, p[1] = 2, p[2] = 15, comando(20, p);
            if (!m && musica) comando(22, p);
            musica = m;
        }
    }
}
