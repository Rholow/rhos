// Programa nosso de PSP para o teste da imagem (tests/teste_psp_imagem.cpp, D-563 a D-568): muda o clock pela função sem nome do
// scePower (0x469989AD), como o God of War, e desenha com duas telas por listas do GE, com sinal no meio e aviso do fim da lista por
// callback e semáforo. Se algo não vier como no PSP, desenha em vermelho. Com -DPARA, para depois de três listas, num semáforo que
// ninguém solta: a tela preta com a CPU parada. Montado por psp-disco.sh, que grava psp-imagem.hpp.
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

struct Importa { const char* lib; u16 versao, attr; u8 n, var; u16 funcs; const u32* nids; void* stubs; };
struct Info { u16 attr; u8 versao[2]; char nome[28]; void* gp; const void *exp, *exp_fim, *imp, *imp_fim; };
#define FUNCAO(nome) asm(".section .stubs,\"ax\"\n.globl " #nome "\n.set noreorder\n" #nome ": jr $ra\nnop\n.set reorder\n.previous\n")

FUNCAO(sceDisplaySetMode);
FUNCAO(sceDisplaySetFrameBuf);
FUNCAO(sceDisplayWaitVblankStart);
FUNCAO(sceGeSetCallback);
FUNCAO(sceGeListEnQueue);
FUNCAO(sceGeListSync);
FUNCAO(sceGeDrawSync);
FUNCAO(sceGeEdramGetAddr);
FUNCAO(sceKernelCreateSema);
FUNCAO(sceKernelSignalSema);
FUNCAO(sceKernelWaitSema);
FUNCAO(scePower_469989AD);
int sceDisplaySetMode(int, int, int), sceDisplaySetFrameBuf(u32, int, int, int), sceDisplayWaitVblankStart(void);
int sceGeSetCallback(void*), sceGeListEnQueue(const void*, const void*, int, void*), sceGeListSync(int, int), sceGeDrawSync(int);
u32 sceGeEdramGetAddr(void);
int sceKernelCreateSema(const char*, u32, int, int, void*), sceKernelSignalSema(int, int), sceKernelWaitSema(int, int, u32*);
int scePower_469989AD(int, int, int);
static const u32 kN1[] = {NID_sceDisplaySetMode, NID_sceDisplaySetFrameBuf, NID_sceDisplayWaitVblankStart};
static const u32 kN2[] = {NID_sceGeSetCallback, NID_sceGeListEnQueue, NID_sceGeListSync, NID_sceGeDrawSync, NID_sceGeEdramGetAddr};
static const u32 kN3[] = {NID_sceKernelCreateSema, NID_sceKernelSignalSema, NID_sceKernelWaitSema};
static const u32 kN4[] = {0x469989AD};
static const struct Importa kI[] = {{"sceDisplay", 0, 0x4001, 5, 0, 3, kN1, sceDisplaySetMode}, {"sceGe_user", 0, 0x4001, 5, 0, 5, kN2, sceGeSetCallback},
                                    {"ThreadManForUser", 0, 0x4001, 5, 0, 3, kN3, sceKernelCreateSema}, {"scePower", 0, 0x4001, 5, 0, 1, kN4, scePower_469989AD}};

static int pronta;
static volatile int sinais;
static void no_sinal(int id, void* arg) { sinais++; }
static void no_fim(int id, void* arg) { sceKernelSignalSema(pronta, 1); }

struct Vert { u32 cor; short x, y, z, w; };
static u32 lista[64] __attribute__((aligned(16)));
static struct Vert verts[4] __attribute__((aligned(16)));
#define SEM(p) ((void*)((u32)(p) | 0x40000000))

int inicio(u32 n, void* arg) {
    static const void* const cb[4] = {(void*)no_sinal, 0, (void*)no_fim, 0};
    int certo = scePower_469989AD(222, 222, 111) == 0 && scePower_469989AD(400, 400, 200) < 0;
    const u32 vram = sceGeEdramGetAddr();
    pronta = sceKernelCreateSema("lista pronta", 0, 0, 1, 0);
    const int c = sceGeSetCallback((void*)cb);
    sceDisplaySetMode(0, 480, 272);
    for (int q = 0;; q++) {
#ifdef PARA
        if (q == 3) sceKernelWaitSema(pronta, 1, 0);
#endif
        const u32 tela = (q & 1) * 0x88000;
        volatile struct Vert* v = SEM(verts);
        volatile u32* l = SEM(lista);
        const int x = q * 3 % 400;
        v[0].x = 0, v[0].y = 0, v[1].x = 480, v[1].y = 272, v[1].cor = certo ? 0xFF804020 : 0xFF0000FF;
        v[2].x = x, v[2].y = 100, v[3].x = x + 60, v[3].y = 160, v[3].cor = 0xFF20C0F0;
        for (int k = 0; k < 4; k++) v[k].z = 0;
#ifdef PARA
        v[1].cor = v[3].cor = 0xFF000000;
#endif
        *l++ = 0x9C000000 | tela, *l++ = 0x9D000000 | 0x040000 | 512, *l++ = 0xD2000003;
        *l++ = 0x15000000, *l++ = 0x16000000 | 271 << 10 | 479, *l++ = 0xD4000000, *l++ = 0xD5000000 | 271 << 10 | 479;
        *l++ = 0x12000000 | 1 << 23 | 2 << 7 | 7 << 2;
        *l++ = 0x10000000 | ((u32)verts >> 24 & 15) << 16, *l++ = 0x01000000 | ((u32)verts & 0xFFFFFF), *l++ = 0x04000000 | 6 << 16 | 2;
        *l++ = 0x0E010000 | (q & 0xFFFF), *l++ = 0x0C000000;   // sinal com o tratador do jogo
        *l++ = 0x04000000 | 6 << 16 | 2;
        *l++ = 0x0F000000, *l++ = 0x0C000000;
        const int antes = sinais, id = sceGeListEnQueue(lista, 0, c, 0);
        if (id < 0) certo = 0;
        sceKernelWaitSema(pronta, 1, 0);                      // o fim da lista, pelo callback
        if (sceGeListSync(id, 0) != 0 || sinais != antes + 1) certo = 0;
        sceGeDrawSync(0);
        sceDisplayWaitVblankStart();
        sceDisplaySetFrameBuf(vram + tela, 512, 3, 1);
    }
}
const struct Info info __attribute__((section(".rodata.sceModuleInfo"), used)) = {0, {1, 1}, "RhemuImagem", 0, 0, 0, kI, kI + 4};
