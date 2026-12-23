// RH-Emu — casos de teste do ARMv5TE (DS) e do ARMv6K com VFPv2 (3DS), S5: iguais no gerador do gabarito (C, no
// qemu-arm) e no teste (C++). Cada caso é uma instrução com r0–r7, r8 (posição na memória), CPSR, FPSCR, s0–s7 e 32
// bytes de memória.
#include <stdint.h>

typedef struct {
    uint32_t r[9], cpsr, fpscr, s[8], mem[8], inst;
} CasoArm;
enum { kPalavrasArm = 27, kPorArm = 32 };
typedef struct { uint32_t base, livres, tipo; } MoldeArm;

enum { T_ = 1, V6_ = 2, LONGO_ = 4, FS_ = 8, FD_ = 16, FI_ = 32, DES_ = 64, LISTA_ = 128 };  // DES = desalinhado
#define DAM 0x00077007u
#define TRES(b, op) {(b) | (op) << 5, DAM, V6_}
#define PAR(k) TRES(0xE6000F10 | (k) << 20, 0), TRES(0xE6000F10 | (k) << 20, 1), TRES(0xE6000F10 | (k) << 20, 2), \
               TRES(0xE6000F10 | (k) << 20, 3), TRES(0xE6000F10 | (k) << 20, 4), TRES(0xE6000F10 | (k) << 20, 7)
