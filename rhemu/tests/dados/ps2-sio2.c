// Módulo nosso do IOP para o teste da partida dos jogos (D-436): fala direto com o chip dos controles (SIO2), como os módulos novos de
// controle (sio2d e dbcman). Uma pergunta pelos registradores, com o controle digital; depois a entrada no modo analógico com pressão e
// outra pergunta, pelos canais 11 e 12 do DMA; e o multitap, que não existe. Volta tudo num número. Ver ps2-disco.sh.
typedef unsigned char u8;
typedef unsigned u32;
#define S(a) (*(volatile u32*)(0xBF808200 + (a)))
#define D(a) (*(volatile u32*)(0xBF801500 + (a)))
__asm__(".set noreorder\n.align 2\n .word 0x41E00000,0,0x102\n .ascii \"intrman\\0\"\nregistrar: jr $31\n li $0,4\nligar: jr $31\n li $0,6\n .word 0,0\n"
        "tratador: lw $3,0($4)\n addiu $3,$3,1\n sw $3,0($4)\n lui $3,0xBF80\n li $2,1\n ori $3,$3,0x8280\n sw $2,0($3)\n jr $31\n nop\n.set reorder\n");
static inline __attribute__((always_inline)) u32 stub(int qual, u32 a, u32 b, u32 c, u32 d) {
    register u32 a0 __asm__("$4") = a, a1 __asm__("$5") = b, a2 __asm__("$6") = c, a3 __asm__("$7") = d, v0 __asm__("$2");
    if (qual) __asm__ volatile(".set noreorder\nbal ligar\nnop\n.set reorder" : "=r"(v0), "+r"(a0), "+r"(a1), "+r"(a2), "+r"(a3) : : "$3", "$8", "$9", "$31", "memory");
    else __asm__ volatile(".set noreorder\nbal registrar\nnop\n.set reorder" : "=r"(v0), "+r"(a0), "+r"(a1), "+r"(a2), "+r"(a3) : : "$3", "$8", "$9", "$31", "memory");
    return v0;
}
static inline __attribute__((always_inline)) u32 onde_tratador(void) {
    u32 v;
    __asm__ volatile(".set noreorder\nbal 1f\nnop\n1: addiu %0,$31,tratador-1b\n.set reorder" : "=r"(v) : : "$31");
    return v;
}
static inline __attribute__((always_inline)) int esperar(volatile u32* conta, u32 n) {
    for (int k = 0; k < 100000; k++) if (*conta >= n) return 1;
    return 0;
}
static inline __attribute__((always_inline)) void fila(const u32* c, int n) {
    S(0x68) = 0x3BC;
    for (int k = 0; k < 16; k++) S(4 * k) = k < n ? c[k] : 0;
}
int _start(void) {
    volatile u32 conta = 0;
    u32 c[4], r = 0;
    u8 e[3 * 36], s[3 * 36];
    stub(0, 17, 1, onde_tratador(), (u32)&conta), stub(1, 17, 0, 0, 0);
    // ---- pelos registradores: 01 42 00 00 00
    c[0] = 5 << 8 | 5 << 18, fila(c, 1);
    for (int k = 0; k < 5; k++) S(0x60) = k == 0 ? 1 : k == 1 ? 0x42 : 0;
    S(0x68) = S(0x68) | 1;
    if (!esperar(&conta, 1)) return 0xBAD1;
    for (int k = 0; k < 5; k++) s[k] = (u8)S(0x64);
    r |= s[1] | (u32)(s[2] == 0x5A && s[3] == 0xFF && s[4] == 0xFF && S(0x6C) == 0x1100) << 8;
    // ---- pelo DMA: entra na configuração, liga o analógico com pressão e sai
    for (int k = 0; k < 3 * 36; k++) e[k] = 0;
    e[0] = e[36] = e[72] = 1;
    e[1] = 0x43, e[3] = 1;
    e[37] = 0x4F, e[39] = 0xFF, e[40] = 0xFF, e[41] = 3;
    e[73] = 0x43;
    for (int k = 0; k < 3; k++) c[k] = 9 << 8 | 9 << 18;
    fila(c, 3);
    __asm__ volatile("" : : "r"(e), "r"(s) : "memory");   // o DMA lê e escreve sem o compilador saber
    D(0x40) = (u32)e & 0x1FFFFF, D(0x44) = 9 | 3 << 16, D(0x48) = 0x01000201;
    D(0x50) = (u32)s & 0x1FFFFF, D(0x54) = 9 | 3 << 16, D(0x58) = 0x41000200;
    S(0x68) = S(0x68) | 1;
    if (!esperar(&conta, 2)) return 0xBAD2;
    r |= (u32)(((volatile u8*)s)[37] == 0xF3 && !(D(0x58) >> 24 & 1)) << 9;
    c[0] = 21 << 8 | 21 << 18, c[1] = 6 << 8 | 6 << 18, fila(c, 2);
    for (int k = 0; k < 21; k++) S(0x60) = k == 0 ? 1 : k == 1 ? 0x42 : 0;
    for (int k = 0; k < 6; k++) S(0x60) = k == 0 ? 0x21 : k == 1 ? 0x12 : 0;
    S(0x68) = S(0x68) | 1;
    if (!esperar(&conta, 3)) return 0xBAD3;
    for (int k = 0; k < 21; k++) s[k] = (u8)S(0x64);
    return (int)(r | (u32)(s[5] == 128 && s[8] == 128) << 10 | (u32)(S(0x6C) >> 16 & 1) << 11 | (u32)s[1] << 16);
}
