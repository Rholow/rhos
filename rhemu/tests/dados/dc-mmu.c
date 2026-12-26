// RH-Emu — programa de teste da MMU do SH-4 (D-383), nosso, montado por tools/gerar-teste-dc.sh mmu. Faz o que o sistema dos
// jogos de Windows CE faz: programa e dados em endereços virtuais, a TLB enchida pelas exceções, duas tarefas com os mesmos
// endereços, chamada do sistema por salto em endereço ímpar. O que deu errado fica em NOTA[1..]; NOTA[0] = 1 no fim.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
#define R32(a) (*(volatile u32*)(a))
#define NOTA ((volatile u32*)0xAC200000)
#define PTEH R32(0xFF000000)
#define PTEL R32(0xFF000004)
#define TEA R32(0xFF00000C)
#define MMUCR R32(0xFF000010)
#define EXPEVT R32(0xFF000024)
enum { V = 0x100, K4 = 0x10, K64 = 0x80, M1 = 0x90, URW = 0x60, URO = 0x40, KRW = 0x20, KRO = 0, D = 4, SH = 2 };

__asm__(
    ".section .inicio,\"ax\"\n"
    "    mov.l 1f, r0\n    lds r0, fpscr\n    mov.l 2f, r15\n    mov.l 3f, r0\n    ldc r0, vbr\n    mov.l 5f, r0\n    stc sr, r1\n    and r0, r1\n    ldc r1, sr\n    mov.l 4f, r0\n    jsr @r0\n    nop\n"
    "9:  bra 9b\n    nop\n    .align 2\n1:  .long 0x00040001\n2:  .long 0x8C00F000\n3:  .long tabela\n4:  .long principal\n5:  .long 0xEFFFFFFF\n"
    "    .align 8\n    .globl tabela\ntabela:\n    .space 0x100\n"
    // Exceção: os registradores R0 a R7 são os do outro banco; a pilha é outra, porque a do programa pode estar numa página que falta.
    "    mov.l 6f, r0\n    jmp @r0\n    nop\n    .align 2\n6:  .long entra\n    .org tabela + 0x400\n    mov.l 6f, r0\n    jmp @r0\n    nop\n    .align 2\n6:  .long entra\n    .org tabela + 0x600\n    rte\n    nop\n    .align 2\n"
    "entra:\n    mov.l 7f, r0\n    mov r15, r1\n    mov r0, r15\n    mov.l r1, @-r15\n    sts.l pr, @-r15\n    sts.l macl, @-r15\n    sts.l mach, @-r15\n    mov.l 8f, r0\n    jsr @r0\n    nop\n"
    "    lds.l @r15+, mach\n    lds.l @r15+, macl\n    lds.l @r15+, pr\n    mov.l @r15+, r15\n    rte\n    nop\n    .align 2\n7:  .long 0x8C00C000\n8:  .long excecao\n    .text\n");

