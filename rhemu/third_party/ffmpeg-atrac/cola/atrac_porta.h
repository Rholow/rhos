// O que o RH-Emu chama: abre, decodifica um quadro (1024 amostras no ATRAC3, 2048 no ATRAC3+, float de -1 a 1), fecha.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Atrac Atrac;
Atrac *at_abrir(int plus, int canais, int bytes_do_quadro, int junto /* ATRAC3 com estéreo junto (joint stereo) */);
int at_quadro(Atrac *a, const uint8_t *dados, float *planos[2]);   // amostras por canal, ou -1
void at_fechar(Atrac *a);
#ifdef __cplusplus
}
#endif
