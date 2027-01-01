// Programa nosso para o teste das otimizações (tests/teste_otimizacoes.cpp): pinta uma tela enquanto mostra a outra, um quadro novo a
// cada volta da TV, como fazem os jogos. Montado como o ps1-disco.c; o binário está em ps1-telas.hpp.
typedef unsigned short u16;
typedef unsigned u32;
#define R16(a) (*(volatile u16*)(a))
#define GP0 (*(volatile u32*)0x1F801810)
#define GP1 (*(volatile u32*)0x1F801814)

static void retangulo(u32 x, u32 y, u32 l, u32 a, u32 cor) {
    while (!(GP1 & 1u << 26)) {}
    GP0 = 0x60000000 | cor, GP0 = y << 16 | x, GP0 = a << 16 | l;
}
void __attribute__((section(".text.ini"))) _start(void) {
    R16(0x1F801074) = 0;
    GP1 = 0, GP1 = 0x08000001, GP1 = 0x06C60260, GP1 = 0x07040010, GP1 = 0x03000000;
    for (u32 q = 0;; q++) {
        const u32 y = q & 1 ? 240 : 0;
        GP0 = 0xE1000400, GP0 = 0xE3000000 | y << 10, GP0 = 0xE4000000 | (y + 239) << 10 | 319, GP0 = 0xE5000000 | y << 11;
        retangulo(0, 0, 320, 240, 0x200000 | (q * 3 & 255));
        retangulo(q * 4 & 255, 40, 64, 64, 0x00FF00 | (q & 255) << 16);
        R16(0x1F801070) = (u16)~1;
        while (!(R16(0x1F801070) & 1)) {}
        GP1 = 0x05000000 | y << 10;
    }
}
