// RH-Emu — programa de teste do Saturn (Prompt 5 da v0.3), nosso, montado por tools/gerar-teste-sat.sh. Entra pelo disco, como um jogo.
// Cenas sorteadas com o que o VDP1 e o VDP2 fazem, mais controle, save, som (com o 68000), segundo SH-2, DSP do SCU, relógio e CD.
// Escolher a cena: R apertado e o número em A, B, X, Y, Start, Cima e Esquerda (bits 0 a 6). O disco também pode trazer uma.
// L: som. Baixo: música do disco (CD-DA). O que a máquina respondeu fica em 0x060F0000.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
#define R32(a) (*(volatile u32*)(a))
#define R16(a) (*(volatile u16*)(a))
#define R8(a) (*(volatile u8*)(a))
#define NOTA ((volatile u32*)0x260F0000)
#define V2 0x25E00000u
#define V1 0x25C00000u
enum { Quadros, Teclas, Eixos, Cena, Antes, Depois, Arm, DiscoPio, DiscoDma, Toc, Relogio, Unidade, Escravo, Dsp, Linhas, Horas, Pronto };

extern void principal(void);
__asm__(".section .inicio,\"ax\"\n    mov.l 1f, r15\n    mov.l 2f, r0\n    jmp @r0\n    nop\n    .align 2\n1:  .long 0x060E0000\n2:  .long _principal\n    .text\n");

static u32 semente;
static u32 sorte(void) { semente = semente * 1103515245 + 12345; return semente >> 16 & 0x7FFF; }
static u32 ate(u32 n) { return sorte() * n >> 15; }
static u32 p32(void) { return sorte() << 17 ^ sorte() << 8 ^ sorte(); }

// ---------------------------------------------------------------- SCU
static void copia_dma(u32 de, u32 para, u32 n, u32 passo) {   // nível 0, na hora
    R32(0x25FE0000) = de, R32(0x25FE0004) = para, R32(0x25FE0008) = n, R32(0x25FE000C) = passo, R32(0x25FE0014) = 7;
    R32(0x25FE0010) = 0x101;
    while (R32(0x25FE007C) & 0x10) {}
}
// Soma de quatro produtos no DSP do SCU.
static u32 dsp(void) {
    static const u32 p[] = {
        1u << 12 | 0xC00, 1u << 12 | 0xD00, 1u << 12 | 0xE00,                          // CT0 = CT1 = CT2 = 0
        1u << 25 | 4u << 20 | 1u << 19 | 5u << 14 | 1u << 17,                          // MOV MC0,X  MOV MC1,Y  CLR A
        2u << 23 | 1u << 25 | 4u << 20 | 1u << 19 | 5u << 14,                          // MOV MUL,P
        6u << 26 | 2u << 23 | 1u << 25 | 4u << 20 | 1u << 19 | 5u << 14 | 2u << 17,    // AD2  MOV ALU,A
        6u << 26 | 2u << 23 | 1u << 25 | 4u << 20 | 1u << 19 | 5u << 14 | 2u << 17,
        6u << 26 | 2u << 23 | 2u << 17, 6u << 26 | 2u << 17 | 3u << 12 | 2u << 8 | 9,  // e a soma para MC2
        0xF0000000u};
    R32(0x25FE0080) = 0x8000;
    for (u32 k = 0; k < sizeof p / 4; k++) R32(0x25FE0084) = p[k];
    R32(0x25FE0088) = 0;
    for (u32 k = 0; k < 4; k++) R32(0x25FE008C) = 1000 * k + 7;
    R32(0x25FE0088) = 0x40;
    for (u32 k = 0; k < 4; k++) R32(0x25FE008C) = k & 1 ? -(33 * k) : 500 + k;
    R32(0x25FE0080) = 0x18000;
    while (R32(0x25FE0080) & 0x10000) {}
    R32(0x25FE0088) = 0x80;
    return R32(0x25FE008C);
}

