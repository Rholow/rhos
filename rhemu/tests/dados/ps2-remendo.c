// Programas nossos para o teste do remendo do kernel, dos tratadores que não voltam e das paradas (tests/teste_ps2_remendo.cpp, Prompt P2).
// Nada aqui vem de um binário: a ordem dos pedidos é a do ps2sdk (ee/kernel/src/tlbfunc.c e timer.c), e o código é nosso. Cada variante é
// um programa; nenhum laço tem tempo máximo, então, se algo não acabar, a tela nunca liga.
//   0  o remendo da TLB: SetSyscall(5A), Copy de um trecho para 80075000, SetSyscall(5B) e GetEntryAddress de 55 a 59 e de 3.
//   1  uma syscall no meio de uma função, para números que o programa trocou: um que o kernel não usa, um que ele atende, um dentro do
//      outro e um dentro de um alarme.
//   2  um tratador do relógio 2 que espera o fim de uma DMA ligada por ele e o sinalizador do relógio, e só então volta.
//   3  um tratador do relógio 2 que nunca volta (um laço puro).
//   4  as chamadas 1 (ResetEE) e 0, e o que a 1 reinicia.
//   5  Exit(3).
//   6  a função do programa no lugar de uma chamada do sistema nunca volta.
//   7  um alarme que nunca volta e um tratador que lê um chip para sempre.
//   8  uma instrução que para o console (break).
// Montado por ps2-disco.sh, que grava ps2-remendo.hpp.
#include "ps2-sif.h"
#define NI __attribute__((noinline))
#include "ps2-tela.h"
__asm__(".set noreorder\nchama ResetEE,1\nchama Rfu0,0\nchama Sair,4\nchama AddIntcHandler,16\nchama EnableIntc,20\nchama iDisableIntc,-27\nchama SetSyscall,116\nchama Copia,0x5A\n"
        "chama Endereco,0x5B\nchama SetAlarm,252\nchama Nova,0x50\nchama iNova,-0x50\nchama GetThreadId,47\nchama PutTLB,0x55\nchama ProbeTLB,0x58\n"
        // O quinto argumento vai em t0, como no ps2sdk; este compilador o põe na pilha.
        ".globl SetTLB, GetTLB\nSetTLB:\n  lw $8,16($29)\n  li $3,0x56\n  syscall\n  jr $31\n  nop\nGetTLB:\n  lw $8,16($29)\n  li $3,0x57\n  syscall\n  jr $31\n  nop\n.set reorder\n");
int ResetEE(int);
int Rfu0(int);
void Sair(int);
int AddIntcHandler(int, void*, int, void*);
int EnableIntc(int);
int iDisableIntc(int);
void SetSyscall(int, void*);
int Copia(void*, const void*, int);
void* Endereco(int);
int SetAlarm(int, void*, void*);
int Nova(int);
int iNova(int);
int GetThreadId(void);
int PutTLB(u32, u32, u32, u32);
int SetTLB(u32, u32, u32, u32, u32);
int GetTLB(u32, u32*, u32*, u32*, u32*);
int ProbeTLB(u32, u32*, u32*, u32*);

#define T2_COUNT R32(0x10001000)
#define T2_MODE R32(0x10001010)
#define T2_COMP R32(0x10001020)
static void relogio2(void* f) {   // como o InitTimer do ps2sdk
    T2_MODE = 0, T2_COUNT = 0, T2_COMP = 0xFFFF;
    AddIntcHandler(11, f, 0, 0);
    EnableIntc(11);
    T2_MODE = 0x80 | 0x100 | 0x200 | 0xC00;
}
NI static int minha_copia(u32* para, const u32* de, int n) { for (n >>= 2; n > 0; n--) *para++ = *de++; return 0; }

