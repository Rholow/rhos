// RH-Emu — PSP: som (sceAudio e sceSasCore), S5. Cada saída soma as amostras dela num anel de 44100 Hz na hora em que
// tocariam; o núcleo leva o que já passou.
#pragma once
#include <vector>

#include "psp.hpp"

namespace rhemu::psp {

struct Canal {
    uint8_t reservado = 0, mono = 0, tocou = 0, sobra = 0;
    uint32_t n = 0, vol_e = 0x8000, vol_d = 0x8000, hz = 44100;
    uint64_t fim = 0;           // amostra (44100 Hz) em que o que foi pedido acaba
    uint32_t ultimo = 0;
};
struct Voz {
    enum : uint8_t { Nada, Vag, Pcm, Ruido, Onda, Triangulo, Atrac };
    uint8_t tipo = Nada, ligada = 0, pausa = 0, acabou = 1, repete = 0, fase = 0;  // fase: 0 ataque, 1 queda, 2 sustenta, 3 solta, 4 parada
    uint8_t seco = 1, molhado = 1;
    uint32_t end = 0, tam = 0, laco = 0;
    int32_t pitch = 0x1000, vol[4] = {0x1000, 0x1000, 0, 0};
    uint32_t pos = 0, frac = 0;             // em amostras
    int32_t bloco = -1, laco_bloco = 0, hist[2] = {}, amostra[28] = {};
    int32_t ruido = 0;
    int64_t alt = 0;                        // envelope, 0 a 0x40000000
    int32_t taxa[4] = {0, 0, 0, 0}, modo[4] = {0, 1, 1, 1}, nivel = 0;
    int32_t ant = 0;
};
struct Audio {
    static constexpr uint32_t kAnel = 1u << 16;
    Canal ch[9];                            // 8 canais e a saída com conversão de frequência
    std::vector<int32_t> anel = std::vector<int32_t>(kAnel * 2);
    uint64_t lido = 0;
    Voz voz[32];
    uint32_t grao = 256, vozes = 32, modo_saida = 0, sas_ok = 0, freq_sas = 44100;
    uint32_t semente = 0x12345678;
    void reiniciar(Psp& p);
    void evento(Psp&) {}
    void arq(Arq& a);
    uint64_t agora(const Psp& p) const { return p.t * 44100 / kHz; }
    void somar(Psp& p, Canal& c, uint32_t e, int ve, int vd);
    // Leva as amostras até agora (estéreo, 16 bits).
    void levar(Psp& p, std::vector<int16_t>& s);
    void sas(Psp& p, uint32_t core, uint32_t saida, bool mistura, int ve, int vd);
};

}  // namespace rhemu::psp
