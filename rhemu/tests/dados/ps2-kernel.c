// Programas nossos para o teste das buscas na memória do kernel (tests/teste_ps2_kernel.cpp, Prompt P1): o que um jogo comercial faz antes
// de ligar o SIF. Cada variante é um programa; nenhum laço tem tempo máximo, então, se a busca não acabar, a tela nunca liga.
//   0  controle: não busca nada.
//   1  a tabela de chamadas do sistema, como o Budokai 3 (D-625): o programa põe duas funções dele com SetSyscall, a 0x83 (FindAddress) e a
//      0x5A (Copy), e acha a tabela procurando os ENDEREÇOS delas na memória do kernel: 0x20C = 4 * 0x83 e 0x168 = 4 * 0x5A.
//   2  o mesmo pela FindAddress do próprio kernel, e o que as bibliotecas fazem depois: ler a tabela por 0x800002F0, chamar a função que
//      estava lá, trocar um número que o kernel não usa e escrever fora da tabela.
//   3  procura código do kernel pelo conteúdo, palavras exatas, com a mesma volta sem saída.
//   4  idem, com pares de valor e máscara.
//   5  idem, com o padrão embaralhado: um formato que ninguém de fora adivinha.
//   6  uma espera comum: a variável muda quando o alarme toca, 8 s depois. Não é laço sem saída.
//   7  procura pela FindAddress do kernel dois valores que ninguém pôs na tabela: o laço só tem chamadas do sistema.
// Montado por ps2-disco.sh, que grava ps2-kernel.hpp.
#include "ps2-sif.h"
#define NI __attribute__((noinline))
__asm__(".set noreorder\nchama SetSyscall,116\nchama Copia,0x5A\nchama Procura,0x83\nchama SetAlarm,252\nchama Nova,0x50\nchama GetCop0,99\n.set reorder\n");
void SetSyscall(int, void*);
int Copia(void*, const void*, int);
u32 Procura(u32, u32, u32);
int SetAlarm(int, void*, void*);
int Nova(int);
int GetCop0(int);

// As bibliotecas comparam com sinal: de 0x80000000 a 0x80080000, sim; de 4 a 0x80080000, não entra.
NI static u32 minha_procura(s32 de, s32 ate, u32 valor) {
    for (; de < ate; de += 4) if (*(volatile u32*)de == valor) return (u32)de;
    return 0;
}
NI static int minha_copia(u32* para, const u32* de, int n) { for (n >>= 2; n > 0; n--) *para++ = *de++; return 0; }
NI static int nova(int x) { return 3 * x; }

// A volta do retrato do log: avança a âncora que está atrás até as duas darem o mesmo começo. Se nenhuma existe, não acaba.
#define VOLTA(F, P1, D1, P2, D2) ({ \
    u32 a_ = F(0x80000000u, 0x80080000u, P1), b_ = F(0x80000000u, 0x80080000u, P2); \
    while (a_ - D1 != b_ - D2) { \
        if (a_ - D1 < b_ - D2) a_ = F(a_ + 4, 0x80080000u, P1); \
        else b_ = F(b_ + 4, 0x80080000u, P2); \
    } \
    a_ - D1; })

#if VARIANTE >= 3 && VARIANTE <= 5
#if VARIANTE == 4
#define N 16   // oito pares
static const u32 p1[N] = {0x27BDFFC0, 0xFFFFFFC0, 0xFFBF0030, 0xFFFF0000, 0x3C028001, 0xFFFF0000, 0x00000000, 0, 0x8C420000, 0xFFE00000, 0x00021080, 0xFFFFFFFF, 0x0C000000, 0xFC000000, 0x24040007, 0xFFFF00FF};
static const u32 p2[N] = {0x3C048007, 0xFFFF0000, 0x24840000, 0xFFFF0000, 0x00000000, 0, 0xDFBF0030, 0xFFFF0000, 0x03E00008, 0xFFFFFFFF, 0x27BD0040, 0xFFFFFFC0, 0x40046000, 0xFFFFFFFF, 0x30840001, 0xFFFFFFFF};
#define BATE(p, k, w) (((w)[(k) / 2] & (p)[(k) + 1]) == (p)[k])
#define PASSO 2
#else
#define N 10
#define X(v) (VARIANTE == 5 ? (v) ^ 0x5A5A1234u : (v))
static const u32 p1[N] = {X(0x27BDFFC0), X(0xFFBF0030), X(0x3C028001), X(0x8C421F80), X(0x00021080), X(0x0C000123), X(0x24040007), X(0x0040202D), X(0x1040000A), X(0x00000001)};
static const u32 p2[N] = {X(0x3C048007), X(0x24841000), X(0xDFBF0030), X(0x03E00008), X(0x27BD0040), X(0x40046000), X(0x30840001), X(0x14800003), X(0x42000038), X(0x00000002)};
#define BATE(p, k, w) ((w)[k] == X((p)[k]))
#define PASSO 1
#endif
NI static u32 achar_codigo(s32 de, s32 ate, const u32* p) {
    for (; de < ate; de += 4) {
        const volatile u32* w = (const volatile u32*)de;
        int k = 0;
        while (k < N && BATE(p, k, w)) k += PASSO;
        if (k >= N) return (u32)de;
    }
    return 0;
}
#endif