// O trecho que vai para 80075000. A entrada recebe o número em a0 e devolve o endereço da função dele, pela tabela em +100; 0 = não tem.
__asm__(".text\n.set push\n.set noreorder\n.align 4\n.globl trecho, trecho_fim\ntrecho:\n"
        "  lui $2,0x8007\n  ori $2,$2,0x5100\n"
        "1: lw $3,0($2)\n  beqz $3,2f\n  nop\n  beq $3,$4,3f\n  nop\n  b 1b\n  addiu $2,$2,8\n"
        "2: jr $31\n  move $2,$0\n"
        "3: jr $31\n  lw $2,4($2)\n"
        "  .org trecho+0x100\n"
        "  .word 0x55,0x80075140,0x56,0x80075150,0x57,0x80075160,0x58,0x80075170,0x59,0x80075180,3,0x80075190,0,0\n"
        "  .org trecho+0x140\n  jr $31\n  li $2,0x155\n"
        "  .org trecho+0x150\n  jr $31\n  li $2,0x156\n"
        "  .org trecho+0x160\n  jr $31\n  li $2,0x157\n"
        "  .org trecho+0x170\n  jr $31\n  li $2,0x158\n"
        "  .org trecho+0x180\n  jr $31\n  li $2,0x159\n"
        "  .org trecho+0x190\n  .word 0\n"
        "trecho_fim:\n.set pop\n");
extern u32 trecho[], trecho_fim[];

// Uma syscall no meio de uma função: o que vem depois dela tem de rodar, com o resultado em v0 e o resto como estava. 1000 + o resultado.
__asm__(".text\n.set push\n.set noreorder\n.align 4\n.globl meio50, meio51, meio2f\n"
        ".macro meio nome,n\n\\nome:\n  move $8,$31\n  li $9,0x1234\n  li $25,0x5678\n  lui $10,0x4000\n  mtc1 $10,$f5\n  move $11,$29\n  mult $9,$25\n  li $3,\\n\n  syscall\n"
        "  bne $8,$31,1f\n  li $12,0x1234\n  bne $9,$12,1f\n  li $12,0x5678\n  bne $25,$12,1f\n  mfc1 $12,$f5\n  bne $10,$12,1f\n  mflo $13\n"
        "  li $12,0x06260060\n  bne $12,$13,1f\n  nop\n  bne $11,$29,1f\n  nop\n"
        "  jr $31\n  addiu $2,$2,1000\n1: jr $31\n  li $2,-1\n.endm\n"
        "meio meio50,0x50\nmeio meio51,0x51\nmeio meio2f,0x2F\n.set pop\n");
int meio50(int), meio51(int), meio2f(void);
NI static int de_baixo(int x) {   // suja tudo o que pode
    __asm__ volatile("li $8,1\nli $9,2\nli $10,3\nli $11,4\nli $12,5\nli $13,6\nli $14,7\nli $15,8\nli $24,9\nli $25,10\nmtc1 $8,$f5\nmult $9,$10" ::: "$8", "$9", "$10", "$11", "$12", "$13", "$14", "$15", "$24", "$25", "$f5", "hi", "lo");
    return 3 * x;
}
NI static int de_cima(int x) { return meio50(x) + 1; }

static volatile int tocou, vezes, certo;
static void alarme_nova(int id, int tempo, void* arg) { (void)id, (void)tempo, certo = arg == (void*)7 && meio50(14) == 1042 && iNova(5) == 15, tocou++; }
static void alarme_preso(int id, int tempo, void* arg) { (void)id, (void)tempo, (void)arg, tocou++; for (;;) __asm__ volatile("nop"); }