// Uma tabela de páginas por tarefa: 4 MB a partir de 0, e outra região a partir de 0x40000000. 0 = não existe.
static u32 tab[2][1024], alta[64], p3[8];
static volatile u32 faltas, primeiras, proibidas, chamadas, ultimo, negadas, nova;
static u32* pte(u32 v) {
    const u32 a = PTEH & 255;
    if (v < 0x400000) return &tab[a == 2][v >> 12];
    if (v >= 0x40000000 && v < 0x40040000) return &alta[(v - 0x40000000) >> 12];
    if (v >= 0xC0000000 && v < 0xC0008000) return &p3[(v - 0xC0000000) >> 12];
    if (v >= 0xE0000000 && v < 0xE4000000) { static u32 fila; fila = 0x0C300000 | V | M1 | URW | D | SH; return &fila; }
    return 0;
}
void excecao(void) {
    const u32 e = EXPEVT, v = TEA;
    u32 spc, r0;
    __asm__ volatile("stc spc, %0" : "=r"(spc));
    ultimo = e;
    if (e == 0x40 || e == 0x60) {
        u32* p = pte(v);
        faltas++;
        if (p && !*p && v >= 0x300000 && v < 0x400000) *p = (0x0C400000 + (v & 0xFF000)) | V | K4 | URW | D, nova++;   // criada no primeiro uso
        if (p && *p) { PTEL = *p; __asm__ volatile("ldtlb"); return; }
        negadas++;
    } else if (e == 0x80) {
        u32* p = pte(v);
        primeiras++;
        *p |= D;
        R32(0xF6000080) = (v & 0xFFFFFC00) | 0x300 | (PTEH & 255);   // a gravação associativa liga o D da entrada
        return;
    } else if (e == 0xA0 || e == 0xC0) {
        proibidas++;
    } else if (e == 0xE0 && v >= 0xFFFFFC00) {   // chamada do sistema, como no Windows CE: volta para o PR
        chamadas++;
        if (spc != v) NOTA[2] |= 0x80000000u;
        __asm__ volatile("sts pr, %0" : "=r"(r0));
        // O PR do programa foi guardado por "entra", logo acima da pilha dela.
        r0 = R32(0x8C00C000 - 8);
        __asm__ volatile("ldc %0, spc\n    stc r1_bank, %1\n    add %1, %1\n    ldc %1, r0_bank" : : "r"(r0), "r"(0));
        return;
    } else if (e == 0x160) {   // TRAPA #0 passa para o modo do usuário e #1 volta ao do sistema
        __asm__ volatile("stc ssr, %0" : "=r"(r0));
        r0 = R32(0xFF000020) >> 2 ? r0 | 0x40000000 : r0 & 0xBFFFFFFF;
        __asm__ volatile("ldc %0, ssr" : : "r"(r0));
        return;
    } else {
        NOTA[3] = e, NOTA[4] = v, NOTA[5] = spc;
    }
    __asm__ volatile("ldc %0, spc" : : "r"(spc + 2));   // pula a instrução
}
static void confere(u32 n, u32 a, u32 b) { if (a != b && !(NOTA[1] >> n & 1)) NOTA[1] |= 1u << n, NOTA[16 + 2 * n] = a, NOTA[17 + 2 * n] = b; }

// O trabalho, chamado pelo endereço virtual: lê e grava em mais páginas do que a TLB guarda.
static u32 __attribute__((noinline)) trabalho(u32 base, u32 n) {
    u32 s = 0;
    for (u32 volta = 0; volta < 3; volta++) for (u32 k = 0; k < n; k++) {
        volatile u32* p = (volatile u32*)(base + k * 0x1004);
        s = s * 31 + *p;
        *p = s ^ k;
        ((volatile u8*)p)[4 + (k & 3)] = (u8)s, s += ((volatile u16*)p)[3];
    }
    return s;
}
typedef u32 (*fn2)(u32, u32);
#define VIRT(f) ((fn2)((u32)(f) - 0x8C010000 + 0x10000))
static void semear(u32 fis, u32 n) { for (u32 k = 0; k < n; k += 4) R32(0x80000000 + fis + k) = k * 0x9E3779B1u; }
static void asid(u32 a) { PTEH = a; }