// ---------------------------------------------------------------- CD
#define HIRQ R16(0x25890008)
#define CR(n) R16(0x25890018 + 4 * (n))
static u16 resp[4];
static void cd(u32 a, u32 b, u32 c, u32 d) {
    HIRQ = (u16)~1u;
    CR(0) = a, CR(1) = b, CR(2) = c, CR(3) = d;
    while (!(HIRQ & 1)) {}
    for (int k = 0; k < 4; k++) resp[k] = CR(k);
}
static void ler(u32 fad, u32 n, u32 para, int dma) {
    cd(0x48FC, 0, 0, 0), cd(0x6000, 0, 0, 0), cd(0x3000, 0, 0, 0);
    cd(0x1080 | fad >> 16, fad & 0xFFFF, 0x0080 | n >> 16, n);
    do cd(0x5100, 0, 0, 0); while (resp[3] < n);
    cd(0x6300, 0, 0, n);
    while (!(HIRQ & 2)) {}
    if (dma) copia_dma(0x25818000, para, n * 2048, 2);
    else for (u32 k = 0; k < n * 512; k++, para += 4) R32(para) = R32(0x25818000);
    cd(0x0600, 0, 0, 0);
}
static u32 conta(u32 a, u32 n) { u32 s = 0; for (; n; n -= 4, a += 4) s = s * 31 + R32(a); return s; }
static u32 toc(u32 faixa) {
    u32 v = 0;
    cd(0x0200, 0, 0, 0);
    while (!(HIRQ & 2)) {}
    for (u32 k = 0; k < 102; k++) { const u32 x = R32(0x25818000); if (k == faixa - 1) v = x; }
    cd(0x0600, 0, 0, 0);
    return v;
}
static void disco(void) {
    const u32 fad = R32(0x26002104);
    if (!fad) return;
    cd(0, 0, 0, 0), NOTA[Unidade] = (u32)resp[0] << 16 | resp[1];
    ler(fad, 2, 0x26080000, 0), NOTA[DiscoPio] = conta(0x26080000, 4096);
    ler(fad, 2, 0x26090000, 1), NOTA[DiscoDma] = conta(0x26090000, 4096);
    NOTA[Toc] = toc(2);
}

// ---------------------------------------------------------------- som
#define SLOT(n, k) R16(0x25B00000 + (n) * 0x20 + (k) * 2)
static void smpc(u8 c) { while (R8(0x20100063) & 1) {} R8(0x20100063) = 1, R8(0x2010001F) = c; while (R8(0x20100063) & 1) {} }
static int seno(int k, int n) {   // de -127 a 127, por parábolas
    const int m = n / 2, x = k % m, v = 4 * 127 * x * (m - x) / (m * m);
    return k < m ? v : -v;
}
static void som_partida(void) {
    smpc(7);
    R16(0x25B00400) = 0x020F;
    for (u32 k = 0; k < 0x400; k += 2) R16(0x25B00000 + k) = 0;
    for (u32 k = 0; k < 100; k += 2) R16(0x25A02000 + k) = (seno(k, 100) & 255) << 8 | (seno(k + 1, 100) & 255);
    for (u32 k = 0; k < 50; k++) R16(0x25A03000 + 2 * k) = seno(k, 50) * 200;
    static const u16 v[8] = {0, 0x8000, 0, 0x1000, 0, 0x1000, 0, 0x1000};
    for (u32 k = 0; k < 8; k++) R16(0x25A00000 + 2 * k) = v[k];
    R32(0x25A00700) = 0;
    R16(0x25A01000) = 0x52B8, R16(0x25A01002) = 0x0700, R16(0x25A01004) = 0x60FA;   // addq.l #1,($700).w ; bra
    smpc(6);
    for (int k = 0; k < 2; k++) {
        SLOT(k, 0) = k ? 0 : 0x10, SLOT(k, 1) = k ? 0x3000 : 0x2000, SLOT(k, 2) = 0, SLOT(k, 3) = k ? 50 : 100;
        SLOT(k, 4) = 0x1F, SLOT(k, 5) = 0x1F, SLOT(k, 6) = 0x10, SLOT(k, 8) = 0, SLOT(k, 11) = 5u << 13 | (k ? 0x0F : 0x1F) << 8;
        SLOT(16 + k, 11) = 7u << 5 | (k ? 0x0F : 0x1F);      // a música do disco
    }
}
static void tocar(int liga) {
    for (int k = 0; k < 2; k++) SLOT(k, 0) = 0x20 | (k ? 0 : 0x10) | (liga ? 0x800 : 0) | (k ? 0x1000 : 0);
}

