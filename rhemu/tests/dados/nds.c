// RH-Emu — a nossa ROM de teste do Nintendo DS (D-128): sem nenhuma biblioteca, as duas CPUs num arquivo só. Montada por
// tools/gerar-teste-nds.sh. Segurando R, os outros botões (A, B, Select, Start, direita, cima e L, um bit cada) escolhem a cena: 0 = botões e caneta; 1 a 31 = 2D sorteado;
// 32 a 63 = 3D sorteado; 64 a 71 = 3D com 2D e captura de tela. Cada cena é sempre a mesma imagem.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
#define R8(a) (*(volatile u8*)(a))
#define R16(a) (*(volatile u16*)(a))
#define R32(a) (*(volatile u32*)(a))
struct Comum { u32 quadros, quadros7, teclas, x, y, z1, cena, antes[2], depois[2], tocar, fifo, raiz, quoc; };
#define C ((volatile struct Comum*)0x02300000)
static inline void swi_vblank(void) { asm volatile("swi 5" ::: "r0", "r1", "r2", "r3", "r12", "lr", "memory"); }

#ifdef ARM7
#define FLAGS (*(volatile u32*)0x0380FFF8)
__attribute__((target("arm"))) static void irq(void) { const u32 f = R32(0x04000214); R32(0x04000214) = f; FLAGS |= f; }
static u32 spi(u32 v, u32 cnt) {
    R16(0x040001C0) = (u16)cnt, R16(0x040001C2) = (u16)v;
    while (R16(0x040001C0) & 0x80) {}
    return R16(0x040001C2) & 0xFF;
}
static u32 caneta(u32 cmd) {
    spi(cmd, 0x8A01);
    const u32 a = spi(0, 0x8A01), b = spi(0, 0x8201);
    return (a & 0x7F) << 5 | b >> 3;
}
static signed char onda[64];
int main(void) {
    R32(0x04000208) = 0;
    *(volatile u32*)0x0380FFFC = (u32)irq;
    R16(0x04000004) = 8, R32(0x04000210) = 1, R32(0x04000208) = 1;
    R16(0x04000184) = 0x8000 | 8;   // fila ligada, esvaziada
    for (int k = 0; k < 64; k++) onda[k] = (signed char)(k * 4 - 128);
    for (u32 tocando = 0;;) {
        swi_vblank();
        C->teclas = (~R16(0x04000130) & 0x3FF) | (~(u32)R16(0x04000136) & 3) << 10 | (~(u32)R16(0x04000136) & 0x40) << 6;
        C->x = caneta(0xD0), C->y = caneta(0x90), C->z1 = caneta(0xB0);
        while (!(R16(0x04000184) & 0x100)) R32(0x04000188) = R32(0x04100000) * 3 + 1;   // responde a fila
        if (C->tocar && !tocando) {
            R16(0x04000304) = 1, R16(0x04000500) = 0x807F, R16(0x04000504) = 0x200;
            R32(0x04000404) = (u32)onda, R32(0x04000408) = (u16)-(16756991 / (64 * 300)), R32(0x0400040C) = 16, R32(0x04000400) = 0x88000000 | 20 << 16 | 80;
            R32(0x04000488) = (u16)-(16756991 / (8 * 440)), R32(0x04000480) = 0xE0000000 | 3 << 24 | 100 << 16 | 60;
            R32(0x040004E8) = (u16)-2000, R32(0x040004E0) = 0xE0000000 | 64 << 16 | 10;
        } else if (!C->tocar && tocando) R32(0x04000400) = R32(0x04000480) = R32(0x040004E0) = 0;
        tocando = C->tocar;
        C->quadros7++;
    }
}
__attribute__((naked, target("arm"), section(".inicio"))) void inicio(void) {
    asm volatile("mov r0,#0x12\nmsr cpsr_c,r0\nldr sp,=0x0380FFB0\nmov r0,#0x1F\nmsr cpsr_c,r0\nldr sp,=0x0380FF00\nldr r0,=main\nbx r0\n.ltorg");
}
#else
#define FLAGS (*(volatile u32*)0x027FFFF8)
__attribute__((target("arm"))) static void irq(void) { const u32 f = R32(0x04000214); R32(0x04000214) = f; FLAGS |= f; }
static u32 semente;
static u32 g(void) { semente ^= semente << 13, semente ^= semente >> 17, semente ^= semente << 5; return semente; }
static u32 S(u32 n) { return (u32)(((unsigned long long)(g() >> 1) * n) >> 31); }   // 0 a n - 1
static s32 M(s32 n) { return (s32)S((u32)n * 2 + 1) - n; }                          // -n a n