#define EXT(k) {0xE6000070 | (k) << 20, 0x00077C07, V6_}, {0xE60F0070 | (k) << 20, 0x7C07, V6_}
#define SDN 0x004330A3u
#define DDN 0x00033003u
#define CONTA(b) {(b) | 0xA00, SDN, V6_ | FS_}, {(b) | 0xB00, DDN, V6_ | FD_}
#define UMA(b) {(b) | 0xA00, 0x00403023, V6_ | FS_}, {(b) | 0xB00, 0x3003, V6_ | FD_}
static const MoldeArm kMoldesArm[] = {
    // o que já havia no ARMv4: contas, multiplicação, memória
    {0xE0000000, 0x01F77FE7, 0}, {0xE0000010, 0x01F77767, 0}, {0xE2000000, 0x01F77FFF, 0}, {0xE0100000, 0x00E77FE7, 0},
    {0xE0000090, 0x00377707, 0}, {0xE0800090, 0x00777707, LONGO_},
    {0xE5980000, 0x700C, 0}, {0xE5D80000, 0x700F, 0}, {0xE5880000, 0x700C, 0}, {0xE5C80000, 0x700F, 0},
    {0xE1D800B0, 0x700E, 0}, {0xE1D800D0, 0x700F, 0}, {0xE1D800F0, 0x700E, 0}, {0xE1C800B0, 0x700E, 0}, {0xE4980004, 0x00807000, 0},
    {0xE8980000, 0xF, LISTA_}, {0xE8B80000, 0xF, LISTA_}, {0xE8880000, 0xF0, LISTA_}, {0xE8A80000, 0xF0, LISTA_},
    // ARMv5TE
    {0xE16F0F10, 0x7007, 0}, {0xE1000050, 0x00677007, 0}, {0xE1000080, 0x00277767, 0}, {0xE1400080, 0x00077767, LONGO_}, {0xE1600080, 0x00077767, 0},
    {0xE1C800D0, 0x6008, 0}, {0xE1C800F0, 0x6008, 0}, {0xE16800D8, 0x6000, 0}, {0xE0C800F8, 0x6000, 0}, {0xE04800D8, 0x6000, 0},
    // ARMv6
    {0xE5980000, 0x700F, V6_ | DES_}, {0xE5880000, 0x700F, V6_ | DES_}, {0xE1D800B0, 0x700F, V6_ | DES_}, {0xE1D800F0, 0x700F, V6_ | DES_}, {0xE1C800B0, 0x700F, V6_ | DES_},
    {0xE0400090, 0x00077707, V6_ | LONGO_},
    PAR(1u), PAR(2u), PAR(3u), PAR(5u), PAR(6u), PAR(7u), EXT(8u), EXT(10u), EXT(11u), EXT(12u), EXT(14u), EXT(15u),
    {0xE6A00010, 0x001F7FC7, V6_}, {0xE6E00010, 0x001F7FC7, V6_}, {0xE6A00F30, 0x000F7007, V6_}, {0xE6E00F30, 0x000F7007, V6_},
    {0xE6800010, 0x00077FC7, V6_}, {0xE6800FB0, DAM, V6_}, {0xE6BF0F30, 0x7007, V6_}, {0xE6BF0FB0, 0x7007, V6_}, {0xE6FF0FB0, 0x7007, V6_},
    {0xE7000010, 0x00077767, V6_}, {0xE700F010, 0x00070767, V6_}, {0xE7400010, 0x00077767, V6_ | LONGO_}, {0xE7500010, 0x00077727, V6_},
    {0xE750F010, 0x00070727, V6_}, {0xE75000D0, 0x00077727, V6_}, {0xE7800010, 0x00077707, V6_}, {0xE780F010, 0x00070707, V6_},
    // VFPv2
    CONTA(0xEE000000), CONTA(0xEE000040), CONTA(0xEE100000), CONTA(0xEE100040), CONTA(0xEE200000), CONTA(0xEE200040), CONTA(0xEE300000), CONTA(0xEE300040), CONTA(0xEE800000),
    UMA(0xEEB00040), UMA(0xEEB000C0), UMA(0xEEB10040), UMA(0xEEB100C0), UMA(0xEEB40040), UMA(0xEEB400C0),
    {0xEEB50A40, 0x00403080, V6_ | FS_}, {0xEEB50B40, 0x3080, V6_ | FD_}, {0xEEB70AC0, 0x3023, V6_ | FS_}, {0xEEB70BC0, 0x00403003, V6_ | FD_},
    {0xEEB80A40, 0x004030A3, V6_ | FI_}, {0xEEB80B40, 0x30A3, V6_ | FI_}, {0xEEBC0A40, 0x004130A3, V6_ | FS_}, {0xEEBC0B40, 0x00413083, V6_ | FD_},
    {0xEE000A10, 0x00137080, V6_ | FS_}, {0xEE000B10, 0x00337000, V6_ | FS_}, {0xEC410B10, 0x00167003, V6_ | FS_}, {0xEEF1FA10, 0, V6_ | FS_}, {0xEEF10A10, 0x7000, V6_ | FS_},
    {0xED980A00, 0x00403003, V6_ | FS_}, {0xED980B00, 0x3002, V6_ | FS_}, {0xED880A00, 0x00403003, V6_ | FS_}, {0xED180A01, 0x3001, V6_ | FS_}, {0xECB80A03, 0x00001000, V6_ | FS_}, {0xECB80B04, 0x1000, V6_ | FS_}, {0xED280A02, 0x3000, V6_ | FS_},
    // Thumb
    {0x0000, 0x1FFF, T_}, {0x1800, 0x07FF, T_}, {0x2000, 0x1FFF, T_}, {0x4000, 0x03FF, T_}, {0xB200, 0x00FF, T_ | V6_}, {0xBA00, 0x007F, T_ | V6_}, {0xBAC0, 0x003F, T_ | V6_},
};
enum { kNumArm = sizeof kMoldesArm / sizeof kMoldesArm[0] };

