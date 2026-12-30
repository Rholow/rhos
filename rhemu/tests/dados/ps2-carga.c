// Programa nosso para o teste da partida dos jogos do PS2 (tests/teste_ps2_disco.cpp, D-435 e D-436): faz o que um jogo comercial faz antes
// de ligar a tela, nas versões em que as bibliotecas do console mudaram. Cada passo escreve uma linha e tem um tempo máximo, para dizer
// onde pararia. Só no fim liga a tela, com um quadro entrelaçado de meia altura. Montado por ps2-disco.sh, que grava ps2-carga.hpp.
#include "ps2-sif.h"
__asm__(".set noreorder\nchama SifDmaStat,118\n.set reorder\n");
int SifDmaStat(int);
#define V(a) ((volatile u32*)SEM(a))
static u32 area[128] __attribute__((aligned(64))), destino[512] __attribute__((aligned(64))), falso[64] __attribute__((aligned(64)));
static void numero(const char* s, u32 v) {
    texto(s);
    for (int k = 28; k >= 0; k -= 4) if (v >> k || !k) letra("0123456789abcdef"[v >> k & 15]);
    letra('\n');
}
static void quadro(void) { R64(0x12001000) = 8; while (!(R32(0x12001000) & 8)) {} }
static void iniciar(void) {
    volatile u32* p = V(pacote);
    R32(0x1000E010) = 32;
    p[2] = 0x80000002, p[3] = 0, p[4] = (u32)recebe, comando(0, 0, 0);
    p[2] = 0x80000002, p[3] = 1, comando(0, 0, 0);
    while (!(R32(0x1000E010) & 32)) {}
    *V(recebe) = 0, R32(0x1000E010) = 32;
}
static int achar(u32 sid, u32* s, u32* buf) {   // o bind dos jogos repete para sempre
    volatile u32 *p = V(pacote), *r = V(recebe);
    for (int vez = 0; vez < 20; vez++) {
        p[2] = 0x80000009, p[3] = 0, p[4] = 1, p[5] = (u32)pacote, p[6] = 1, p[7] = 0, p[8] = sid, comando(0, 0, 0);
        while (!(R32(0x1000E010) & 32)) {}
        *s = r[9], *buf = r[10], r[0] = 0, R32(0x1000E010) = 32;
        if (*s) return 1;
    }
    return 0;
}
static int pedir(u32 s, u32 buf, u32 f, u32 tam, u32 volta_, int quadros) {   // falso = não respondeu
    volatile u32* p = V(pacote);
    p[2] = 0x8000000A, p[3] = 0, p[4] = 1, p[5] = (u32)pacote, p[6] = 1, p[7] = 0, p[8] = f, p[9] = tam, p[10] = (u32)volta, p[11] = volta_, p[12] = 0, p[13] = s;
    comando(1, buf, tam);
    for (int q = 0; q < quadros; q++, quadro()) for (int k = 0; k < 20000; k++) if (!p[2]) return 1;
    return !p[2];
}
static void por(u32 o, const char* s) { char* d = (char*)envia + o; while ((*d++ = *s++)) {} }
static void zerar(void) { for (int k = 0; k < 256; k++) envia[k] = 0; }
static u32 fio, fio_b;
static u32 arquivo(u32 f, u32 tam) {   // a FILEIO nova: a chamada volta logo e a resposta vem com o comando 0x80000011
    envia[0] = 77, envia[1] = (u32)destino, envia[2] = 4;
    V(area)[0] = 0;
    if (!pedir(fio, fio_b, f, tam, 4, 20)) return 0xDEAD0001;
    for (int q = 0; q < 20; q++, quadro()) for (int k = 0; k < 20000; k++) if (R32(0x1000E010) & 32) {
        const u32 c = V(recebe)[2];
        V(recebe)[0] = 0, R32(0x1000E010) = 32;
        if (c != 0x80000011) continue;
        return V(area)[0] == 77 && V(area)[1] == f ? V(area)[4] : 0xDEAD0003;
    }
    return 0xDEAD0002;
}