// ---------------------------------------------------------------- as memórias do vídeo
// VDP2: A0 = tabelas de desenhos; A1 e B0 = desenhos; B1 = rolagem, janelas, rotação e coeficientes.
static void memorias(void) {
    for (u32 o = 0; o < 0x10000; o += 4) {   // duas palavras; as duas primeiras páginas só usam A1
        const u32 n = o < 0x8000 ? 0x1000 + ate(0x1000) : 0x1000 + ate(0x2000);
        R32(V2 + o) = (sorte() & 3) << 30 | (sorte() & 3) << 28 | ate(128) << 16 | (n & ~1u);
    }
    for (u32 o = 0x10000; o < 0x20000; o += 2) R16(V2 + o) = p32();
    for (u32 o = 0x20000; o < 0x60000; o += 32) {   // desenhos de 8×8: círculos, listras, cheios e vazios
        const u32 t = ate(8), a = p32(), b = p32();
        for (u32 y = 0; y < 8; y++) {
            u32 w = 0;
            for (u32 x = 0; x < 8; x++) {
                const u32 d = (2 * x - 7) * (2 * x - 7) + (2 * y - 7) * (2 * y - 7);
                w = w << 4 | (t == 0 ? 0 : t < 3 ? (d < 50 ? (a >> x & 15) : 0) : t < 5 ? (x + y + a) & 15 : t == 5 ? (a >> (y & 7) & 15) | 8 : t == 6 ? (d & 8 ? b & 15 : 0) : p32() & 15);
            }
            R32(V2 + o + 4 * y) = w;
        }
    }
    for (u32 o = 0x5C000; o < 0x60000; o += 4) R32(V2 + o) = (sorte() & 3) << 30 | (sorte() & 3) << 28 | ate(128) << 16 | (0x2000 + (ate(0xE00) & ~1u));
    for (u32 k = 0; k < 0x400; k++) R32(V2 + 0x60000 + 4 * k) = ((k * 5 & 31) + ate(4)) << 16 | (p32() & 0xFF00);       // rolagem por coluna
    for (u32 k = 0; k < 0x600; k++) R32(V2 + 0x61000 + 4 * k) = k % 3 == 2 ? 0xC000 + ate(0x8000) : (ate(12) + (k & 15)) << 16 | (p32() & 0xFF00);
    for (u32 k = 0; k < 0x200; k++) { const u32 l = 40 + (k & 63); R32(V2 + 0x63000 + 4 * k) = k & 32 ? 0xFFFF0000u : l << 17 | (400 - 2 * l + (k & 7)); }
    for (u32 k = 0; k < 0x200; k++) R16(V2 + 0x64000 + 2 * k) = (k >> 3 & 31) << 10 | (k & 31) << 5 | (31 - (k >> 4 & 31));
    for (u32 k = 0; k < 0x200; k++) R16(V2 + 0x64800 + 2 * k) = ate(0x800);
    for (u32 k = 0; k < 0x2000; k++) R32(V2 + 0x68000 + 4 * k) = (ate(40) ? 0 : 0x80000000u) | ate(128) << 24 | (0x8000 + (k & 0x3FF) * 0x60 + ate(64));
    // VDP1: Gouraud em 0x8000, tabelas de cores em 0x9000 e texturas de 0x10000 em diante
    for (u32 k = 0; k < 0x800; k++) R16(V1 + 0x8000 + 2 * k) = p32();
    for (u32 k = 0; k < 0x800; k++) R16(V1 + 0x9000 + 2 * k) = p32() | (k & 3 ? 0x8000 : 0);
    for (u32 o = 0x10000; o < 0x80000; o += 128) {
        const u32 t = ate(5), a = p32(), b = p32();
        for (u32 k = 0; k < 128; k += 4) R32(V1 + o + k) = t == 0 ? p32() & 0x7F7F7F7F : t == 1 ? a : t == 2 ? 0x80008000u | ((k * 0x421) & 0x7FFF) << 16 | (a & 0x7FFF)
                                                          : t == 3 ? (k & 8 ? a & 0x77777777 : b & 0x66666666) : (k & 64 ? p32() & 0x37373737 : 0x11223344 + k * 0x01010101);
    }
}