static uint32_t semente_arm;
static uint32_t sorte_arm(void) {
    semente_arm ^= semente_arm << 13, semente_arm ^= semente_arm >> 17, semente_arm ^= semente_arm << 5;
    return semente_arm;
}
static uint32_t inteiro_arm(void) {
    const uint32_t v = sorte_arm(), k = sorte_arm() % 7;
    if (k == 0) return v % 40;
    if (k == 1) return 0u - v % 40;
    if (k == 2) return 1u << (v & 31);
    if (k == 3) return v & 1 ? 0x80000000u : 0x7FFFFFFFu;
    if (k == 4) return v & 1 ? 0x80008000u : 0x7FFF8000u;
    return v;
}
static uint32_t real_arm(void) {
    static const uint32_t e[] = {0, 0x80000000u, 0x3F800000u, 0xBF800000u, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0x4F000000u, 0xCF000000u, 0x4F800000u, 0x3F000000u, 0x7F7FFFFFu};
    const uint32_t v = sorte_arm(), k = sorte_arm() % 4;
    if (k == 0) return e[v % 12];
    if (k == 1) return (v & 0x80FF0000) | (126 + v % 9) << 23;
    if (k == 2) return (v & 0x807FFFFF) | (96 + sorte_arm() % 64) << 23;
    return (v & 0x807FFFFF) | (1 + sorte_arm() % 253) << 23;
}

// Falso = o caso não é desta variante.
static int gerar_arm(int n, int v6, CasoArm* c) {
    const MoldeArm* k = &kMoldesArm[n / kPorArm];
    int j;
    if ((k->tipo & V6_) && !v6) return 0;
    semente_arm = 0x9E3779B9u * (uint32_t)(n + 1);
    for (j = 0; j < 8; j++) c->r[j] = inteiro_arm();
    c->r[8] = 8;
    c->cpsr = (sorte_arm() & 0xF8000000) | (v6 ? sorte_arm() & 0xF0000 : 0);
    c->fpscr = (sorte_arm() & 0xF1C00000) | 0x02000000;  // sempre com o NaN padrão, como no 3DS
    for (j = 0; j < 8; j++) c->s[j] = k->tipo & FI_ ? inteiro_arm() : real_arm();
    if (k->tipo & FD_)
        for (j = 0; j < 8; j += 2) {  // de um simples para um duplo próximo
            const uint32_t v = c->s[j], ex = v >> 23 & 255;
            c->s[j + 1] = (v & 0x80000000) | (ex == 255 ? 0x7FF : ex ? ex + 896 : 0) << 20 | (v & 0x7FFFFF) >> 3;
            c->s[j] = v << 29 | (ex && ex != 255 && (v & 1) ? sorte_arm() & 0x1FFFFFFF : 0);
        }
    for (j = 0; j < 8; j++) c->mem[j] = sorte_arm();
    uint32_t i = k->base | (sorte_arm() & k->livres);
    if ((k->tipo & LONGO_) && ((i >> 16 ^ i >> 12) & 15) == 0) i ^= 1u << 12;
    if ((k->tipo & LONGO_) && k->base == 0xE0800090 && (((i >> 16 ^ i) & 15) == 0 || ((i >> 12 ^ i) & 15) == 0)) i = (i & ~15u) | ((i >> 16 & 7) != 1 && (i >> 12 & 7) != 1 ? 1 : (i >> 16 & 7) != 2 && (i >> 12 & 7) != 2 ? 2 : 3);
    if ((k->tipo & LISTA_) && !(i & 0xFFFF)) i |= 1u << (k->livres & 1 ? 0 : 4);
    if (k->base == 0xE0000000 || k->base == 0xE0000010 || k->base == 0xE2000000)
    {
        if ((i >> 23 & 3) == 2) i = (i | 1u << 20) & ~0xF000u;  // TST..CMN: sem S são outras instruções, e não têm destino
        if ((i >> 21 & 13) == 13) i &= ~0xF0000u;               // MOV e MVN: sem o primeiro número
    }
    if ((k->base == 0xE0100000) && (i >> 23 & 3) == 2) i &= ~0xF000u;
    if (k->base == 0xE0000090 && !(i >> 21 & 1)) i &= ~0xF000u;
    if (k->base == 0xE1600080 || (k->base == 0xE1000080 && (i & 0x00200020) == 0x00200020)) i &= ~0xF000u;  // só o produto
    if (k->base == 0xEC410B10 && (i >> 12 & 7) == (i >> 16 & 7)) i ^= 1u << 12;
    c->inst = i;
    return 1;
}
#define EH_THUMB(n) (kMoldesArm[(n) / kPorArm].tipo & T_)
