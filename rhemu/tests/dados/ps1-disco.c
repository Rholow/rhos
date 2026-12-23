// Programa nosso para o teste do PS1 (tests/teste_ps1.cpp), gravado na imagem de CD que o próprio teste monta
// (tests/ps1_disco.hpp). Lê a trilha de dados por DMA e pela porta, usa o cartão de memória e o controle, toca a faixa
// de áudio e o XA e escreve cada resultado pela BIOS (putchar). Tudo direto nos registradores, com interrupções
// desligadas. O binário está em ps1-disco.hpp, montado com:
//   mipsel-linux-gnu-gcc -Os -march=r3000 -mfp32 -msoft-float -mno-abicalls -fno-pic -G0 -ffreestanding -nostdlib
//     -mno-shared -fno-builtin -Wl,-Ttext=0x80010000 -Wl,-e_start -Wl,--build-id=none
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
static u32 ler_dados(int por_dma) {  // 8 setores a partir do LBA 60: soma das palavras
    u32 s = 0;
    cmd(0x02, 3, msf(60));
    cmd(0x06, 0, 0);
    for (int k = 0; k < 8; k++) {
        if (esperar_cd() != 1) return 0xBAD00000 | k;
        CD(0) = 0;
        CD(3) = 0x80;
        while (!(CD(0) & 0x40)) {}
        if (por_dma) {
            R32(0x1F8010B0) = (u32)setor & 0xFFFFFF;
            R32(0x1F8010B4) = 0x10000 | 512;
            R32(0x1F8010B8) = 0x11000000;
            while (R32(0x1F8010B8) & 0x01000000) {}
        } else {
            for (int i = 0; i < 2048; i++) ((volatile u8*)setor)[i] = CD(2);
        }
        CD(3) = 0;
        for (int i = 0; i < 512; i++) s = s * 3 + ((volatile u32*)setor)[i];
    }
    cmd(0x09, 0, 0);
    int i;
    while ((i = esperar_cd()) == 1) {}
    return i == 2 ? s : 0xBAD10000 | i;
}

// Um byte pela porta dos controles; bit 8 = o aparelho confirmou.
static int sio(int v) {
    R8(0x1F801040) = v;
    while (!(R16(0x1F801044) & 2)) {}
    int r = R8(0x1F801040);
    for (int k = 0; k < 400; k++)
        if (R16(0x1F801044) & 0x200) {
            while (R16(0x1F801044) & 0x80) {}
            R16(0x1F80104A) = 0x1013;
            return r | 0x100;
        }
    return r;
}
static void escolher(int sim) {
    R16(0x1F80104A) = sim ? 0x1013 : 0;
    for (volatile int k = 0; k < 100; k++) {}
}
static u32 cartao(int grava, int bloco, u8* d) {
    escolher(1);
    sio(0x81);
    sio(grava ? 'W' : 'R');
    sio(0), sio(0);
    sio(bloco >> 8), sio(bloco);
    int soma = bloco >> 8 ^ (bloco & 255);
    if (!grava) {
        for (int k = 0; k < 20000 && 0; k++) {}
        sio(0);
        R8(0x1F801040) = 0;  // a segunda confirmação demora: o cartão está procurando o setor
        while (!(R16(0x1F801044) & 2)) {}
        (void)R8(0x1F801040);
        while (!(R16(0x1F801044) & 0x200)) {}
        while (R16(0x1F801044) & 0x80) {}
        R16(0x1F80104A) = 0x1013;
        sio(0), sio(0);
    }
    for (int k = 0; k < 128; k++) {
        int r = sio(grava ? d[k] : 0);
        if (!grava) d[k] = r;
        soma ^= d[k];
    }
    int r;
    if (grava) {
        sio(soma), sio(0), sio(0);
        r = sio(0);
    } else {
        soma ^= sio(0) & 255;
        r = sio(0) | soma << 16;
    }
    escolher(0);
    return r & 0xFF00FF;
}
static u32 controle(void) {
    escolher(1);
    sio(1);
    u32 v = (sio(0x42) & 255) << 16;
    sio(0);
    v |= (sio(0) & 255) << 8;
    v |= sio(0) & 255;
    escolher(0);
    return v;
}