// ---------------------------------------------------------------- as cenas
static u16 r[0x90];
#define REG(o) r[(o) >> 1]
static u32 fim1;
static void comando(u32 tipo, u32 modo, u32 cor, u32 tex, u32 tam, const s32* p, u32 g) {
    const u32 o = V1 + fim1;
    R16(o) = tipo, R16(o + 2) = 0, R16(o + 4) = modo, R16(o + 6) = cor, R16(o + 8) = tex, R16(o + 10) = tam;
    for (int k = 0; k < 8; k++) R16(o + 12 + 2 * k) = p[k];
    R16(o + 28) = g;
    fim1 += 32;
}
static s32 entre(s32 a, s32 b) { return a + (s32)ate(b - a + 1); }
static void sprites(int n, int larg, int alt, int oito, int foco) {
    s32 p[8] = {0, 0, 0, 0, larg - 1, alt - 1, 0, 0};
    fim1 = 0;
    comando(9, 0, 0, 0, 0, p, 0);
    p[0] = larg / 4, p[1] = alt / 4, p[4] = larg * 3 / 4, p[5] = alt * 3 / 4, comando(8, 0, 0, 0, 0, p, 0);
    p[0] = foco ? (s32)ate(20) : 0, p[1] = foco ? (s32)ate(20) : 0, comando(10, 0, 0, 0, 0, p, 0);
    for (int k = 0; k < n; k++) {
        static const u8 tipos[10] = {0, 0, 1, 1, 2, 2, 2, 4, 5, 6};
        const u32 t = tipos[ate(10)], cm = oito ? ate(5) : ate(6), w = 1 + ate(8), h = 8 + ate(56), v = (0x2000 + ate(0xD000)) & ~15u;
        const s32 cx = entre(-10, larg - 20), cy = entre(-10, alt - 20), s = 12 + (s32)ate(foco ? 60 : 40);
        u32 modo = cm << 3 | (ate(3) ? 0x80 : 0), cor = cm == 1 && t < 4 ? (0x9000 + ate(128) * 32) >> 3 : p32() & 0xFFFF;
        if (foco) {
            modo |= (oito ? 0 : (ate(2) ? 0 : ate(4)) | (ate(3) ? 0 : 4)) | (ate(4) ? 0 : 0x40) | (ate(5) ? 0 : 0x100) | (ate(4) ? 0 : ate(2) ? 0x400 : 0x600) | (ate(4) ? 0 : 0x1000);
            if (!oito && !ate(12)) modo |= 0x8000;
            if (modo & 4 || modo & 3) cor |= 0x8000;
        }
        if (t >= 4) modo = (modo & ~0x38) | 0xC0;
        p[0] = cx, p[1] = cy;
        u32 zp = 0;
        if (t == 1) {
            if (ate(2)) zp = (4 * (1 + ate(3)) + 1 + ate(3)) << 8, p[2] = s, p[3] = 8 + ate(70);
            else p[4] = cx + s, p[5] = cy + 8 + ate(70);
            if (zp) p[0] = cx + 30, p[1] = cy + 30;
        } else {
            p[2] = cx + s + entre(-10, 10), p[3] = cy + entre(-10, 10), p[4] = cx + s + entre(-10, 10), p[5] = cy + s + entre(-10, 10), p[6] = cx + entre(-10, 10), p[7] = cy + s + entre(-10, 10);
        }
        comando(t | zp | ate(4) << 4, modo, cor, v, w << 8 | h, p, 0x1000 + ate(0x1E0));
    }
    R16(V1 + fim1) = 0x8000;
}
static void ciclos(const u16* c) { for (int k = 0; k < 8; k++) REG(0x10 + 2 * k) = c[k]; }
static const u16 kNormal[8] = {0x0123, 0xFFFF, 0x5567, 0x4467, 0x5567, 0x4467, 0xCDFF, 0xFFFF};   // A0: nomes; A1 e B0: desenhos de até 8 bits
static const u16 kFundo[8] = {0x0123, 0xFFFF, 0x4445, 0x4567, 0x4445, 0x4567, 0xCDFF, 0xFFFF};    // NBG0 com 4 leituras
static const u16 kAlta[8] = {0x01FF, 0xFFFF, 0xF45F, 0xFFFF, 0xF45F, 0xFFFF, 0xFFFF, 0xFFFF};
static const u16 kGiro[8] = {0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0441, 0xFFF5, 0xFFFF, 0xFFFF};     // B0: nomes e desenhos do NBG0 e do NBG1

