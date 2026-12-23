// RH-Emu — gera tests/dados/vr4300-ouro.txt: roda cada caso de casos_vr4300.h num R4000 do qemu e grava só o que
// mudou. Refazer (na nuvem):
//   mips64-linux-gnuabi64-gcc -O1 -mips3 -mabi=64 -static -nostdlib -ffreestanding -fno-pic -mno-abicalls -o /tmp/ouro tests/dados/vr4300-ouro.c
//   qemu-mips64 -cpu R4000 /tmp/ouro > tests/dados/vr4300-ouro.txt

#include "../casos_vr4300.h"

static long kernel(long n, long a, long b, long c, long d, long e, long f) {
    register long v0 __asm__("$2") = n, a0 __asm__("$4") = a, a1 __asm__("$5") = b, a2 __asm__("$6") = c, a3 __asm__("$7") = d;
    register long a4 __asm__("$8") = e, a5 __asm__("$9") = f;
    __asm__ volatile("syscall" : "+r"(v0), "+r"(a3) : "r"(a0), "r"(a1), "r"(a2), "r"(a4), "r"(a5)
                     : "$1", "$3", "$10", "$11", "$12", "$13", "$14", "$15", "$24", "$25", "hi", "lo", "memory");
    return v0;
}
void* memset(void* d, int v, size_t n) { for (size_t k = 0; k < n; k++) ((volatile uint8_t*)d)[k] = (uint8_t)v; return d; }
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

void rodar(CasoVr* c, void* codigo);
__asm__(
    ".text\n.set noreorder\n.set noat\n.globl rodar\n.ent rodar\nrodar:\n"
    "daddiu $29,$29,-32\nsd $31,0($29)\nsd $16,8($29)\nmove $16,$4\nmove $25,$5\n"
    "ld $8,32($16)\nmthi $8\nld $8,40($16)\nmtlo $8\n"
    "ldc1 $f0,48($16)\nldc1 $f2,56($16)\nldc1 $f4,64($16)\nldc1 $f6,72($16)\nlw $8,80($16)\nctc1 $8,$31\n"
    "daddiu $12,$16,88\nld $8,0($16)\nld $9,8($16)\nld $10,16($16)\nld $11,24($16)\njalr $25\nnop\n"
    "sd $8,0($16)\nsd $9,8($16)\nsd $10,16($16)\nsd $11,24($16)\nmfhi $8\nsd $8,32($16)\nmflo $8\nsd $8,40($16)\n"
    "sdc1 $f0,48($16)\nsdc1 $f2,56($16)\nsdc1 $f4,64($16)\nsdc1 $f6,72($16)\ncfc1 $8,$31\nsw $8,80($16)\nctc1 $0,$31\n"
    "ld $31,0($29)\nld $16,8($29)\njr $31\ndaddiu $29,$29,32\n.end rodar\n.set reorder\n.set at\n");

void __start(void) {
    uint32_t* cod = (uint32_t*)kernel(5009, 0, 65536, 7, 0x802, -1, 0);
    int n, j, uso = 0;
    for (n = 0; n < kNumVr * kPorInst; n++) {
        CasoVr a, b;
        gerar_vr(n, &a);
        b = a;
        if (uso + 4 > 16384) uso = 0;
        cod[uso] = a.inst, cod[uso + 1] = 0x03E00008, cod[uso + 2] = 0;
        rodar(&b, cod + uso);
        uso += 4;
        b.fcr &= 0x0183000F & ~0x7Cu;
        // Palavras de 32 bits que mudaram: nº, e (índice, valor em ordem grande) de cada uma.
        int q = 0;
        const uint32_t *x = (uint32_t*)&a, *y = (uint32_t*)&b;
        for (j = 0; j < (int)sizeof a / 4; j++) q += x[j] != y[j];
        grava((uint8_t[]){(uint8_t)q}, 1);
        for (j = 0; j < (int)sizeof a / 4; j++)
            if (x[j] != y[j]) grava((uint8_t[]){(uint8_t)j}, 1), grava(y + j, 4);
        saida[tam++] = '\n';
    }
    kernel(5001, 1, (long)saida, tam, 0, 0, 0);
    kernel(5205, 0, 0, 0, 0, 0, 0);
}
