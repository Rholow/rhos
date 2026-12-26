// Programa nosso para o teste da troca de disco (D-387) no PS2: lê o número do disco, espera a tampa abrir e fechar pelas funções do
// cdvdman (sceCdStatus, sceCdGetDiskType, sceCdDiskReady, sceCdTrayReq) e lê de novo. Montado por troca.sh, que grava troca.hpp.
#include "ps2-sif.h"

static void numero(const char* s, u32 v) {
    texto(s);
    for (int k = 4; k >= 0; k -= 4) letra("0123456789abcdef"[v >> k & 15]);
    letra('\n');
}
static u32 cmd_s, cmd_n, busca, pronto, buf_s, buf_n, buf_b, buf_p;
static u32 lendo[512] __attribute__((aligned(64))), achou[16] __attribute__((aligned(64)));
static u32 pedir(u32 f, u32 a) { envia[0] = a; chamar(cmd_s, buf_s, f, 16, 16); return ((volatile u32*)SEM(volta))[0]; }
static u32 esta_pronto(void) { envia[0] = 1; chamar(pronto, buf_p, 0, 16, 16); return ((volatile u32*)SEM(volta))[0]; }
static u32 tampa(void) { pedir(5, 2); return ((volatile u32*)SEM(volta))[1]; }
static void disco(void) {
    const char* n = "\\DISCO.BIN;1";
    char* d = (char*)envia + 0x20;
    for (int k = 0; k < 0x124; k++) ((char*)envia)[k] = 0;
    while (*n) *d++ = *n++;
    envia[0x120 / 4] = (u32)achou;
    FlushCache(0);
    chamar(busca, buf_b, 0, 0x124, 16);
    if (!((volatile u32*)SEM(volta))[0]) { texto("busca FALHOU\n"); return; }
    envia[0] = ((volatile u32*)SEM(achou))[0], envia[1] = 1, envia[2] = (u32)lendo, envia[3] = 0, envia[4] = 0, envia[5] = 0;
    chamar(cmd_n, buf_n, 1, 24, 16);
    numero("disco ", ((volatile u32*)SEM(lendo))[0]);
}
static void quadro(void) { R64(0x12001000) = 8; while (!(R32(0x12001000) & 8)) {} }

void principal(void) {
    texto("troca\n");
    R32(0x1000E010) = 32;
    R64(0x12001000) = 0x200;
    SetGsCrt(1, 2, 0);
    volatile u32* p = SEM(pacote);
    p[2] = 0x80000002, p[3] = 0, p[4] = (u32)recebe;
    comando(0, 0, 0);
    p[2] = 0x80000002, p[3] = 1;
    comando(0, 0, 0);
    while (!(R32(0x1000E010) & 32)) {}
    *(volatile u32*)SEM(recebe) = 0, R32(0x1000E010) = 32;
    cmd_s = ligar(0x80000593, &buf_s), cmd_n = ligar(0x80000595, &buf_n), busca = ligar(0x80000597, &buf_b), pronto = ligar(0x8000059A, &buf_p);
    for (;;) {
        disco();
        tampa();
        while (pedir(12, 0) != 1) quadro();
        numero("aberta, tipo ", pedir(3, 0));
        numero("pronto ", esta_pronto());
        numero("mexeram ", tampa());
        numero("mexeram ", tampa());
        while (pedir(12, 0) == 1) quadro();
        while (esta_pronto() != 2) quadro();
        numero("fechada, tipo ", pedir(3, 0));
        numero("mexeram ", tampa());
    }
}
