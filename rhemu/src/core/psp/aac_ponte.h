/* RH-Emu — PSP: a porta para o AAC-LC do FAAD2 (third_party/faad2, GPL 2 ou mais nova, D-390). */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct Aac Aac;
Aac* aac_abrir(int hz, int canais);
void aac_fechar(Aac*);
/* Um quadro sem cabeçalho ADTS. Devolve quantos bytes leu, ou 0 se os dados não prestam; `sai` recebe 1024 amostras estéreo. */
int aac_quadro(Aac*, const uint8_t* d, int n, int16_t* sai);
/* A semente do ruído (PNS), para o estado salvo. */
void aac_semente(Aac*, uint32_t v[2], int por);
#ifdef __cplusplus
}
#endif
