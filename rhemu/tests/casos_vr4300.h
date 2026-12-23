// RH-Emu — casos de teste do VR4300 (S5), iguais no gerador do gabarito (C, roda no qemu-mips64) e no teste (C++).
// Cada caso é uma instrução com $8–$11, HI, LO, f0, f2, f4, f6, FCR31 e 16 bytes de memória (base em $12).
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
#include <cstring>
#else
void* memset(void*, int, size_t);
#endif

typedef struct {
    uint64_t r[4], hi, lo, f[4];
    uint32_t fcr, inst;
    uint8_t mem[16];
} CasoVr;
enum { kPorInst = 32 };

// Bit 31 = palavra (entradas de 32 bits com sinal), 30 = soma que não pode estourar.
#define CW 0x80000000u
#define CS 0x40000000u
static const uint32_t kInstVr[] = {
    // SPECIAL: função (e bit 8 = usa sa)
    0x100 | CW, 0x102 | CW, 0x103 | CW, 0x04 | CW, 0x06 | CW, 0x07 | CW, 0x10, 0x11, 0x12, 0x13, 0x14, 0x16, 0x17, 0x18 | CW, 0x19 | CW,
    0x1A | CW, 0x1B | CW, 0x1C, 0x1D, 0x1E, 0x1F, 0x20 | CW | CS, 0x21 | CW, 0x22 | CW | CS, 0x23 | CW, 0x24, 0x25, 0x26, 0x27, 0x2A, 0x2B,
    0x2C | CS, 0x2D, 0x2E | CS, 0x2F, 0x138, 0x13A, 0x13B, 0x13C, 0x13E, 0x13F,
    // imediatos: 0x200 | op
    0x208 | CW | CS, 0x209 | CW, 0x20A, 0x20B, 0x20C, 0x20D, 0x20E, 0x20F, 0x218 | CS, 0x219,
    // memória: 0x400 | op
    0x41A, 0x41B, 0x420, 0x421, 0x422, 0x423, 0x424, 0x425, 0x426, 0x427, 0x428, 0x429, 0x42A, 0x42B, 0x42C, 0x42D, 0x42E, 0x431, 0x435, 0x437,
    0x439, 0x43D, 0x43F,
    // COP1: 0x800 | fmt << 6 | função
    0x800, 0x840, 0x880, 0x900, 0x940,
#define FMT(f, x) 0x800 | (f) << 6 | (x)
#define DUAS(x) FMT(16, x), FMT(17, x)
    DUAS(0), DUAS(1), DUAS(2), DUAS(3), DUAS(4), DUAS(5), DUAS(6), DUAS(7), DUAS(8), DUAS(9), DUAS(10), DUAS(11), DUAS(12), DUAS(13), DUAS(14), DUAS(15),
    FMT(17, 32), FMT(20, 32), FMT(21, 32), FMT(16, 33), FMT(20, 33), FMT(21, 33), DUAS(36), DUAS(37),
    DUAS(48), DUAS(49), DUAS(50), DUAS(51), DUAS(52), DUAS(53), DUAS(54), DUAS(55), DUAS(58), DUAS(60), DUAS(62),
};
enum { kNumVr = sizeof kInstVr / sizeof kInstVr[0] };

static uint32_t semente_vr;
static uint32_t sorte(void) {  // xorshift
    semente_vr ^= semente_vr << 13, semente_vr ^= semente_vr >> 17, semente_vr ^= semente_vr << 5;
    return semente_vr;
}
static uint64_t inteiro(void) {
    const uint64_t v = (uint64_t)sorte() << 32 | sorte();
    switch (sorte() % 6) {
        case 0: return sorte() % 40;
        case 1: return (uint64_t)0 - sorte() % 40;
        case 2: return 1ull << (sorte() % 64);
        case 3: return (uint64_t)(int64_t)(int32_t)v;
        case 4: return sorte() & 1 ? 0x8000000000000000ull : 0x7FFFFFFFFFFFFFFFull;
        default: return v;
    }
}
static uint64_t real(int duplo) {
    static const uint32_t e[] = {0, 0x80000000u, 0x3F800000u, 0xBF800000u, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0x4F000000u, 0xCF000000u, 0x5F000000u, 0x3F000000u, 0x7F7FFFFFu};
    union { float f; uint32_t u; } s;
    union { double d; uint64_t u; } d;
    switch (sorte() % 5) {
        case 0: s.u = e[sorte() % 12]; break;
        case 1: s.f = (float)((int32_t)(sorte() % 4001) - 2000) / 8.0f; break;
        case 2: s.f = (float)(int32_t)sorte(); break;
        case 3: s.u = (sorte() & 0x807FFFFF) | (96 + sorte() % 64) << 23; break;
        default: s.u = (sorte() & 0x807FFFFF) | (1 + sorte() % 253) << 23; break;
    }
    if (!duplo) return (uint64_t)sorte() << 32 | s.u;
    d.u = 0x7FF8000000000000ull;
    if ((s.u & 0x7FFFFFFF) <= 0x7F800000) d.d = s.f;
    if (sorte() & 1 && d.u << 1 && (d.u >> 52 & 0x7FF) != 0x7FF) d.u ^= sorte() & 0x1FFFFFFF;
    return d.u;
}

