// RH-Emu — gera tests/dados/arm-v5.txt e arm-v6.txt: roda cada caso de casos_arm.h no qemu e grava só o que mudou.
// Refazer (na nuvem), com V=5 e -cpu arm946, e com V=6 e -cpu arm1176:
//   arm-none-eabi-gcc -DV6=0 -O1 -march=armv5te -marm -nostdlib -static -ffreestanding -o /tmp/ouro tests/dados/arm-ouro.c -lgcc
//   qemu-arm -cpu arm946 /tmp/ouro > tests/dados/arm-v5.txt
#include <stddef.h>

#include "../casos_arm.h"

static long kernel(long n, long a, long b, long c, long d, long e, long f) {
    register long r7 __asm__("r7") = n, r0 __asm__("r0") = a, r1 __asm__("r1") = b, r2 __asm__("r2") = c;
    register long r3 __asm__("r3") = d, r4 __asm__("r4") = e, r5 __asm__("r5") = f;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2), "r"(r3), "r"(r4), "r"(r5) : "memory");
    return r0;
}
void* memcpy(void* d, const void* o, size_t n) { for (size_t k = 0; k < n; k++) ((volatile uint8_t*)d)[k] = ((const uint8_t*)o)[k]; return d; }
static uint8_t saida[1 << 20];
static long tam;
// Em texto hexadecimal, uma linha por caso.
static void grava(const void* p, int n) {
    for (int k = 0; k < n; k++) {
        const uint8_t v = ((const uint8_t*)p)[k];
        saida[tam++] = (uint8_t)"0123456789abcdef"[v >> 4], saida[tam++] = (uint8_t)"0123456789abcdef"[v & 15];
    }
}

void rodar(CasoArm* c, void* codigo);
#if V6
#define FP(x) x
#else
#define FP(x) ""
#endif
__asm__(
    ".text\n.arm\n.fpu vfpv2\n.globl rodar\nrodar:\n"
    "push {r4-r11,lr}\npush {r0,r1}\n"
    FP("ldr r2,[r0,#40]\nvmsr fpscr,r2\nadd r2,r0,#44\nvldmia r2,{s0-s7}\n")
    "ldr r2,[r0,#36]\nmsr cpsr_f,r2\n" FP("msr cpsr_s,r2\n")
    "mov r9,r0\nmov r12,r1\nldmia r9,{r0-r8}\nadd r9,r9,#76\nadd r8,r8,r9\n"
    "mov lr,pc\nbx r12\n"
    "ldr r9,[sp]\nstmia r9!,{r0-r7}\nadd r1,r9,#44\nsub r8,r8,r1\nstr r8,[r9]\nmrs r2,cpsr\nstr r2,[r9,#4]\n"
    FP("vmrs r2,fpscr\nstr r2,[r9,#8]\nadd r2,r9,#12\nvstmia r2,{s0-s7}\n")
    "pop {r0,r1}\npop {r4-r11,pc}\n");

static uint8_t pilha[65536] __attribute__((aligned(16), used));
__attribute__((used)) static void tudo(void) {
    uint32_t* cod = (uint32_t*)kernel(192, 0, 1 << 18, 7, 0x22, -1, 0);
    int n, j;
    for (n = 0; n < kNumArm * kPorArm; n++) {
        CasoArm a, b;
        if (!gerar_arm(n, V6, &a)) continue;
        b = a;
        if (EH_THUMB(n)) cod[2 * n] = a.inst | 0x47700000;
        else cod[2 * n] = a.inst, cod[2 * n + 1] = 0xE12FFF1E;
        rodar(&b, (uint8_t*)(cod + 2 * n) + (EH_THUMB(n) ? 1 : 0));
        b.cpsr &= 0xF80F0000, b.fpscr &= 0xF3C00000;
        int q = 0;
        const uint32_t *x = (uint32_t*)&a, *y = (uint32_t*)&b;
        for (j = 0; j < kPalavrasArm; j++) q += x[j] != y[j];
        grava((uint8_t[]){(uint8_t)q}, 1);
        for (j = 0; j < kPalavrasArm; j++)
            if (x[j] != y[j]) grava((uint8_t[]){(uint8_t)j}, 1), grava(y + j, 4);  // em ordem pequena
        saida[tam++] = '\n';
    }
    kernel(4, 1, (long)saida, tam, 0, 0, 0);
    kernel(248, 0, 0, 0, 0, 0, 0);
}
__attribute__((naked)) void _start(void) { __asm__("ldr sp,=pilha+65536\nb tudo\n.ltorg"); }