void principal(void) {
    for (u32 k = 0; k < 96; k++) NOTA[k] = 0;
    extern u32 fim_do_programa[];
    for (u32* p = tab[0]; p < fim_do_programa; p++) *p = 0;
    // O que o trabalho daria sem a MMU
    semear(0x0C500000, 100 << 12);
    const u32 certo = trabalho(0x8C500000, 100);
    u32 soma = 0;
    for (u32 k = 0; k < 100 << 12; k += 4) soma = soma * 7 + R32(0x8C500000 + k);
    // O programa em 0x10000 (tarefas 1 e 2), os dados em 0x100000; em 0x200000 cada tarefa tem os seus
    for (u32 t = 0; t < 2; t++) {
        for (u32 k = 0; k < 16; k++) tab[t][16 + k] = (0x0C010000 + (k << 12)) | V | K4 | URO | SH;
        for (u32 k = 0; k < 100; k++) tab[t][256 + k] = (0x0C500000 + ((99 - k) << 12)) | V | K4 | URW;   // de trás para a frente, sem o D
        for (u32 k = 0; k < 16; k++) tab[t][512 + k] = (0x0C600000 + t * 0x10000) | V | K64 | URW | D;    // uma página de 64 KB
        tab[t][600] = 0x0C680000 | V | K4 | KRW | D, tab[t][601] = 0x0C681000 | V | K4 | URO | D;
        tab[t][610] = 0x0C682000 | V | 0 | URW | D;   // de 1 KB
    }
    for (u32 k = 0; k < 64; k++) alta[k] = (0x0C010000 + (k << 12)) | V | K4 | URW | D | SH;
    for (u32 k = 0; k < 8; k++) p3[k] = (0x0C690000 + (k << 12)) | V | K4 | KRW | D | SH;
    for (u32 k = 0; k < 100; k++) for (u32 j = 0; j < 4096; j += 4) R32(0x8C500000 + ((99 - k) << 12) + j) = ((k << 12) + j) * 0x9E3779B1u;
    MMUCR = 0x00000005;   // liga e esvazia
    __asm__ volatile("nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop");
    asid(1);
    const u32 fa = faltas;
    confere(0, VIRT(trabalho)(0x100000, 100), certo);
    u32 s2 = 0;
    for (u32 k = 0; k < 100; k++) for (u32 j = 0; j < 4096; j += 4) s2 = s2 * 7 + R32(0x8C500000 + ((99 - k) << 12) + j);
    confere(1, s2, soma);
    confere(2, primeiras, 100);
    confere(3, faltas - fa > 200, 1);
    // Duas tarefas, o mesmo endereço
    for (u32 v = 0; v < 6; v++) asid(1 + (v & 1)), R32(0x200000 + v * 4) = 0x1000 + v;
    confere(4, R32(0x8C600008), 0x1002), confere(5, R32(0x8C61000C), 0x1003);
    asid(1), R32(0x200020) = 7, asid(2), confere(6, R32(0x200020) == 7, 0), asid(1), confere(7, R32(0x200020), 7);
    // Página criada no primeiro uso, no delay slot, com pré-decremento, em pares de float e no MAC.L
    u32 r;
    __asm__ volatile("mov.l 1f, r1\n    bsr 2f\n    mov.l %1, @-r1\n    bra 3f\n    mov r1, %0\n    .align 2\n1:  .long 0x303004\n2:  rts\n    mov.l @r1, %0\n3:" : "=&r"(r) : "r"(0xCAFE) : "r1", "pr");
    confere(8, r, 0x303000), confere(9, R32(0x8C403000), 0xCAFE);
    u32 x = 0x305000, y = 0x306010;
    R32(0x305008) = 0x3F800000, R32(0x30500C) = 0x40000000, MMUCR |= 4;
    __asm__ volatile("fschg\n    add #8, %0\n    fmov @%0+, dr4\n    fmov dr4, @-%1\n    fschg" : "+r"(x), "+r"(y) : : "fr4", "fr5", "memory");
    confere(10, R32(0x306008) + R32(0x30600C) + x + y, 0x3F800000 + 0x40000000 + 0x305010 + 0x306008);
    R32(0x307FFC) = 3, R32(0x308000) = 5, R32(0x309FFC) = 7, R32(0x30A000) = 11;
    MMUCR |= 4;
    x = 0x307FFC, y = 0x309FFC;
    __asm__ volatile("clrmac\n    mac.l @%0+, @%1+\n    mac.l @%0+, @%1+\n    sts macl, %2" : "+r"(x), "+r"(y), "=r"(r) : : "mach", "macl");
    confere(11, r, 3 * 7 + 5 * 11), confere(12, x + y, 0x308004 + 0x30A004);
    // Só de leitura e só do sistema; a instrução é pulada pela exceção
    u32 pr = proibidas;
    R32(0x259000) = 1;
    confere(13, proibidas - pr, 1), confere(14, ultimo, 0xC0);
    // Página que não existe
    (void)R32(0x2F0000), confere(15, negadas, 1);
    // Modo do usuário: a página do sistema não se lê (R0 fica como estava), a dele sim. Só registradores: a pilha é do sistema.
    R32(0x258000) = 5, R32(0x200040) = 9;
    u32 z;
    pr = proibidas;
    __asm__ volatile("mov.l 1f, r1\n    mov.l 2f, r2\n    mov.l 3f, r3\n    jmp @r3\n    nop\n    .align 2\n1:  .long 0x258000\n2:  .long 0x200040\n3:  .long dentro - 0x8C000000\n"
                     "dentro:\n    mov.l 4f, r4\n    mov #0, r0\n    trapa #0\n    mov.l @r1, r0\n    mov.l @r2, r5\n    trapa #1\n    jmp @r4\n    nop\n    .align 2\n4:  .long fora\nfora:\n    mov r0, %0\n    mov r5, %1"
                     : "=&r"(z), "=&r"(r) : : "r0", "r1", "r2", "r3", "r4", "r5", "t", "memory");
    confere(16, proibidas - pr, 1), confere(17, z, 0), confere(18, r, 9), confere(19, R32(0x258000), 5);
    // Chamada do sistema por endereço ímpar: o tratador devolve no R0 o dobro do R1
    __asm__ volatile("mov.l 1f, r0\n    mov #21, r1\n    jsr @r0\n    nop\n    mov r0, %0\n    bra 2f\n    nop\n    .align 2\n1:  .long 0xFFFFFE01\n2:" : "=r"(r) : : "r0", "r1", "pr", "memory");
    confere(20, chamadas, 1), confere(21, r, 42);
    // Código num endereço com o bit 30, P3, página de 1 KB e as filas de escrita
    semear(0x0C500000, 8 << 12);
    const u32 c2 = trabalho(0x8C500000, 8);
    for (u32 k = 0; k < 8; k++) for (u32 j = 0; j < 4096; j += 4) R32(0x80000000 + (tab[0][256 + k] & 0x1FFFF000) + j) = ((k << 12) + j) * 0x9E3779B1u;
    confere(22, ((fn2)((u32)trabalho - 0x8C010000 + 0x40000000))(0x100000, 8), c2);
    for (u32 k = 0; k < 8; k++) R32(0xC0000FFC + k * 0xFFC) = k + 1;
    confere(23, R32(0x8C690FFC) + R32(0x8C690FFC + 7 * 0xFFC), 9);
    for (u32 k = 0; k < 256; k++) R32(0x262000 + 4 * k) = k * 3;
    confere(24, R32(0x262400 + 40), 30), confere(25, R32(0x8C682000 + 1020), 765);
    u32* f = (u32*)0xE0001240;
    for (u32 k = 0; k < 8; k++) f[k] = 0x5000 + k;
    __asm__ volatile("pref @%0" : : "r"(f) : "memory");
    confere(26, R32(0xAC301240), 0x5000), confere(27, R32(0xAC30125C), 0x5007);
    // Uma página trocada pela gravação associativa, e tudo de novo sem a MMU
    R32(0x30B000) = 1;
    tab[0][0x30B] = (0x0C6A0000) | V | K4 | URW | D, R32(0x8C6A0000) = 77;
    confere(28, R32(0x30B000), 1);
    R32(0xF6000080) = 0x30B000 | 1;
    confere(29, R32(0x30B000), 77);
    MMUCR = 0;
    __asm__ volatile("nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop");
    confere(30, R32(0x0C6A0000), 77);
    for (u32 k = 0; k < 20; k++) MMUCR = 5, asid(1), nova += R32(0x100000), MMUCR = 0;
    NOTA[0] = 1;
    for (;;) {}
}