static volatile int tocou;
static void alarme(int id, int tempo, void* arg) { (void)id, (void)tempo, (void)arg, tocou++; }

void principal(void) {
#if VARIANTE == 1
    SetSyscall(0x5A, (void*)minha_copia);
    SetSyscall(0x83, (void*)minha_procura);
    const u32 t = VOLTA(Procura, (u32)minha_procura, 0x20C, (u32)minha_copia, 0x168);
    texto(((u32*)t)[0x83] == (u32)minha_procura && ((u32*)t)[0x5A] == (u32)minha_copia ? "tabela certa\n" : "tabela ERRADA\n");
    SetSyscall((int)(0x80002F88u - t) >> 2, (void*)0x80074000);    // o remendo fora da tabela, como as bibliotecas
    texto(R32(0x80002F88) == 0x80074000 ? "remendo certo\n" : "remendo ERRADO\n");
#elif VARIANTE == 2
    SetSyscall(0x5A, (void*)minha_copia);
    const u32 t = Procura(0x80000000u, 0x80080000u, (u32)minha_copia) - 0x168;
    const u32 lido = R32(0x800002F0) << 16 | (R32(0x800002F8) & 0xFFFF);
    texto(t == lido ? "tabela certa\n" : "tabela ERRADA\n");
    int validos = 0;
    for (int k = 0; k < 256; k++) { const u32 e = ((u32*)t)[k]; validos += k == 0x5A || (e >= 0x80010000u && e < 0x80020000u && !(e & 3) && R32(e) == (0x24030000u | (u32)k)); }
    texto(validos == 256 ? "chamadas certas\n" : "chamadas ERRADAS\n");
    // A função que estava na tabela, chamada direto e depois de trocada por outra que a chama.
    texto(((int (*)(void))((u32*)t)[0x7F])() == 0x2000000 ? "original certa\n" : "original ERRADA\n");
    SetSyscall(0x50, (void*)nova);
    texto(Nova(14) == 42 ? "nova certa\n" : "nova ERRADA\n");
    static u32 de[4] = {1, 2, 3, 4};
    Copia((void*)0x80076000, de, 16);
    texto(R32(0x80076008) == 3 ? "copia certa\n" : "copia ERRADA\n");
    // O que não é registrador não pode parecer um: a ROM (sem a BIOS, zero) no endereço que termina como o D_CTRL.
    texto(R32(0x1000E000) && !R32(0x1FC0E000) && GetCop0(15) == 0x2E20 ? "leituras certas\n" : "leituras ERRADAS\n");
    const u32 agora2 = R32(0x10001000), agora3 = R32(0x10001800);   // os relógios 2 e 3, que o kernel deixa contando
    while (R32(0x10001000) == agora2 || R32(0x10001800) == agora3) {}
    texto("relógios certos\n");
#elif (VARIANTE >= 3 && VARIANTE <= 5) || VARIANTE == 7
#if VARIANTE == 7
    const u32 f = VOLTA(Procura, 0x114440, 0x20C, 0x114408, 0x168);
#else
    const u32 f = VOLTA(achar_codigo, p1, 0x20C, p2, 0x168);
#endif
    texto("passou da busca\n");
    // O remendo que um jogo poria ali, e a função remendada.
    for (int k = 0; k < 40; k++) ((volatile u32*)f)[k] = 0x0000000D;   // break: se rodar, o console para
    FlushCache(0), FlushCache(2);
    texto(((int (*)(int))f)(7) == 0 ? "chamada certa\n" : "chamada ERRADA\n");
#elif VARIANTE == 6
    SetAlarm(65000, (void*)alarme, 0);
    while (tocou < 1) {}
    SetAlarm(65000, (void*)alarme, 0);
    while (tocou < 2) {}
    texto("o alarme tocou\n");
#endif
    (void)alarme, (void)minha_procura, (void)minha_copia, (void)nova;
    // ---- a tela
    static u32 g[4 * 9] __attribute__((aligned(64)));
    static const u32 r[8][3] = {{0x4C, 10u << 16, 0}, {0x18, 0, 0}, {0x40, 639u << 16, 447u << 16}, {0x4E, 0, 1}, {0x00, 6, 0}, {0x01, 0x80804020, 0}, {0x05, 0, 0}, {0x05, 640u << 4 | 448u << 20, 0}};
    g[0] = 8 | 0x8000, g[1] = 1u << 28, g[2] = 0xE, g[3] = 0;
    for (int n = 0; n < 8; n++) g[4 * n + 4] = r[n][1], g[4 * n + 5] = r[n][2], g[4 * n + 6] = r[n][0], g[4 * n + 7] = 0;
    R64(0x12001000) = 0x200;
    SetGsCrt(1, 2, 0);
    FlushCache(0);
    R32(0x1000A010) = (u32)g, R32(0x1000A020) = 9, R32(0x1000A000) = 0x101;
    while (R32(0x1000A000) & 0x100) {}
    R64(0x12000090) = 10u << 9, R64(0x120000A0) = (u64)(447u << 12 | 2559u) << 32 | 3u << 23 | 50u << 12 | 636u, R64(0x12000000) = 0x8022;
    texto("tela ligada\n");
    for (;;) { R64(0x12001000) = 8; while (!(R32(0x12001000) & 8)) {} }
}
