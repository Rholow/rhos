// Programa nosso para o teste da troca de disco (D-387) no Dreamcast, pelas chamadas da BIOS: a cada disco anota o número dele e o que
// viu enquanto a tampa abria e fechava. Montado por troca.sh, que grava troca.hpp.
typedef unsigned int u32;
#define R32(a) (*(volatile u32*)(a))
#define NOTA ((volatile u32*)0xAC200000)
__asm__(".section .inicio,\"ax\"\n    mov.l 1f, r0\n    lds r0, fpscr\n    mov.l 2f, r15\n    mov.l 4f, r0\n    jsr @r0\n    nop\n9:  bra 9b\n    nop\n"
        "    .align 2\n1:  .long 0x00040001\n2:  .long 0x8C00F000\n4:  .long principal\n    .text\n");
typedef int (*Bios)(u32, void*, u32, u32);
static int gd(u32 a, void* b, u32 f) { return (*(Bios*)0x8C0000BC)(a, b, 0, f); }
// Longe do código: gravar na página dele faria o tradutor refazer os blocos a cada volta.
#define st ((u32*)0x8C080000)
#define p ((u32*)0x8C080010)
#define un ((u32*)0x8C080020)
#define dados ((u32*)0x8C080800)
static int comando(u32 c) {   // 2 = certo; senão, 0x100 + o erro
    const int id = gd(c, p, 0);
    int r;
    do gd(0, 0, 2), r = gd((u32)id, st, 1); while (r == 1);
    return r == 2 ? 2 : 0x100 + (int)st[0];
}
static u32 unidade(void) { gd((u32)un, 0, 4); return un[0]; }
static int ler(void) {
    p[0] = R32(0x8C008100), p[1] = 1, p[2] = (u32)dados | 0x20000000, p[3] = 0;
    return comando(16);
}
void principal(void) {
    volatile u32* n = NOTA + 1;
    gd(0, 0, 3);
    comando(24);
    for (u32 v = 0;; v++, n += 8) {
        n[1] = (u32)ler(), n[0] = *(volatile u32*)((u32)dados | 0x20000000);
        NOTA[0] = 2 * v + 1;
        while (unidade() != 6) {}
        n[2] = (u32)ler(), n[3] = un[1];
        NOTA[0] = 2 * v + 2;
        while (unidade() == 6) {}
        n[4] = (u32)ler();       // avisa que o disco mudou, uma vez só
        n[5] = (u32)comando(24);
        n[6] = unidade(), n[7] = un[1];
    }
}