static u32 lixo[0x1000];
static void espalha(u32 para, u32 bytes) {   // enche com pedaços do mesmo sorteio, pelo DMA
    for (u32 o = 0; o < bytes; o += 0x2000) {
        R32(0x040000D4) = (u32)&lixo[S(0x800)], R32(0x040000D8) = para + o, R32(0x040000DC) = 0x84000000 | (bytes - o < 0x2000 ? bytes - o : 0x2000) / 4;
        while (R32(0x040000DC) >> 31) {}
    }
}
static void bancos(const u8* c) { for (int k = 0; k < 9; k++) R8(0x04000240 + (k > 6 ? k + 1 : k)) = c[k]; }
static void limpar(void) {
    R32(0x04000304) = 0x820F;
    for (u32 m = 0x04000000; m <= 0x04001000; m += 0x1000) {
        R32(m) = 0;
        for (u32 o = 8; o < 0x58; o += 2) R16(m + o) = 0;
        R16(m + 0x6C) = 0;
    }
    R32(0x04000064) = 0;
    for (u32 k = 0; k < 512; k++) R16(0x07000000 + k * 2) = R16(0x07000400 + k * 2) = 0x200;
    // Um sorteio com bastante zero, para haver transparência.
    for (u32 k = 0; k < 0x1000; k++) { const u32 a = g(), b = g(); lixo[k] = k & 0x40 ? a : a & (b | b << 4) & (b >> 8 | 0x0F0F0F0F); }
}
static void objetos(u32 oam, u32 forma) {
    for (u32 k = 0; k < 128; k++) {
        const u32 modo = S(8), gira = S(3) == 0;
        R16(oam + k * 8) = (u16)(S(220) | gira << 8 | (gira ? S(2) : S(12) == 0) << 9 | (modo < 5 ? 0 : modo - 4) << 10 | S(2) << 12 | S(2) << 13 | S(3) << 14);
        R16(oam + k * 8 + 2) = (u16)((u32)(M(150) + 110) % 512 | S(32) << 9 | S(k < 100 ? 3 : 4) << 14);
        R16(oam + k * 8 + 4) = (u16)(S(forma) | S(4) << 10 | S(16) << 12);
    }
    for (u32 k = 0; k < 32; k++) {
        R16(oam + k * 32 + 6) = (u16)(0x100 + M(0x90)), R16(oam + k * 32 + 14) = (u16)M(0x80);
        R16(oam + k * 32 + 22) = (u16)M(0x80), R16(oam + k * 32 + 30) = (u16)(0x100 + M(0x90));
    }
}
static void sorteia_2d(void) {
    static const u8 b[9] = {0x81, 0x82, 0x84, 0x84, 0x84, 0x85, 0, 0x82, 0x83};
    static const u8 abertos[9] = {0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0, 0x80, 0x80};
    bancos(abertos);
    espalha(0x06800000, 0x80000), espalha(0x06880000, 0x14000), espalha(0x06898000, 0xC000);
    for (u32 k = 0; k < 0x800; k += 4) R32(0x05000000 + k) = g();
    bancos(b);
    for (int m = 0; m < 2; m++) {
        const u32 r = m ? 0x04001000 : 0x04000000, janelas = S(3) ? 0 : S(8);
        const u32 um_d = S(2);
        for (u32 k = 0; k < 4; k++) R16(r + 8 + 2 * k) = (u16)(S(4) | S(4) << 2 | S(2) << 6 | S(2) << 7 | S(16) << 8 | S(2) << 13 | S(4) << 14);
        for (u32 k = 0; k < 8; k++) R16(r + 0x10 + 2 * k) = (u16)S(512);
        for (u32 k = 0; k < 2; k++) {
            R16(r + 0x20 + 16 * k) = (u16)(0x100 + M(0xA0)), R16(r + 0x22 + 16 * k) = (u16)M(0x60), R16(r + 0x24 + 16 * k) = (u16)M(0x60), R16(r + 0x26 + 16 * k) = (u16)(0x100 + M(0xA0));
            R32(r + 0x28 + 16 * k) = (u32)M(0x8000), R32(r + 0x2C + 16 * k) = (u32)M(0x8000);
        }
        for (u32 k = 0; k < 2; k++) {
            const u32 a = S(200), c = S(150);
            R16(r + 0x40 + 2 * k) = (u16)(a << 8 | (a + S(56))), R16(r + 0x44 + 2 * k) = (u16)(c << 8 | (c + S(42)));
            R16(r + 0x48 + 2 * k) = (u16)(g() & 0x3F3F);
        }
        R16(r + 0x4C) = (u16)(S(2) ? 0 : g());
        R16(r + 0x50) = (u16)(g() & 0x3FFF), R16(r + 0x52) = (u16)(S(20) | S(20) << 8), R16(r + 0x54) = (u16)S(20);
        R16(r + 0x6C) = (u16)(S(4) ? 0 : S(17) | (1 + S(2)) << 14);
        objetos(m ? 0x07000400 : 0x07000000, 1024);
        R32(r) = S(6) | um_d << 4 | S(2) << 5 | S(2) << 6 | (S(5) ? 15 : S(16)) << 8 | 1 << 12 | janelas << 13 | 1 << 16 | S(4) << 20 | S(2) << 22 | (m ? 0 : S(2) << 24 | S(2) << 27) | S(2) << 30 | S(2) << 31;
    }
}

