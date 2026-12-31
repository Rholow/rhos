// Programa nosso para o teste da partida dos jogos do PS2 (tests/teste_ps2_disco.cpp, D-566 e D-567): escreve no console de depuração
// (DECI2, o scePrintf das bibliotecas da Sony) antes de ligar o SIF, com todas as interrupções desligadas; reinicia o IOP com o IOPRP do
// disco, carrega de lá um módulo nosso (ps2-servidor.s) e chama o RPC dele. Os laços são os das bibliotecas: sem tempo máximo, se um
// deles não acabar a tela nunca liga. Montado por ps2-disco.sh, que grava ps2-partida.hpp.
#include "ps2-sif.h"
__asm__(".set noreorder\nchama Deci2Call,124\nchama SifSetReg,121\nchama SifGetReg,122\nchama EnableDmac,22\nchama DisableDmac,23\n.set reorder\n");
int Deci2Call(int, void*);
int SifSetReg(u32, u32);
u32 SifGetReg(u32);
int EnableDmac(int);
int DisableDmac(int);
#define V(a) ((volatile u32*)SEM(a))

// ---------------------------------------------------------------- o scePrintf
static u32 tty[8] __attribute__((aligned(64))), tty_dados[64] __attribute__((aligned(64)));
static int soquete;
static void escrever(const char* s) {
    volatile u32 *t = V(tty), *d = V(tty_dados);
    volatile char* c = (volatile char*)(d + 3);
    u32 n = 12;
    while (*s) *c++ = *s++, n++;
    d[0] = n | 0x210u << 16, d[1] = 'E' | 'H' << 8, d[2] = 0;
    t[1] = n, t[3] = 1, t[4] = (u32)tty_dados;
    u32 a[4] = {(u32)soquete, 'H'};
    Deci2Call(3, a);
    while (t[1]) {}
    while (t[3]) Deci2Call(4, a);
}

// ---------------------------------------------------------------- o SIF das bibliotecas
static void iniciar(void) {
    volatile u32* p = V(pacote);
    while (!(SifGetReg(4) & 0x20000)) {}    // o sifcmd do IOP
    SifSetReg(0x80000000, SifGetReg(2));
    p[2] = 0x80000002, p[3] = 0, p[4] = (u32)recebe, comando(0, 0, 0);
    p[2] = 0x80000002, p[3] = 1, comando(0, 0, 0);
    while (!(R32(0x1000E010) & 32)) {}
    V(recebe)[0] = 0, R32(0x1000E010) = 32;
}
static void reiniciar_iop(const char* n) {
    volatile u32* p = V(pacote);
    for (int k = 0; k < 32; k++) p[k] = 0;
    volatile char* d = (volatile char*)(p + 6);
    u32 t = 0;
    while (n[t]) *d++ = n[t++];
    p[0] = 104, p[2] = 0x80000003, p[4] = t;
    lista[0] = (u32)pacote, lista[1] = SifGetReg(0x80000000), lista[2] = 104, lista[3] = 0x44;
    FlushCache(0);
    SifSetReg(4, 0x40000);
    SifSetDma(lista, 1);
    SifSetReg(4, 0x10000), SifSetReg(4, 0x20000);
    SifSetReg(0x80000002, 0), SifSetReg(0x80000000, 0);
    while (!(SifGetReg(4) & 0x40000)) {}    // sceSifSyncIop
}
static void zerar(void) { for (int k = 0; k < 256; k++) envia[k] = 0; }

void principal(void) {
    u32 a[4] = {0x210, (u32)tty, 0, 0}, s, b;
    soquete = Deci2Call(1, a);
    escrever("antes do SIF\n");
    iniciar();
    reiniciar_iop("rom0:UDNL cdrom0:\\IOPRP300.IMG;1");
    iniciar();
    escrever("IOP de volta\n");
    s = ligar(0x80000006, &b);
    zerar();
    { const char* n = "cdrom0:\\SOM.IRX;1"; char* d = (char*)envia + 8; while ((*d++ = *n++)) {} }
    chamar(s, b, 0, 512, 8);
    escrever((int)V(volta)[0] > 0 && !V(volta)[1] ? "modulo carregado\n" : "modulo NAO carregou\n");
    s = ligar(0x5248, &b);      // o bind repete até o módulo registrar o servidor
    zerar(), envia[0] = 40;
    chamar(s, b, 2, 16, 16);
    escrever(V(volta)[0] == 42 && V(volta)[1] == 0x504952 ? "RPC certo\n" : "RPC ERRADO\n");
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
    escrever("tela ligada\n");
    for (;;) { R64(0x12001000) = 8; while (!(R32(0x12001000) & 8)) {} }
}