static u32 bloco[256] __attribute__((aligned(64)));
static int espera(int causa, void* arg) {
    (void)causa, (void)arg;
    T2_MODE = 0x80 | 0x100 | 0x200 | 0xC00;
    bloco[0]++;
    FlushCache(0);
    R32(0x1000D480) = 0, R32(0x1000D410) = (u32)bloco, R32(0x1000D420) = 64, R32(0x1000D400) = 0x100;   // da RAM para a memória rápida
    while (R32(0x1000D400) & 0x100) {}
    certo += R32(0x70000000) == bloco[0];
    while (!(T2_MODE & 0x400)) {}
    if (++vezes == 3) iDisableIntc(11);
    return 0;
}
// Os dois apagam os sinalizadores antes de prender: sem isso o relógio não chama de novo.
#define DE_NOVO (T2_MODE = 0x80 | 0x100 | 0x200 | 0xC00)
static int preso(int causa, void* arg) { (void)causa, (void)arg, DE_NOVO, vezes++; for (;;) __asm__ volatile("nop"); return 0; }
static int preso_no_chip(int causa, void* arg) { (void)causa, (void)arg, DE_NOVO, vezes++; while (R32(0x1000F230) != 0x12345678) {} return 0; }
NI static int funcao_presa(int x) { vezes++; for (;;) __asm__ volatile("nop"); return x; }

