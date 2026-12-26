// RH-Emu — programa de teste do cartucho de ROM do Saturn (D-388), nosso, montado por tools/gerar-teste-sat.sh. Lê o cartucho como
// um jogo faria (pelo processador, com e sem o cache, no espelho e por DMA) e deixa o que viu em 0x060F0000.
typedef unsigned int u32;
#define R32(a) (*(volatile u32*)(a))
#define R16(a) (*(volatile unsigned short*)(a))
#define R8(a) (*(volatile unsigned char*)(a))
__asm__(".section .inicio,\"ax\"\n    mov.l 1f, r15\n    mov.l 2f, r0\n    jmp @r0\n    nop\n    .align 2\n1:  .long 0x060E0000\n2:  .long _principal\n    .text\n");
void principal(void) {
    volatile u32* n = (volatile u32*)0x260F0000;
    n[0] = R32(0x22000010), n[1] = R32(0x02200010), n[2] = R32(0x22400010);
    n[3] = R16(0x22000012) << 16 | R8(0x22000013), n[4] = R16(0x24FFFFFE);
    R32(0x22000010) = 0x12345678;   // ROM: não grava
    n[5] = R32(0x22000010);
    R32(0x25FE0000) = 0x02000100, R32(0x25FE0004) = 0x06080000, R32(0x25FE0008) = 0x400, R32(0x25FE000C) = 0x102, R32(0x25FE0014) = 7;
    R32(0x25FE0010) = 0x101;
    while (R32(0x25FE007C) & 0x10) {}
    u32 s = 0;
    for (u32 k = 0; k < 0x100; k++) s = s * 31 + R32(0x26080000 + 4 * k);
    n[6] = s, n[7] = ((u32 (*)(u32))0x02001000)(5);   // uma função que mora no cartucho
    n[8] = 0x600D600D;
    for (;;) {}
}