// Um fundo de desenhos: tamanho do desenho, formato dos nomes, planos e mapa.
static void fundo(int n, u32 cor, int dois, int uma) {
    if (n == 0) REG(0x28) |= cor << 4 | dois; else if (n == 1) REG(0x28) |= cor << 12 | dois << 8; else REG(0x2A) |= n == 2 ? cor << 1 | dois : cor << 5 | dois << 4;
    REG(0x30 + 2 * n) = uma ? 0x8000 | ate(2) << 14 | ate(4) << 8 | ate(8) << 5 | (4 + ate(8)) : 0;
    const u32 pl = "\0\1\3\0"[ate(4)];
    REG(0x3A) |= pl << 2 * n;
    for (int k = 0; k < 2; k++) {
        u32 m[2];
        for (int j = 0; j < 2; j++) m[j] = dois ? (uma ? 32 + ate(32) : ate(16)) : uma ? 8 + ate(8) : ate(4);
        REG(0x40 + 4 * n + 2 * k) = m[0] | m[1] << 8;
    }
    REG(0x20) |= 1 << n;
    if (n < 2) {
        REG(0x70 + 16 * n) = ate(0x400), REG(0x72 + 16 * n) = p32() & 0xFF00, REG(0x74 + 16 * n) = ate(0x400), REG(0x76 + 16 * n) = p32() & 0xFF00;
        REG(0x78 + 16 * n) = REG(0x7C + 16 * n) = 1;
    } else REG(0x90 + 4 * (n - 2)) = ate(0x400), REG(0x92 + 4 * (n - 2)) = ate(0x400);
}
static void zoom(int n) { REG(0x78 + 16 * n) = 0, REG(0x7A + 16 * n) = 0x3000 + (ate(0xD0) << 8), REG(0x7C + 16 * n) = ate(3), REG(0x7E + 16 * n) = 0x2000 + (ate(0xE0) << 8); }
static void linhas(int n, u32 oq, u32 cada) {   // oq: 1 = coluna, 2 = X, 4 = Y, 8 = ampliação
    REG(0x9A) |= (oq | cada << 4) << 8 * n;
    REG(0xA0 + 4 * n) = 3, REG(0xA2 + 4 * n) = 0x0800 + 0x400 * n;
    REG(0x9C) = 3, REG(0x9E) = 0;
}
static void prioridades(void) {
    for (u32 o = 0xF0; o <= 0xFA; o += 2) REG(o) = (1 + ate(7)) << 8 | (1 + ate(7));
    REG(0xFC) = 1 + ate(7);
}
static void contas(void) {   // mistura de cores
    for (u32 o = 0x100; o <= 0x10E; o += 2) REG(o) = ate(32) << 8 | ate(32);
    REG(0xEC) = ate(128) | ate(2) << 8 | ate(2) << 9;
    REG(0xE0) |= ate(8) << 8 | ate(4) << 12;
}
static void janelas(int larg, int alt) {
    const int h = larg > 400 ? 1 : 2;
    for (int k = 0; k < 2; k++) {
        const u32 x = ate(larg / 2), y = ate(alt / 2);
        REG(0xC0 + 8 * k) = x * h, REG(0xC2 + 8 * k) = y, REG(0xC4 + 8 * k) = (x + 20 + ate(larg / 2 - 24)) * h, REG(0xC6 + 8 * k) = y + 20 + ate(alt / 2 - 24);
        if (!ate(3)) REG(0xD8 + 4 * k) = 0x8003, REG(0xDA + 4 * k) = 0x1800 + (u32)k * 0x20;
    }
    for (u32 o = 0xD0; o <= 0xD6; o += 2) REG(o) = (p32() & 0x8F8F) | (ate(2) ? 0x20 : 0) | (ate(2) ? 0x2000 : 0);
}
static void s16_16(u32 o, s32 v) { R32(o) = (u32)v; }
static void giro(int coef, int pontos) {   // as duas tabelas de rotação, em 0x65000
    for (int k = 0; k < 2; k++) {
        const u32 t = V2 + 0x65000 + 0x80 * k;
        static const short co[4] = {0x400, 0x376, 0x2D4, 0x100}, se[4] = {0, 0x200, 0x2D4, 0x3E0};   // em 1/1024
        const int a = ate(4), z = 0x30 + ate(0x40);
        const s32 c = co[a] * z, s = se[a] * z;
        s16_16(t + 0x00, entre(-100, 0) * 65536), s16_16(t + 0x04, entre(-100, 0) * 65536), s16_16(t + 0x08, 0);
        s16_16(t + 0x0C, coef ? 0 : entre(-8, 8) * 0x800), s16_16(t + 0x10, 0x10000), s16_16(t + 0x14, 0x10000), s16_16(t + 0x18, entre(-8, 8) * 0x800);
        const s32 m[6] = {c, -s, entre(-9, 9) * 0x100, s, c, entre(-9, 9) * 0x100};
        for (int j = 0; j < 6; j++) s16_16(t + 0x1C + 4 * j, m[j] & ~63);
        R16(t + 0x34) = 160, R16(t + 0x36) = 112, R16(t + 0x38) = ate(100), R16(t + 0x3A) = 0;
        R16(t + 0x3C) = ate(200), R16(t + 0x3E) = ate(200), R16(t + 0x40) = 0, R16(t + 0x42) = 0;
        s16_16(t + 0x44, ate(500) << 16), s16_16(t + 0x48, ate(500) << 16), s16_16(t + 0x4C, 0x10000 + ate(8) * 0x1000), s16_16(t + 0x50, 0x10000 + ate(8) * 0x1000);
        // coeficientes em 0x68000, de duas palavras: 0x1A000 = 1 × 0x10000 + 0xA000
        R32(t + 0x54) = (0xA000 + ate(256)) << 16, s16_16(t + 0x58, pontos ? 0x80000 : 0x10000), s16_16(t + 0x5C, pontos ? 0x2000 : 0);
    }
    REG(0xBC) = 3, REG(0xBE) = 0x2800;
    REG(0xB4) = coef ? (1 | ate(3) << 2 | ate(2) << 4) * 0x101 : 0, REG(0xB6) = 0x0101;
    REG(0xB2) = ate(2) ? 0 : 0x0303;
}
static u32 formato;   // 0 = 320 × 224; o que a tela tem agora
static void cena(u32 c) {
    semente = c * 7919 + 17;
    for (u32 k = 0; k < 0x90; k++) r[k] = 0;
    const u32 f = c % 9, cram = f == 5 ? 0 : f == 2 && ate(2) ? 1 : ate(3);
    int larg = c / 9 & 1 ? 352 : 320, alt = c / 18 & 1 ? 240 : 224;
    u32 tv = 0x8000 | (larg == 352) | (alt == 240) << 4, tvm = 0, fbcr = 0;
    REG(0x0E) = cram << 12 | 0x300;
    REG(0xAC) = 0x8003, REG(0xAE) = 0x2000, REG(0xA8) = 0x8003, REG(0xAA) = 0x2400;   // cor de trás e cor de linha, uma por linha
    prioridades();
    REG(0xE0) = ate(8) | (cram < 2 && ate(2) ? 0x20 : 0);
    REG(0xE4) = p32() & 0x3333, REG(0xE6) = p32() & 0x33;
    ciclos(kNormal);
    if (f == 0) {                                   // quatro fundos
        for (int n = 0; n < 4; n++) fundo(n, ate(2), ate(2), ate(2));
        sprites(6, larg, alt, 0, 0);
    } else if (f == 1) {                            // bitmap ou 16 bits no NBG0, ampliação e rolagem por linha
        const u32 cor = 1 + ate(3), bm = ate(3);
        if (cor > 1) ciclos(kFundo);
        fundo(0, cor, 0, ate(2));
        if (bm) REG(0x28) |= 2 | (cor == 1 ? ate(2) << 2 : 0), REG(0x3C) = 1, REG(0x2C) = p32() & 0x37;
        fundo(1, ate(2), 0, ate(2)), fundo(3, 0, 1, 1);
        zoom(0);
        if (ate(2)) zoom(1);
        linhas(0, 2 * (1 + ate(7)), ate(4)), linhas(1, 1 + ate(15), ate(4));
        sprites(6, larg, alt, 0, 0);
    } else if (f == 2 || f == 8) {                  // RBG0, com coeficientes, duas rotações e telas por fora
        const int coef = ate(4) != 0;
        REG(0x0E) |= 1 << 6 | 3 << 2 | 2;
        ciclos(kGiro);
        giro(coef, ate(2));
        REG(0x20) = 0x10;
        const int uma = ate(2), dois = ate(2);
        REG(0x2A) |= ate(2) << 12 | dois << 8, REG(0x38) = uma ? 0x8000 | ate(2) << 14 | ate(4) << 8 | ate(8) << 5 | (4 + ate(4)) : 0;
        for (u32 o = 0x50; o < 0x70; o += 2) REG(o) = dois ? (uma ? (32 + ate(32)) * 0x101 : ate(8) | ate(8) << 8) : uma ? 8 + ate(8) | (8 + ate(8)) << 8 : ate(2) | ate(2) << 8;
        REG(0x3A) = ate(4) << 10 | ate(4) << 14 | (ate(2) ? 0x1100 : 0), REG(0xB8) = p32(), REG(0xBA) = p32();
        REG(0xB0) = f == 2 ? ate(2) : 2 + ate(2);
        if (f == 8) janelas(larg, alt), REG(0xD0) = REG(0xD2) = 0, REG(0xD4) = p32() & 0x8000, REG(0xD6) = 2 | ate(2);
        fundo(0, ate(2), 0, 0), fundo(1, 0, 0, 0);
        for (u32 o = 0x40; o < 0x48; o += 2) REG(o) = 23 * 0x101;
        REG(0x3A) &= ~15, REG(0x30) = REG(0x32) = 0;
        if (ate(2)) contas();
        sprites(6, larg, alt, 0, 0);
    } else if (f == 3) {                            // janelas
        for (int n = 0; n < 4; n++) fundo(n, ate(2), ate(2), ate(2));
        REG(0xE0) = 2 + ate(6) | 0x10;
        janelas(larg, alt), contas();
        sprites(14, larg, alt, 0, 0);
    } else if (f == 4) {                            // VDP1: formas, cores, Gouraud, transparência, recorte
        REG(0xE0) = ate(8) | 0x20;
        REG(0x0E) = 0x1300;
        fundo(3, 1, 0, 0);
        if (c / 9 & 2) fbcr = 0, REG(0xF6) = 0x0707;
        sprites(22, larg, alt, 0, 1);
    } else if (f == 5) {                            // mistura estendida, sombra, gradação, cor somada, funções por ponto
        for (int n = 0; n < 4; n++) fundo(n, ate(2), ate(2), ate(2));
        contas();
        REG(0xEC) |= ate(3) == 0 ? 0x8000 | "\0\1\2\4\5\6"[ate(6)] << 12 : ate(2) << 10;
        REG(0xE2) = ate(2) << 8 | ate(64), REG(0xE8) = ate(64), REG(0xEA) = ate(1024), REG(0xEE) = ate(1024);
        REG(0x24) = ate(32), REG(0x26) = p32();
        REG(0x110) = ate(128), REG(0x112) = ate(128);
        for (u32 o = 0x114; o <= 0x11E; o += 2) REG(o) = ate(512);
        REG(0x22) = ate(3) ? 0 : p32() & 0xFF1F;
        sprites(12, larg, alt, 0, 0);
    } else if (f == 6) {                            // alta resolução, com o VDP1 em 8 bits
        larg *= 2, tv |= 2, tvm = 1;
        REG(0x0E) = (cram ? 1 : 0) << 12 | 0x300;
        REG(0xE0) = 8 + ate(8);
        ciclos(kAlta);
        fundo(0, 0, ate(2), ate(2)), fundo(1, 0, ate(2), ate(2));
        if (ate(2)) contas(), REG(0xE0) |= 0;
        if (ate(2)) janelas(larg, alt);
        sprites(14, larg, alt, 1, 1);
    } else {                                        // entrelaçado, com densidade dupla
        tv |= 0xC0, fbcr = 8;
        for (int n = 0; n < 3; n++) fundo(n, ate(2), ate(2), ate(2));
        if (ate(2)) contas();
        sprites(16, larg, alt * 2, 0, 1);
    }
    REG(0) = tv, formato = tv;
    // tudo de uma vez, no VBlank
    for (u32 q = NOTA[Quadros]; NOTA[Quadros] == q;) {}
    R16(0x25D00000) = tvm, R16(0x25D00002) = fbcr, R16(0x25D00004) = 2;
    R16(0x25D00006) = f == 4 && ate(2) ? 0x8421 : 0, R16(0x25D00008) = 0, R16(0x25D0000A) = (larg == 320 || larg == 640 ? 40 : 44) << 9 | (alt - 1);
    for (u32 k = 1; k < 0x90; k++) if (k != 2 && k != 3 && k != 4 && k != 5) R16(0x25F80000 + 2 * k) = r[k];
    R16(0x25F80000) = r[0];
    for (u32 k = 0; k < 0x1000; k += 2) R16(0x25F00000 + k) = p32();
    NOTA[Cena] = c;
}

