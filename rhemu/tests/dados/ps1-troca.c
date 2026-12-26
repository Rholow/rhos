// Programa nosso para o teste da troca de disco (D-387) no PS1: lê o número do disco, espera a tampa abrir e fechar pelo GetStat,
// identifica o disco e lê de novo. Montado por troca.sh, que grava troca.hpp.
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;
#define R8(a) (*(volatile u8*)(a))
#define R16(a) (*(volatile u16*)(a))
#define R32(a) (*(volatile u32*)(a))
#define CD(n) R8(0x1F801800 + (n))

void principal(void);
__asm__(".section .text\n.globl _start\n_start:\n  lui $sp,0x801f\n  j principal\n  nop\n"
        ".globl letra\n.set noreorder\nletra:\n  li $9,0x3d\n  li $10,0xb0\n  jr $10\n  nop\n.set reorder\n");
void letra(int c);

static void texto(const char* s) { while (*s) letra(*s++); }
static void hexa(u32 v, int n) { while (n--) letra("0123456789abcdef"[v >> (4 * n) & 15]); }
static void linha(const char* s, u32 v, int n) { texto(s); hexa(v, n); letra('\n'); }

static u8 resp[16];
static int nresp;
static int esperar_cd(void) {  // devolve o número da interrupção (0 = desistiu) e guarda a resposta
    for (u32 k = 0; k < 6000000; k++) {
        CD(0) = 1;
        int i = CD(3) & 7;
        if (!i) continue;
        nresp = 0;
        while ((CD(0) & 0x20) && nresp < 16) resp[nresp++] = CD(1);
        CD(0) = 1;
        CD(3) = 0x1F;
        return i;
    }
    return 0;
}
static int cmd(int c, int n, u32 p) {
    while (CD(0) & 0x80) {}
    CD(0) = 0;
    while (n--) { CD(2) = p; p >>= 8; }
    CD(1) = c;
    return esperar_cd();
}
static u32 bcd(u32 v) { return v / 10 << 4 | v % 10; }
static u32 msf(u32 lba) { lba += 150; return bcd(lba / 4500) | bcd(lba / 75 % 60) << 8 | bcd(lba % 75) << 16; }

static void quadros(int n) {
    while (n--) {
        R16(0x1F801070) = (u16)~1;
        while (!(R16(0x1F801070) & 1)) {}
    }
}

static u32 setor[2352 / 4];
static void disco(void) {   // o número está no setor 60
    cmd(0x02, 3, msf(60));
    cmd(0x06, 0, 0);
    if (esperar_cd() != 1) { texto("leitura FALHOU\n"); return; }
    CD(0) = 0, CD(3) = 0x80;
    while (!(CD(0) & 0x40)) {}
    for (int i = 0; i < 2048; i++) ((volatile u8*)setor)[i] = CD(2);
    CD(3) = 0;
    linha("disco ", setor[0], 1);
    cmd(0x09, 0, 0);
    while (esperar_cd() == 1) {}
}
void principal(void) {
    R16(0x1F801074) = 0;
    R32(0x1F8010F0) |= 0x8000;
    CD(0) = 1, CD(2) = 0x1F, CD(3) = 0x1F;
    cmd(0x0A, 0, 0), esperar_cd();
    cmd(0x0E, 1, 0x80);
    texto("troca\n");
    for (;;) {
        disco();
        while (cmd(0x01, 0, 0), !(resp[0] & 0x10)) quadros(1);
        linha("aberta ", resp[0], 2);
        linha("ler ", (u32)cmd(0x06, 0, 0) << 8 | resp[1], 3);
        while (cmd(0x01, 0, 0), resp[0] & 0x10) quadros(1);
        linha("fechada ", resp[0], 2);
        cmd(0x1A, 0, 0);
        linha("id ", (u32)esperar_cd(), 1);
    }
}