void principal(void) {
#if VARIANTE == 0
    SetSyscall(0x5A, (void*)minha_copia);
    Copia((void*)0x80075000, trecho, (int)((u32)trecho_fim - (u32)trecho));
    FlushCache(0), FlushCache(2);
    SetSyscall(0x5B, (void*)0x80075000);
    u32 e[6];
    for (int k = 0; k < 5; k++) { e[k] = (u32)Endereco(0x55 + k); SetSyscall(0x55 + k, (void*)e[k]); }
    e[5] = (u32)Endereco(3);
    int certos = 0;
    for (int k = 0; k < 6; k++) certos += e[k] == 0x80075140 + 16 * (u32)k;
    texto(certos == 6 ? "endereços certos\n" : "endereços ERRADOS\n");
    texto(!Endereco(0x40) ? "o que não tem certo\n" : "o que não tem ERRADO\n");
    // As da TLB continuam no kernel do RH-Emu (o EE traduzido não tem tlbwr, tlbwi nem tlbp), com um índice que vale.
    u32 m = 1, h = 1, a = 1, b = 1;
    const int i = PutTLB(0, 0x20100000, 0x4017, 0x5017), j = SetTLB(40, 0x7E000, 0x30100000, 0x403F, 0x503F);
    int tlb = i >= 0 && i < 48 && j == 40 && SetTLB(48, 0, 0, 0, 0) == -1 && PutTLB(0, 0x10000000, 0, 0) == -1;
    tlb = tlb && GetTLB(40, &m, &h, &a, &b) == 40 && m == 0x7E000 && h == 0x30100000 && a == 0x403F && b == 0x503F;
    tlb = tlb && ProbeTLB(0x30100000, &m, &a, &b) == 40 && ProbeTLB(0x20100000, &m, &a, &b) == i && a == 0x4017 && ProbeTLB(0x60000000, &m, &a, &b) < 0;
    texto(tlb ? "TLB certa\n" : "TLB ERRADA\n");
    if (certos != 6) for (;;) {}
#elif VARIANTE == 1
    SetSyscall(0x50, (void*)de_baixo);
    SetSyscall(0x51, (void*)de_cima);
    texto(Nova(14) == 42 ? "empacotada certa\n" : "empacotada ERRADA\n");
    texto(meio50(14) == 1042 ? "no meio certa\n" : "no meio ERRADA\n");
    texto(meio51(5) == 2016 ? "uma dentro da outra certa\n" : "uma dentro da outra ERRADA\n");
    SetAlarm(100, (void*)alarme_nova, (void*)7);
    while (!tocou) {}
    texto(certo ? "no alarme certa\n" : "no alarme ERRADA\n");
    // A lista fechada: trocadas pelo programa, SetSyscall e SetAlarm continuam com o kernel do RH-Emu.
    SetSyscall(0x74, (void*)de_baixo), SetSyscall(0xFC, (void*)de_baixo), SetSyscall(0x51, (void*)de_baixo);
    SetAlarm(100, (void*)alarme_nova, (void*)7);
    while (tocou < 2) {}
    texto(meio51(5) == 1015 ? "lista fechada certa\n" : "lista fechada ERRADA\n");
    // Uma que o kernel do RH-Emu atende: a do programa vem antes, e a original continua chamável pela tabela.
    const int antes = GetThreadId();
    int (*original)(void) = (int (*)(void))R32(0x80011F80 + 4 * 0x2F);
    SetSyscall(0x2F, (void*)de_baixo);
    texto(original() == antes && R32(0x80011F80 + 4 * 0x2F) == (u32)de_baixo ? "original certa\n" : "original ERRADA\n");
    register int x __asm__("$4") = 9;
    register int v1 __asm__("$3") = 0x2F;
    register int v0 __asm__("$2");
    __asm__ volatile("syscall" : "=r"(v0), "+r"(v1) : "r"(x) : "memory");
    texto(v0 == 27 ? "antes do kernel certa\n" : "antes do kernel ERRADA\n");
    SetSyscall(0x2F, (void*)0);
    texto(GetThreadId() == antes ? "devolvida certa\n" : "devolvida ERRADA\n");
#elif VARIANTE == 2
    relogio2((void*)espera);
    while (vezes < 3) {}
    texto(certo == 3 ? "espera certa\n" : "espera ERRADA\n");
#elif VARIANTE == 3
    relogio2((void*)preso);
    while (R32(0x1000F010) & 0x800) {}   // até o kernel desligar a causa
    texto(vezes == 3 ? "tratador tirado\n" : "tratador ERRADO\n");
#elif VARIANTE == 4
    const u32 canal = (u32)bloco;
    #define SUJAR (EnableIntc(11), R32(0x1000E020) = 3, R32(0x1000E030) = 0x10002, R32(0x1000D410) = canal, R32(0x10003C30) = 0x77, R32(0x10003830) = 0x66)
    SUJAR;
    ResetEE(4);      // só a VIF1, e o INTC sempre
    texto(R32(0x1000E020) == 3 && R32(0x1000E030) == 0x10002 && R32(0x1000D410) == canal && !R32(0x10003C30) && R32(0x10003830) == 0x66 && !R32(0x1000F010) ? "uma parte certa\n" : "uma parte ERRADA\n");
    SUJAR;
    ResetEE(0x7F);
    texto(!R32(0x1000E020) && !R32(0x1000E030) && !R32(0x1000D410) && !R32(0x10003C30) && !R32(0x10003830) && !R32(0x1000F010) ? "tudo certo\n" : "tudo ERRADO\n");
    texto(!Rfu0(5) ? "a zero certa\n" : "a zero ERRADA\n");
    ((int (*)(int))R32(0x80011F80 + 4 * 1))(0x20);   // pelo trecho da tabela: o log diz isso
#elif VARIANTE == 5
    texto("vai sair\n");
    Sair(3);
#elif VARIANTE == 8
    texto("vai parar\n");
    __asm__ volatile("break");
#elif VARIANTE == 6
    SetSyscall(0x50, (void*)funcao_presa);
    for (int k = 0; k < 3; k++) texto(Nova(1) == 0 ? "voltou com zero\n" : "voltou ERRADA\n");
    texto(vezes == 3 ? "três vezes\n" : "vezes ERRADAS\n");
    Nova(1);         // já sem a função: o kernel não tem a 50
    texto(vezes == 3 ? "tirada\n" : "NÃO foi tirada\n");
#elif VARIANTE == 7
    SetAlarm(10, (void*)alarme_preso, 0);
    while (!tocou) {}
    texto("passou do alarme\n");
    relogio2((void*)preso_no_chip);
    while (R32(0x1000F010) & 0x800) {}
    texto(vezes == 3 ? "tratador tirado\n" : "tratador ERRADO\n");
#endif
    (void)minha_copia, (void)de_baixo, (void)de_cima, (void)alarme_nova, (void)alarme_preso, (void)espera, (void)preso, (void)preso_no_chip, (void)funcao_presa, (void)relogio2;
    ligar_tela();
}
