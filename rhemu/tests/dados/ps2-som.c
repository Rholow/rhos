// Módulo do IOP do nosso disco de teste de PS2: sem nenhuma importação, põe uma senoide de 28 amostras no SPU2 e a toca
// numa voz à esquerda (48000 / 28 = 1714,3 Hz) e noutra à direita com metade da nota (857,1 Hz). Ver ps2-disco.sh.
typedef unsigned short u16;
typedef unsigned u32;
#define S(a) (*(volatile u16*)(0xBF900000 + (a)))
int _start(void) {
    S(0x59A) = 0x8000;                       // ATTR do núcleo 1: ligado
    S(0x5A8) = 0, S(0x5AA) = 0x2800;         // TSA
    S(0x5AC) = 0x0703;                       // passo 3, filtro 0; começo, repete e fim do laço no mesmo bloco
    // round(7 * sen(2πk / 28)), 4 bits por amostra, a primeira nos bits de baixo; ADPCM sem previsão.
    S(0x5AC) = 0x4320, S(0x5AC) = 0x7765, S(0x5AC) = 0x4567, S(0x5AC) = 0xE023;
    S(0x5AC) = 0xABCD, S(0x5AC) = 0xA999, S(0x5AC) = 0xEDCB;
    for (int v = 0; v < 2; v++) {
        const u32 b = 0x400 + 16 * v, e = 0x5C0 + 12 * v;
        S(b + 0) = v ? 0 : 0x3000, S(b + 2) = v ? 0x3000 : 0, S(b + 4) = v ? 0x800 : 0x1000;
        S(b + 6) = 0x000F, S(b + 8) = 0x0000;
        S(e) = 0, S(e + 2) = 0x2800, S(e + 4) = 0, S(e + 6) = 0x2800;
    }
    S(0x588) = 3, S(0x590) = 3;              // VMIXL, VMIXR
    S(0x598) = 0xFFF;                        // MMIX
    S(0x788) = 0x3FFF, S(0x78A) = 0x3FFF;    // MVOL
    S(0x5A0) = 3;                            // KON
    return 0;
}