// ---------------------------------------------------------------- interrupções e controle
static u16 frt(void) { const u32 a = R8(0xFFFFFE12); return a << 8 | R8(0xFFFFFE13); }
static void no_vblank(void) {
    static u16 antes;
    const u16 t = frt();
    NOTA[Relogio] += (u16)(t - antes), antes = t, NOTA[Quadros]++, NOTA[Arm] = R32(0x25A00700);
}
static void na_linha(void) { NOTA[Linhas]++; }
static void segundo(void) {   // o outro SH-2
    for (;;) NOTA[Escravo]++;
}
static void controle(void) {
#define OREG(k) R8(0x20100021 + 2 * (k))
    while (R8(0x20100063) & 1) {}
    R8(0x20100001) = 0, R8(0x20100003) = 0x0A, R8(0x20100005) = 0xF0, R8(0x20100063) = 1, R8(0x2010001F) = 0x10;
    while (R8(0x20100063) & 1) {}
    const u32 id = OREG(1);
    if (OREG(0) != 0xF1 || id == 0xFF) { NOTA[Teclas] = 0, NOTA[Eixos] = 0xFFFFFFFF; return; }
    NOTA[Teclas] = ~((u32)OREG(2) << 8 | OREG(3)) & 0xFFF8;
    NOTA[Eixos] = id == 0x16 ? (u32)OREG(4) << 24 | (u32)OREG(5) << 16 | (u32)OREG(6) << 8 | OREG(7) : 0;
}