static u32 lista[0x3000], nlista;
static void cmd(u32 c) { lista[++nlista] = c; }
static void vert(s32 x, s32 y, s32 z) { cmd(0x23), cmd((u32)(x & 0xFFFF) | (u32)y << 16), cmd((u32)z & 0xFFFF); }
static void atributos(void) {
    if (S(3)) cmd(0x20), cmd(g() & 0x7FFF);
    else cmd(0x21), cmd(((u32)M(300) & 1023) | ((u32)M(300) & 1023) << 10 | ((u32)(M(200) + 200) & 1023) << 20);
    cmd(0x22), cmd(((u32)M(1500) & 0xFFFF) | (u32)M(1500) << 16);
}
static void sorteia_3d(u32 cena) {
    // A e B = textura, E = paletas; C = imagem do motor B; D = a captura.
    static const u8 abertos[9] = {0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x80};
    static const u8 b[9] = {0x83, 0x8B, 0x84, 0x80, 0x83, 0x81, 0x89, 0, 0};
    bancos(abertos);
    espalha(0x06800000, 0x80000), espalha(0x06880000, 0x18000);
    for (u32 k = 0; k < 0x800; k += 4) R32(0x05000000 + k) = g();
    bancos(b);
    const u32 facil = cena & 1;
    u32 ctl = 1 | (g() & 0xFFA);
    if (facil) ctl &= ~0xA0u;
    R32(0x04000060) = ctl | 0x3000;
    R32(0x04000350) = (g() & 0x7FFF) | S(2) << 15 | (S(3) ? 31 : S(32)) << 16 | 63 << 24;
    R32(0x04000354) = 0x7FFF;
    R32(0x04000358) = (g() & 0x7FFF) | S(32) << 16, R32(0x0400035C) = 0x3000 + S(0x4000);
    R32(0x04000340) = S(6);
    for (u32 k = 0; k < 8; k++) R32(0x04000360 + 4 * k) = (k * 0x10101010 + 0x0C080400) & 0x7F7F7F7F, R16(0x04000330 + 2 * k) = (u16)(g() & 0x7FFF);
    for (u32 k = 0; k < 32; k++) R16(0x04000380 + 2 * k) = (u16)(k | (31 - k) << 5 | (k >> 1) << 10);
    nlista = 0;
    cmd(0x60), cmd(0xBFFF0000);
    cmd(0x10), cmd(0), cmd(0x16);
    static const s32 proj[16] = {0x1000, 0, 0, 0, 0, 0x1555, 0, 0, 0, 0, -0x1100, -0x1000, 0, 0, -0x880, 0};
    for (u32 k = 0; k < 16; k++) cmd((u32)proj[k]);
    cmd(0x10), cmd(2), cmd(0x15);
    for (u32 k = 0; k < 4; k++) cmd(0x32), cmd(k << 30 | ((u32)M(300) & 1023) | ((u32)M(300) & 1023) << 10 | ((u32)(-200 - (s32)S(300)) & 1023) << 20), cmd(0x33), cmd(k << 30 | (g() & 0x7FFF));
    cmd(0x34);
    for (u32 k = 0; k < 32; k++) cmd(0x02020202 * k + 0x01000100 * (k & 1));
    for (u32 k = 0; k < 40; k++) {
        const u32 modo = facil ? 0 : S(8), alfa = S(3) ? 31 : S(32);
        cmd(0x30), cmd(g()), cmd(0x31), cmd(g());
        cmd(0x29), cmd(S(16) | (modo < 5 ? 0 : modo - 5) << 4 | (S(4) ? 3 : 1 + S(2)) << 6 | S(2) << 11 | 1 << 12 | 1 << 13 | (S(20) == 0) << 14 | S(2) << 15 | alfa << 16 | k << 24);
        cmd(0x2A), cmd(S(0x3000) | S(4) << 16 | S(4) << 18 | S(3) << 20 | S(3) << 23 | S(8) << 26 | S(2) << 29);
        cmd(0x2B), cmd(S(0x600));
        const u32 tipo = S(4);
        s32 cx = M(0x1800), cy = M(0x1200), cz = -0x1400 - (s32)S(0x3000), ax = 0x300 + (s32)S(0xC00), ay = M(0x400), bx = M(0x400), by = 0x300 + (s32)S(0xC00), az = M(0x900), bz = M(0x900);
        if (S(10) == 0) cz = -(s32)S(0x1200);   // atravessa o plano da frente
        cmd(0x40), cmd(tipo);
#define PONTO(i, j) atributos(), vert(cx + (i) * ax + (j) * bx, cy + (i) * ay + (j) * by, cz + (i) * az + (j) * bz)
        if (tipo == 0) for (u32 n = 0; n < 2; n++) { PONTO(0, 0); PONTO(1, 0); PONTO(0, 1); cx += ax; }
        else if (tipo == 1) { PONTO(0, 0); PONTO(1, 0); PONTO(1, 1); PONTO(0, 1); }
        else for (s32 n = 0; n < 4; n++) { PONTO(n, 0); PONTO(n, 1); }
        cmd(0x41);
    }
    cmd(0x50), cmd(S(4));
    // Motor A: o 3D no BG0, com um plano de texto; motor B: uma imagem sorteada.
    R16(0x04000008) = (u16)S(4), R16(0x0400000A) = (u16)(S(4) | 8 << 8 | 1 << 2);
    R16(0x04000050) = (u16)(S(2) ? 0 : 0x2041), R16(0x04000052) = 0x0A08;
    if (cena >= 64) {
        R16(0x04000010) = (u16)(S(2) ? 0 : S(512));
        R32(0x04000000) = (cena & 2 ? 2 | 0xC0 >> 4 : 1) << 16 | 1 << 3 | 3 << 8;
        if (cena & 2) R32(0x04000000) = 0x000E0308;   // mostra o banco D, onde a captura cai
        R32(0x04000064) = 0x80000000 | (cena & 4 ? 2u : 0u) << 29 | (cena & 8 ? 1u : 0u) << 24 | 3 << 20 | 3 << 16 | 8 << 8 | 10;
    } else R32(0x04000000) = 1 << 16 | 1 << 3 | (S(2) ? 3 : 1) << 8;
    R32(0x04001000) = 1 << 16 | 5 | 8 << 8;
    R16(0x0400100E) = 0x4084 | 0x4000, R16(0x04001030) = R16(0x04001036) = 0x100, R16(0x04001032) = R16(0x04001034) = 0;
}
static u32 spi(u32 v, u32 fica) {
    R16(0x040001A0) = (u16)(0xA000 | fica << 6), R16(0x040001A2) = (u16)v;
    while (R16(0x040001A0) & 0x80) {}
    return R16(0x040001A2) & 0xFF;
}
static void ler_save(volatile u32* p) {
    spi(3, 1), spi(1, 1), spi(0x40, 1);
    for (u32 k = 0; k < 8; k++) ((volatile u8*)p)[k] = (u8)spi(0, k < 7);
    R16(0x040001A0) = 0;
}
static void gravar_save(void) {
    ler_save(C->antes);
    spi(6, 0);
    spi(2, 1), spi(1, 1), spi(0x40, 1);
    for (u32 k = 0; k < 32; k++) spi(0xA0 + k * 3, k < 31);
    for (u32 n = 0; n < 2000; n++) { spi(5, 1); if (!(spi(0, 0) & 1)) break; }
    ler_save(C->depois);
    R16(0x040001A0) = 0;
}
int main(void) {
    R32(0x04000208) = 0;
    *(volatile u32*)0x027FFFFC = (u32)irq;
    R16(0x04000004) = 8, R32(0x04000210) = 1, R32(0x04000208) = 1;
    R16(0x04000204) = 0;   // o cartucho é do ARM9
    R16(0x04000184) = 0x8000 | 8;
    semente = 1, limpar(), gravar_save();
    R16(0x040002B0) = 1, R32(0x040002B8) = 0x89ABCDEF, R32(0x040002BC) = 0x01234567;
    while (R16(0x040002B0) >> 15) {}
    C->raiz = R32(0x040002B4);
    R16(0x04000280) = 1, R32(0x04000290) = 0x89ABCDEF, R32(0x04000294) = 0x01234567, R32(0x04000298) = 0x12345, R32(0x0400029C) = 0;
    while (R16(0x04000280) >> 15) {}
    C->quoc = R32(0x040002A0);
    u32 antes = 0, cena = 0;
    for (;;) {
        swi_vblank();
        const u32 t = ~R16(0x04000130) & 0x3FF, cx = C->x, cy = C->y;
        if (C->quadros == 0 || ((t & 0x100) && !(antes & 0x100))) {
            cena = (t & 0x1F) | (t >> 6 & 1) << 5 | (t >> 9 & 1) << 6;
            semente = 0x9E3779B9u * (cena + 1);
            limpar();
            if (cena >= 32) sorteia_3d(cena);
            else if (cena) sorteia_2d();
            else {
                static const u8 b[9] = {0x81, 0, 0x84};
                bancos(b);
                R32(0x04000000) = R32(0x04001000) = 1 << 16 | 5 | 8 << 8;
                for (u32 m = 0x04000000; m <= 0x04001000; m += 0x1000) R16(m + 0x0E) = 0x4084, R16(m + 0x30) = R16(m + 0x36) = 0x100;
            }
            C->tocar = cena == 0 && (t & 0x100);
            C->cena = cena;
        }
        antes = t;
        if (!cena) {   // uma barra por botão em cima; embaixo a cruz da caneta
            for (u32 y = 0; y < 192; y++) for (u32 x = 0; x < 256; x += 2) {
                const u32 n = x / 20, liga = C->teclas >> n & 1, dentro = x % 20 > 2 && y > 40 && y < 150 && n < 12;
                R16(0x06000000 + (y * 256 + x) * 2) = R16(0x06000002 + (y * 256 + x) * 2) = dentro ? liga ? 0x83FF : 0xA108 : 0x8000;
                R16(0x06200000 + (y * 256 + x) * 2) = R16(0x06200002 + (y * 256 + x) * 2) = cx && (x == (cx >> 4 & ~1u) || y == cy * 192 >> 12) ? 0x801F : 0xA108;
            }
        } else if (cena >= 32) {   // a lista vai pelo DMA da fila de geometria
            lista[0] = 0;
            if (cena >= 64) R32(0x04000064) |= 0x80000000;
            static u32 pronta[0x3000];
            u32 n = 0;
            // Um comando por palavra, com as palavras dele em seguida.
            for (u32 k = 1; k <= nlista; k++) pronta[n++] = lista[k];
            R32(0x040000D4) = (u32)pronta, R32(0x040000D8) = 0x04000400, R32(0x040000DC) = 0xBC400000 | n;
            while (R32(0x040000DC) >> 31) {}
        }
        R32(0x04000188) = C->quadros;
        if (!(R16(0x04000184) & 0x100)) C->fifo = R32(0x04100000);
        C->quadros++;
    }
}
__attribute__((naked, target("arm"), section(".inicio"))) void inicio(void) {
    asm volatile("ldr r0,=0x027FC00A\nmcr p15,0,r0,c9,c1,0\nmov r0,#0x12\nmsr cpsr_c,r0\nldr sp,=0x022FF000\nmov r0,#0x13\nmsr cpsr_c,r0\nldr sp,=0x022FF800\nmov r0,#0x1F\nmsr cpsr_c,r0\nldr sp,=0x022FE000\nldr r0,=main\nbx r0\n.ltorg");
}
#endif
