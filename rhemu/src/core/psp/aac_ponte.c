/* RH-Emu — PSP: a porta para o AAC-LC do FAAD2 (GPL 2 ou mais nova, D-390). */
#include "common.h"
#include "structs.h"

#include <string.h>

#include "aac_ponte.h"

Aac* aac_abrir(int hz, int canais) {
    static const int kHz[12] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000};
    int k = 0;
    while (k < 11 && kHz[k] != hz) k++;
    NeAACDecHandle h = NeAACDecOpen();
    if (!h) return 0;
    NeAACDecConfigurationPtr c = NeAACDecGetCurrentConfiguration(h);
    c->defObjectType = LC, c->outputFormat = FAAD_FMT_16BIT, c->dontUpSampleImplicitSBR = 1;
    NeAACDecSetConfiguration(h, c);
    /* AudioSpecificConfig: AAC-LC, frequência, canais */
    uint8_t asc[2] = {(uint8_t)(2 << 3 | k >> 1), (uint8_t)(k << 7 | canais << 3)}, cn = 0;
    unsigned long f = 0;
    if (NeAACDecInit2(h, asc, 2, &f, &cn) < 0) {
        NeAACDecClose(h);
        return 0;
    }
    return (Aac*)h;
}
void aac_fechar(Aac* a) { NeAACDecClose((NeAACDecHandle)a); }
int aac_quadro(Aac* a, const uint8_t* d, int n, int16_t* sai) {
    NeAACDecFrameInfo i;
    const int primeiro = ((NeAACDecStruct*)a)->frame == 0;
    const int16_t* s = (const int16_t*)NeAACDecDecode((NeAACDecHandle)a, &i, (uint8_t*)d, (unsigned long)n);
    if (i.error || (!s && !primeiro)) return 0;
    if (sai) {
        memset(sai, 0, 1024 * 4);
        if (s && i.samples && i.channels)
            for (unsigned k = 0; k < 1024 && (k + 1) * i.channels <= i.samples; k++)
                sai[2 * k] = s[k * i.channels], sai[2 * k + 1] = s[k * i.channels + (i.channels > 1)];
    }
    return (int)i.bytesconsumed;
}
void aac_semente(Aac* a, uint32_t v[2], int por) {
    NeAACDecStruct* h = (NeAACDecStruct*)a;
    if (por) h->__r1 = v[0], h->__r2 = v[1];
    else v[0] = h->__r1, v[1] = h->__r2;
}