// ---------------------------------------------------------------- saves, pelas chamadas da BIOS
typedef struct { u8 nome[12]; u8 comentario[11]; u8 idioma; u32 data; u32 tam; u16 blocos; } Pasta;
#define BUP(k) (*(u32*)(*(u32*)0x06000354 + 4 * (k)))
static void saves(void) {
    static u32 area[2048], lib[4096];
    static u16 conf[6];
    static u8 d[300], l[300];
    Pasta p = {"RHEMU_TESTE", "TESTE", 0, 123456, sizeof d, 0};
    ((void (*)(u32*, u32*, u16*))R32(0x06000358))(lib, area, conf);
    int (*const sel)(u32, u32) = (void*)BUP(1), (*const formata)(u32) = (void*)BUP(2), (*const escreve)(u32, Pasta*, const u8*, u32) = (void*)BUP(4),
        (*const le)(u32, const u8*, u8*) = (void*)BUP(5), (*const confere)(u32, const u8*, u8*) = (void*)BUP(8);
    if (sel(0, 0) == 2) formata(0);
    NOTA[Antes] = le(0, p.nome, l) ? 0 : (u32)l[0] << 24 | l[1] << 16 | l[298] << 8 | l[299];
    for (u32 k = 0; k < sizeof d; k++) d[k] = k * 7 + 1;
    const int e = escreve(0, &p, d, 0), c = confere(0, p.nome, d);
    NOTA[Depois] = e || c || le(0, p.nome, l) ? (u32)(e << 8 | c) : conta((u32)l, 300);
}

