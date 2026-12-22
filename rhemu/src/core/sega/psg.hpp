// RH-Emu — SN76489 da Sega (Master System, Game Gear, Mega Drive) e a mistura do som (S4b, D-82).
// O SN76489 segue o component/audio/sn76489 do ares (ISC, Copyright (c) 2004-2025 ares team, Near et al;
// third_party/ares/LICENSE), reescrito com tipos comuns: um tique a cada 16 ciclos do Z80.
#pragma once
#include <cmath>
#include <cstdint>

namespace rhemu::sega {

struct Psg {
    struct Tom { uint16_t conta = 0, passo = 0; uint8_t volume = 15, saida = 0; };
    Tom tom[3];
    uint16_t ruido_conta = 0, ruido_passo = 0, lfsr = 0x8000;
    uint8_t ruido_volume = 15, ruido_saida = 0, ruido_branco = 0, ruido_taxa = 0, ruido_vira = 0;
    uint8_t canal = 0, tipo = 0;

    void escrever(uint8_t v) {
        if (v & 0x80) {
            tipo = v >> 4 & 1;
            canal = v >> 5 & 3;
            if (tipo) {
                (canal < 3 ? tom[canal].volume : ruido_volume) = v & 15;
                return;
            }
            if (canal < 3) tom[canal].passo = uint16_t((tom[canal].passo & 0x3F0) | (v & 15));
        } else {
            if (tipo) {  // o segundo byte também muda o volume, como no chip da Sega
                (canal < 3 ? tom[canal].volume : ruido_volume) = v & 15;
                return;
            }
            if (canal < 3) tom[canal].passo = uint16_t((tom[canal].passo & 0x00F) | (v & 0x3F) << 4);
        }
        if (canal == 2) ruido_passo = tom[2].passo;
        if (canal == 3) {
            ruido_taxa = v & 3;
            ruido_branco = v >> 2 & 1;
            lfsr = 0x8000;
        }
    }
    void tique() {
        for (Tom& t : tom)
            if (!t.conta || !--t.conta) {
                t.conta = t.passo;
                t.saida ^= 1;
            }
        if (!ruido_conta || !--ruido_conta) {
            ruido_conta = ruido_taxa == 3 ? ruido_passo : uint16_t(0x10 << ruido_taxa);
            if (ruido_vira ^= 1) {
                ruido_saida = lfsr & 1;
                const uint16_t b = (lfsr ^ (ruido_branco ? lfsr >> 3 : 0)) & 1;
                lfsr = uint16_t(b << 15 | lfsr >> 1);
            }
        }
    }
    // Volume de cada canal agora (2 dB por passo; 15 = mudo); 0..1
    static float nivel(uint8_t v) {
        static const struct T {
            float n[16];
            T() {
                for (int k = 0; k < 15; k++) n[k] = (float)std::pow(2.0, k * -2.0 / 6.0);
                n[15] = 0;
            }
        } t;
        return t.n[v & 15];
    }
    float canal_agora(int k) const {
        if (k < 3) return tom[k].saida ? nivel(tom[k].volume) : 0;
        return ruido_saida ? nivel(ruido_volume) : 0;
    }
};

// Passa-alta de 20 Hz (tira o nível médio) e passa-baixa opcional, de primeira ordem, como os filtros do ares.
struct Filtro {
    float k_alta = 0, k_baixa = 1, xa = 0, ya = 0, yb = 0;
    void preparar(double taxa, double alta, double baixa) {
        const double pi = 3.14159265358979323846;
        k_alta = (float)std::exp(-2 * pi * alta / taxa);
        k_baixa = baixa > 0 ? (float)(1 - std::exp(-2 * pi * baixa / taxa)) : 1.0f;
        xa = ya = yb = 0;
    }
    float passar(float x) {
        yb += k_baixa * (x - yb);
        ya = k_alta * (ya + yb - xa);
        xa = yb;
        return ya;
    }
};

inline int16_t em_16(float v) {
    v *= 32767.0f;
    return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

}  // namespace rhemu::sega