void principal(void) {
    u32 s, b;
    texto("carga\n");
    R64(0x12001000) = 0x200;
    SetGsCrt(1, 2, 1);
    // ---- o jogo reinicia o IOP com os módulos dele, antes de saber o endereço dos comandos (destino zero)
    volatile u32* p = V(pacote);
    zerar();
    for (int k = 0; k < 32; k++) p[k] = 0;
    p[0] = 104, p[2] = 0x80000003, p[4] = 39;
    { const char* n = "rom0:UDNL cdrom0:\\MODULES\\IOPRP300.IMG;1"; volatile char* d = (volatile char*)(p + 6); while ((*d++ = *n++)) {} }
    lista[0] = (u32)pacote, lista[1] = 0, lista[2] = 104, lista[3] = 0x44;
    R32(0x1000F230) = 0x70000;
    SifSetDma(lista, 1);
    int q = 0;
    for (; q < 30 && !(R32(0x1000F230) & 0x40000); q++) quadro();
    texto(q < 30 ? "IOP reiniciado\n" : "IOP NAO REINICIOU\n");
    iniciar();
    // ---- arquivos, na versão da imagem
    achar(0x80000001, &fio, &fio_b);
    zerar(), envia[0] = (u32)area, envia[1] = (u32)area + 256;
    pedir(fio, fio_b, 0xFF, 8, 8, 20);
    ((volatile char*)V(volta))[8] = 0, texto("versao "), texto((const char*)V(volta)), letra('\n');
    zerar(), envia[3] = 1, por(20, "cdrom0:\\DISCO.BIN;1");
    const u32 fd = arquivo(0, 276);
    numero("abriu ", (int)fd >= 0);
    zerar(), envia[3] = fd, envia[4] = (u32)destino, envia[5] = 256;
    FlushCache(0);
    numero("leu ", arquivo(2, 24)), numero("dado ", V(destino)[0]);
    zerar(), envia[3] = fd, envia[4] = 0, envia[5] = 2;
    numero("tamanho ", arquivo(4, 24));
    zerar(), envia[3] = fd;
    numero("fechou ", arquivo(1, 16));
    // ---- procurar no disco, nos três tamanhos do pedido
    achar(0x80000597, &s, &b);
    for (u32 t = 0x124; t <= 0x12C; t += 4) {
        zerar(), por(t == 0x124 ? 0x20 : 0x24, "\\DISCO.BIN;1"), envia[(t == 0x124 ? 0x120 : 0x124) / 4] = (u32)falso;
        V(falso)[1] = 0, FlushCache(0);
        pedir(s, b, 0, t, 4, 20);
        numero("achou ", V(volta)[0] << 16 | V(falso)[1]);
    }
    // ---- multitap
    if (!achar(0x80000901, &s, &b)) texto("multitap SEM SERVIDOR\n");
    else envia[0] = 0, V(volta)[1] = 9, pedir(s, b, 1, 4, 8, 20), numero("multitap ", V(volta)[1]);
    // ---- o módulo do controle carregado da memória, com outro nome: não pode rodar de verdade
    achar(0x80000003, &s, &b);
    envia[0] = 4096, pedir(s, b, 1, 4, 4, 20);
    const u32 iop = V(volta)[0];
    zerar(), por(20, "cdrom0:\\DISCO.BIN;1"), envia[3] = 1;
    const u32 f2 = arquivo(0, 276);
    zerar(), envia[3] = f2, envia[4] = (u32)destino, envia[5] = 1024, FlushCache(0), arquivo(2, 24);
    lista[0] = (u32)destino, lista[1] = iop, lista[2] = 1024, lista[3] = 0;
    const int id = SifSetDma(lista, 1);
    texto(SifDmaStat(id) >= 0 ? "DMA na fila\n" : "DMA JA ACABOU\n");
    while (SifDmaStat(id) >= 0) {}
    achar(0x80000006, &s, &b);
    zerar(), envia[0] = iop;
    texto(pedir(s, b, 6, 512, 8, 20) && (int)V(volta)[0] > 0 ? "modulo da memoria certo\n" : "modulo da memoria PRESO\n");
    // ---- um módulo que fala direto com o chip dos controles
    zerar(), por(8, "cdrom0:\\SOM.IRX;1");
    pedir(s, b, 0, 512, 8, 60), numero("SIO2 ", V(volta)[1]);
    // ---- o disco: pronto, parar, e o aviso de desligar, que só responde quando desligarem
    achar(0x80000595, &s, &b);
    V(volta)[0] = 0, pedir(s, b, 14, 0, 4, 20), numero("pronto ", V(volta)[0]);
    texto(pedir(s, b, 8, 0, 4, 20) ? "pausa certa\n" : "pausa PRESA\n");
    achar(0x80000596, &s, &b);
    texto(pedir(s, b, 1, 4, 4, 6) ? "DESLIGARAM O CONSOLE\n" : "ninguem desligou\n");
    // ---- o fim de linha da tela
    R64(0x12001000) = 4;
    int k = 0;
    for (; k < 200000 && !(R32(0x12001000) & 4); k++) {}
    texto(k < 200000 ? "linha certa\n" : "linha NUNCA\n");
    // ---- a tela: 224 linhas, o quadro inteiro em cada campo (o modo veio só pelo SetGsCrt)
    static u32 g[4 * 9] __attribute__((aligned(64)));
    static const u32 r[8][3] = {{0x4C, 10u << 16, 0}, {0x18, 0, 0}, {0x40, 639u << 16, 223u << 16}, {0x4E, 0, 1}, {0x00, 6, 0}, {0x01, 0x80804020, 0}, {0x05, 0, 0}, {0x05, 640u << 4 | 224u << 20, 0}};
    g[0] = 8 | 0x8000, g[1] = 1u << 28, g[2] = 0xE, g[3] = 0;
    for (int n = 0; n < 8; n++) g[4 * n + 4] = r[n][1], g[4 * n + 5] = r[n][2], g[4 * n + 6] = r[n][0], g[4 * n + 7] = 0;
    FlushCache(0);
    R32(0x1000A010) = (u32)g, R32(0x1000A020) = 9, R32(0x1000A000) = 0x101;
    while (R32(0x1000A000) & 0x100) {}
    R64(0x12000090) = 10u << 9, R64(0x120000A0) = (u64)(447u << 12 | 2559u) << 32 | 3u << 23 | 50u << 12 | 636u, R64(0x12000000) = 0x8022;
    texto("tela ligada\n");
    for (;;) quadro();
}