void principal(void) {
    const u32 dada = R32(0x26002100);
    for (u32 k = 0; k < 32; k++) NOTA[k] = 0;
    ((void (*)(u32))R32(0x06000340))(0xFFFFFFFF);
    R8(0xFFFFFE16) = 2;                                                     // relógio do processador / 128
    ((void (*)(u32, void (*)(void)))R32(0x06000300))(0x40, no_vblank);
    ((void (*)(u32, void (*)(void)))R32(0x06000300))(0x43, na_linha);
    R32(0x25FE0090) = 100, R32(0x25FE0098) = 1;                             // aviso na linha 100
    semente = 1;
    memorias();
    som_partida();
    R32(0x06000250) = (u32)segundo, smpc(3), smpc(2);
    NOTA[Dsp] = dsp();
    saves();
    disco();
    ((void (*)(u32))R32(0x06000340))(~(1u | 8u));                           // VBlank e aviso de linha
    __asm__ volatile("ldc %0, sr" : : "r"(0));
    u32 agora = dada ? dada - 1 : 0, musica = 0, som = 0;
    cena(agora);
    while (NOTA[Quadros] < 4) {}
    NOTA[Pronto] = 1;
    for (;;) {
        const u32 q = NOTA[Quadros];
        while (NOTA[Quadros] == q) {}
        controle();
        const u32 b = NOTA[Teclas];
        if (b & 0x80) {
            const u32 n = (b >> 10 & 1) | (b >> 8 & 1) << 1 | (b >> 6 & 1) << 2 | (b >> 5 & 1) << 3 | (b >> 11 & 1) << 4 | (b >> 12 & 1) << 5 | (b >> 14 & 1) << 6;
            if (n != agora) agora = n, cena(n);
        }
        if (!(b & 8) != !som) som = b & 8, tocar(som != 0);
        if (!(b & 0x2000) != !musica) {
            musica = b & 0x2000;
            if (musica) cd(0x1000, 0x0201, 0x0F00, 0x0263); else cd(0x0400, 0, 0, 0x040F);
        }
    }
}
