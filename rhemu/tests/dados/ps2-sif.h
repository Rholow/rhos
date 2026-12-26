// A partida e o SIF dos programas nossos do EE (ps2-disco.c e ps2-troca.c): entrada, chamadas do kernel, texto e RPC com o IOP.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;
typedef unsigned long long u64;
typedef int s32;
#define R32(a) (*(volatile u32*)(a))
#define R64(a) (*(volatile u64*)(a))
#define SEM(a) ((void*)((u32)(a) | 0x20000000))   // sem cache

void principal(void);
__asm__(".section .text.inicio,\"ax\"\n.globl _start\n_start:\n  lui $sp,0x01f0\n  j principal\n  nop\n"
        ".macro chama n,c\n.globl \\n\n\\n:\n  li $3,\\c\n  syscall\n  jr $31\n  nop\n.endm\n.set noreorder\n"
        "chama SetGsCrt,2\nchama SifSetDma,119\nchama FlushCache,100\n.set reorder\n.text\n");
void SetGsCrt(int, int, int);
int SifSetDma(void*, int);
void FlushCache(int);

static void letra(int c) { *(volatile u8*)0x1000F180 = (u8)c; }
static void texto(const char* s) { while (*s) letra(*s++); }

// ---------------------------------------------------------------- SIF
static u32 recebe[64] __attribute__((aligned(64))), pacote[32] __attribute__((aligned(64))), envia[256] __attribute__((aligned(64))), volta[64] __attribute__((aligned(64)));
static u32 lista[8] __attribute__((aligned(16)));
static void comando(int dados_de, u32 para, u32 tam) {
    volatile u32* p = SEM(pacote);
    p[0] = 64;
    int n = 0;
    (void)dados_de;
    if (tam) lista[0] = (u32)envia, lista[1] = para, lista[2] = tam, lista[3] = 0, n = 1;
    lista[4 * n] = (u32)pacote, lista[4 * n + 1] = R32(0x1000F210), lista[4 * n + 2] = 64, lista[4 * n + 3] = 0x44;
    FlushCache(0);
    SifSetDma(lista, n + 1);
}
static u32 ligar(u32 sid, u32* buf) {   // bind: devolve o servidor
    volatile u32 *p = SEM(pacote), *r = SEM(recebe);
    for (int vez = 0; vez < 1000; vez++) {
        p[2] = 0x80000009, p[3] = 0, p[4] = 1, p[5] = (u32)pacote, p[6] = 1, p[7] = 0, p[8] = sid;
        comando(0, 0, 0);
        while (!(R32(0x1000E010) & 32)) {}
        const u32 s = r[9];
        *buf = r[10];
        r[0] = 0, R32(0x1000E010) = 32;
        if (s) return s;
    }
    return 0;
}
static void chamar(u32 s, u32 buf, u32 f, u32 tam, u32 tam_volta) {
    volatile u32* p = SEM(pacote);
    p[2] = 0x8000000A, p[3] = 0, p[4] = 1, p[5] = (u32)pacote, p[6] = 1, p[7] = 0, p[8] = f, p[9] = tam, p[10] = (u32)volta, p[11] = tam_volta, p[12] = 0, p[13] = s;
    comando(1, buf, tam);
    while (p[2]) {}   // sem função de fim: o pacote volta a zero
}

