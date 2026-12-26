// RH-Emu — o nosso programa de PSP para o teste do ~PSP (D-375): um EBOOT que carrega um módulo do disco e desenha na tela.
// O módulo (compilado com -DMODULO) põe a cor de fundo na memória; sem ele a tela sai de outra cor. Montado por psp-disco.sh.
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;

#define COR (*(volatile u32*)0x08A00000)

struct Importa { const char* lib; u16 versao, attr; u8 n, var; u16 funcs; const u32* nids; void* stubs; };
struct Exporta { const char* lib; u16 versao, attr; u8 n, var; u16 funcs; const void* tabela; };
struct Info { u16 attr; u8 versao[2]; char nome[28]; void* gp; const void *exp, *exp_fim, *imp, *imp_fim; };

#define FUNCAO(nome) asm(".section .stubs,\"ax\"\n.globl " #nome "\n.set noreorder\n" #nome ": jr $ra\nnop\n.set reorder\n.previous\n")

#ifdef MODULO
int inicio(u32 n, void* arg) {
    COR = 0x00C04020;
    return 0;
}
static const u32 kExp[] = {0xD632ACDB, (u32)inicio};
static const struct Exporta kE[] = {{0, 0, 0x8000, 4, 0, 1, kExp}};
const struct Info info __attribute__((section(".rodata.sceModuleInfo"), used)) = {0, {1, 1}, "RhemuModulo", 0, kE, kE + 1, 0, 0};
#else
FUNCAO(sceDisplaySetMode);
FUNCAO(sceDisplaySetFrameBuf);
FUNCAO(sceDisplayWaitVblankStart);
FUNCAO(sceKernelLoadModule);
FUNCAO(sceKernelStartModule);
int sceDisplaySetMode(int, int, int), sceDisplaySetFrameBuf(void*, int, int, int), sceDisplayWaitVblankStart(void);
int sceKernelLoadModule(const char*, int, void*), sceKernelStartModule(int, u32, void*, int*, void*);
static const u32 kN1[] = {NID_sceDisplaySetMode, NID_sceDisplaySetFrameBuf, NID_sceDisplayWaitVblankStart};
static const u32 kN2[] = {NID_sceKernelLoadModule, NID_sceKernelStartModule};
static const struct Importa kI[] = {{"sceDisplay", 0, 0x4001, 5, 0, 3, kN1, sceDisplaySetMode}, {"ModuleMgrForUser", 0, 0x4001, 5, 0, 2, kN2, sceKernelLoadModule}};
int inicio(u32 n, void* arg) {
    u32* v = (u32*)0x44000000;
    int st, q = 0;
    COR = 0x000000FF;   // vermelho: o módulo não rodou
    const int m = sceKernelLoadModule("disc0:/PSP_GAME/USRDIR/MOD.PRX", 0, 0);
    if (m > 0) sceKernelStartModule(m, 0, 0, &st, 0);
    sceDisplaySetMode(0, 480, 272);
    sceDisplaySetFrameBuf(v, 512, 3, 1);
    for (;; q++) {
        for (int y = 0; y < 272; y++)
            for (int x = 0; x < 480; x += 4) {
                const u32 c = ((x + q) ^ y) & 32 ? COR : COR >> 1 & 0x7F7F7F;
                u32* p = v + y * 512 + x;
                p[0] = p[1] = p[2] = p[3] = c;
            }
        sceDisplayWaitVblankStart();
    }
}
const struct Info info __attribute__((section(".rodata.sceModuleInfo"), used)) = {0, {1, 1}, "RhemuPsp", 0, 0, 0, kI, kI + 2};
#endif
