// Programa nosso para o teste do GBA (tests/teste_gba.cpp): EEPROM de 8 KB por DMA e relógio S-3511 do cartucho.
// Grava os 8 bytes em bruto[], lê de volta e grava o que leu no bloco 2; lê a hora e grava no bloco 3.
// O binário está em gba-cartucho.hpp, montado com o devkitARM:
//   arm-none-eabi-gcc -mthumb -mcpu=arm7tdmi -Os -ffreestanding -nostdlib -Wl,-Ttext=0x080000E0 -Wl,-e_start
typedef unsigned short u16;
typedef unsigned u32;
#define R16(a) (*(volatile u16*)(a))
#define R32(a) (*(volatile u32*)(a))
#define EE 0x0D000000
#define DADO R16(0x080000C4)
#define DIR R16(0x080000C6)

static void dma3(u32 org, u32 dst, u32 n) {
    R32(0x040000D4) = org;
    R32(0x040000D8) = dst;
    R32(0x040000DC) = 0x80000000 | n;
}
static u16* bits(u16* p, u32 v, int n) {
    while (n--) *p++ = v >> n & 1;
    return p;
}
static void gravar(u16* b, int bloco, const unsigned char* d) {
    u16* p = bits(bits(b, 2, 2), bloco, 14);
    for (int k = 0; k < 8; k++) p = bits(p, d[k], 8);
    *p = 0;
    dma3((u32)b, EE, 81);
    while (!(R16(EE) & 1)) {}
}
static void ler(u16* b, int bloco, unsigned char* d) {
    *bits(bits(b, 3, 2), bloco, 14) = 0;
    dma3((u32)b, EE, 17);
    dma3(EE, (u32)b, 68);
    for (int k = 0; k < 8; k++) {
        u32 v = 0;
        for (int i = 0; i < 8; i++) v = v << 1 | (b[4 + k * 8 + i] & 1);
        d[k] = v;
    }
}
void _start(void) {
    u16* b = (u16*)0x02000000;
    unsigned char* d = (unsigned char*)0x02001000;
    static const unsigned char bruto[8] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF1};
    gravar(b, 1, bruto);
    ler(b, 1, d);
    gravar(b, 2, d);
    R16(0x080000C8) = 1;
    DADO = 1, DIR = 7;
    DADO = 5;
    for (int k = 0; k < 8; k++) {  // 0110 010 1 = ler data e hora, do bit de cima para o de baixo
        const u32 s = (0x65 >> (7 - k) & 1) << 1;
        DADO = 4 | s;
        DADO = 5 | s;
    }
    DIR = 5;
    for (int k = 0; k < 7; k++) {
        u32 v = 0;
        for (int i = 0; i < 8; i++) {
            DADO = 4;
            DADO = 5;
            v |= (DADO >> 1 & 1) << i;
        }
        d[k] = v;
    }
    DADO = 1;
    d[7] = 0x5A;
    gravar(b, 3, d);
    for (;;) {}
}