static void retangulo(int x, int y, int l, int a, u32 cor) {
    while (!(R32(0x1F801814) & 0x04000000)) {}
    R32(0x1F801810) = 0x02000000 | cor;
    R32(0x1F801810) = y << 16 | x;
    R32(0x1F801810) = a << 16 | l;
}

void principal(void) {
    __asm__ volatile("mtc0 $0,$12\nnop");
    texto("disco proprio\n");
    R32(0x1F801074) = 0;
    R32(0x1F8010F0) = 0x0BBBBBBB;
    R32(0x1F801814) = 0;
    R32(0x1F801814) = 0x08000001;       // 320 x 240
    R32(0x1F801814) = 0x06C60260;
    R32(0x1F801814) = 0x07040010;
    R32(0x1F801814) = 0x03000000;
    retangulo(0, 0, 320, 240, 0x400000);
    CD(0) = 1;
    CD(2) = 0x1F;
    CD(3) = 0x1F;
    cmd(0x0A, 0, 0);
    linha("init ", esperar_cd(), 1);
    linha("id ", cmd(0x1A, 0, 0), 1);
    linha("id2 ", esperar_cd() << 8 | resp[7], 3);
    cmd(0x13, 0, 0);
    linha("faixas ", resp[1] << 8 | resp[2], 4);
    cmd(0x14, 1, 2);
    linha("faixa 2 em ", resp[1] << 8 | resp[2], 4);
    cmd(0x14, 1, 0);
    linha("fim em ", resp[1] << 8 | resp[2], 4);
    linha("parametro ruim ", cmd(0x14, 1, 0x77) << 8 | resp[1], 3);
    cmd(0x0E, 1, 0x80);
    linha("dma ", ler_dados(1), 8);
    cmd(0x0E, 1, 0);
    linha("porta ", ler_dados(0), 8);
    cmd(0x10, 0, 0);
    linha("cabecalho ", resp[3], 2);

    R16(0x1F801048) = 0x0D;
    R16(0x1F80104E) = 0x88;
    u8 d[128], e[128];
    for (int k = 0; k < 128; k++) d[k] = k * 7 + 3;
    linha("grava cartao ", cartao(1, 100, d), 6);
    linha("le cartao ", cartao(0, 100, e), 6);
    int dif = 0;
    for (int k = 0; k < 128; k++) dif += d[k] != e[k];
    linha("diferentes ", dif, 2);
    linha("controle ", controle(), 6);

    R16(0x1F801DAA) = 0xC001;           // SPU ligada, com o som do CD
    R16(0x1F801D80) = R16(0x1F801D82) = 0x3FFF;
    R16(0x1F801DB0) = R16(0x1F801DB2) = 0x7FFF;
    retangulo(0, 0, 320, 240, 0x004000);
    cmd(0x0C, 0, 0);
    cmd(0x0E, 1, 0x01);
    linha("toca ", cmd(0x03, 1, 2), 1);
    quadros(90);
    cmd(0x11, 0, 0);
    linha("tocando a faixa ", resp[0], 2);
    cmd(0x09, 0, 0);
    linha("pausa ", esperar_cd(), 1);
    cmd(0x0E, 1, 0x48);
    cmd(0x0D, 2, 0x0201);               // arquivo 1, canal 2
    cmd(0x02, 3, msf(200));
    linha("xa ", cmd(0x1B, 0, 0), 1);
    quadros(100);
    cmd(0x09, 0, 0);
    linha("pausa ", esperar_cd(), 1);
    retangulo(0, 0, 320, 240, 0xFFFFFF);
    retangulo(16, 16, 288, 208, 0x00C000);
    texto("fim\n");
    for (;;) {                          // depois disso a tela acompanha o controle
        quadros(1);
        u32 b = controle();
        for (int k = 0; k < 16; k++) retangulo(32 + (k & 7) * 32, 48 + (k >> 3) * 64, 16, 32, b >> k & 1 ? 0x202020 : 0xFFFFFF);
    }
}
