// RH-Emu — quanto o SH-2 do Saturn espera cada memória (D-392): 800 acessos iguais, contados pelo relógio dele (FRC, 1 a cada 8
// ciclos), menos os 800 da memória do próprio cache, que não espera. O teste lê os ciclos por acesso em 0x060F0000.
// Montado por tools/gerar-teste-sat.sh.
typedef unsigned u32;
typedef unsigned short u16;
typedef unsigned char u8;
#define B(e) (*(volatile u8*)(e))
#define L(e) (*(volatile u32*)(e))
#define N 800

static u32 agora(void) { u32 h = B(0xFFFFFE12); return h << 8 | B(0xFFFFFE13); }
#define MEDE(instr) ({ u32 n = N, t = agora(); \
    __asm__ volatile("1: " instr "\n dt %0\n bf 1b" : "+r"(n) : "r"(e) : "r0", "t", "memory"); (agora() - t) & 0xFFFF; })
static u32 mede(int tipo, u32 e) {
    switch (tipo) {
        case 0: return MEDE("mov.w @%1,r0");
        case 1: return MEDE("mov.l @%1,r0");
        case 2: return MEDE("mov.w r0,@%1");
        default: return MEDE("mov.l r0,@%1");
    }
}
__attribute__((section(".inicio"), used)) void inicio(void) {
    static const u32 onde[] = {0x20210000, 0x00210000, 0x260E0000, 0x060E0000, 0x25C40000, 0x05C40000, 0x22400000, 0x02400000};
    volatile u32* r = (volatile u32*)0x260F0000;
    __asm__ volatile("mov.l %0,@-r15\n ldc.l @r15+,sr" : : "r"(0xF0));
    B(0xFFFFFE16) = 0;
    for (int tipo = 0; tipo < 4; tipo++) {
        const u32 base = mede(tipo, 0xC0000000);
        for (int k = 0; k < 8; k++) *r++ = ((mede(tipo, onde[k]) - base) * 8 + N / 2) / N;
    }
    *r = 0x600D600D;
    for (;;) {}
}