static void gerar_vr(int n, CasoVr* c) {
    const uint32_t k = kInstVr[n / kPorInst], op = k & 0xFFF;
    const uint32_t a = 8 + (uint32_t)(n & 3);
    int j;
    memset(c, 0, sizeof *c);
    semente_vr = 0x9E3779B9u * (uint32_t)(n + 1);
    for (j = 0; j < 4; j++) c->r[j] = inteiro();
    c->hi = inteiro(), c->lo = inteiro();
    for (j = 0; j < 16; j++) c->mem[j] = (uint8_t)(sorte() >> 8);
    const uint32_t rt = 8 + sorte() % 4, rd = 8 + sorte() % 4, sa = sorte() % 32, im = sorte() & 0xFFFF;
    if (k & CS) for (j = 0; j < 4; j++) c->r[j] = (uint64_t)((int64_t)c->r[j] >> 2);
    if (k & CW) for (j = 0; j < 4; j++) c->r[j] = (uint64_t)((int64_t)(int32_t)c->r[j] >> (k & CS ? 2 : 0));
    if (op < 0x200) {
        const uint32_t fn = op & 63;
        c->inst = (op & 0x100 ? 0 : a << 21) | rt << 16 | rd << 11 | (op & 0x100 ? sa << 6 : 0) | fn;
        if (fn == 0x10 || fn == 0x12) c->inst = rd << 11 | fn;
        if (fn == 0x11 || fn == 0x13) c->inst = a << 21 | fn;
        if (fn >= 0x18 && fn < 0x20) c->inst = a << 21 | rt << 16 | fn;
        if (fn >= 0x1A && fn < 0x20 && fn != 0x1C && fn != 0x1D) {  // divisão por zero e estouro ficam de fora
            uint64_t* t = &c->r[rt - 8];
            if ((k & CW ? (uint64_t)(uint32_t)*t : *t) == 0 || *t + 1 == 0) *t = 7;
        }
    } else if (op < 0x400) {
        c->inst = (op & 63) << 26 | ((op & 63) == 15 ? 0 : a << 21) | rt << 16 | im;
    } else if (op < 0x800) {
        const uint32_t o = op & 63;
        uint32_t off = sorte() % 16;
        const int fpu = (o & 0x33) == 0x31;
        if (o == 0x21 || o == 0x25 || o == 0x29) off &= 14;
        if (o == 0x23 || o == 0x27 || o == 0x2B || o == 0x31 || o == 0x39) off &= 12;
        if (o == 0x35 || o == 0x37 || o == 0x3D || o == 0x3F) off &= 8;
        for (j = 0; j < 4; j++) c->f[j] = real(1);
        c->inst = o << 26 | 12u << 21 | (fpu ? 2 * (rt - 8) : rt) << 16 | off;
    } else {
        const uint32_t fmt = op >> 6 & 31, fn = op & 63, duplo = fmt == 17 || fmt == 1 || fmt == 5 || (fmt == 16 && fn >= 48 && 0);
        for (j = 0; j < 4; j++) c->f[j] = fmt >= 20 ? inteiro() : real((int)duplo);
        c->fcr = (sorte() & 3) | (sorte() & 0x800000);
        c->inst = 0x11u << 26 | fmt << 21 | (rt - 8) * 2 << 16 | (rd - 8) * 2 << 11 | (sa & 3) * 2 << 6 | fn;
        if (fmt < 16) c->inst = 0x11u << 26 | fmt << 21 | (fmt == 2 ? rt : rt) << 16 | (fmt == 2 ? 31 : (rd - 8) * 2) << 11;
        else if (fn >= 48) c->inst &= ~(31u << 6);
        else if (fn >= 4) c->inst &= ~(31u << 16);
    }
}
