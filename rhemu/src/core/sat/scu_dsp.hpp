// license:BSD-3-Clause
// copyright-holders:Angelo Salese, Mariusz Wojcieszek
// RH-Emu — o DSP do SCU do Saturn (D-133). A partir do MAME (cpu/scudsp, BSD-3), reescrito para andar em fatias e guardar tudo num
// estado só. A DMA dele acontece na hora, e a marca T0 fica ligada pelo tempo que ela levaria.
#pragma once
#include <cstdint>

namespace rhemu::sat {

class ScuDsp {
public:
    struct Estado {
        uint32_t prog[256], ram[4][64];
        uint32_t ct[4], pc, top, lop, ra0, wa0, ra, depois;   // depois: endereço + 1 da instrução de atraso
        int32_t rx, ry;
        uint64_t p, a, alu;                                   // 48 bits
        uint32_t t0;                                          // passos que faltam da DMA
        uint8_t z, s, c, v, fim, ligado, pausa;
    } e{};
    void* dono = nullptr;
    uint32_t (*ler)(void*, uint32_t end, uint32_t larg) = nullptr;
    void (*esc)(void*, uint32_t end, uint32_t v, uint32_t larg) = nullptr;
    void (*irq)(void*) = nullptr;

    void reiniciar() { e = {}; }
    uint32_t ler_ctrl();
    void esc_ctrl(uint32_t v);
    void esc_prog(uint32_t v) { if (!e.ligado) e.prog[e.pc++ & 255] = v, e.pc &= 255; }
    void esc_end(uint32_t v) { e.ra = v & 255; }
    uint32_t ler_dado() { if (e.ligado) return ~0u; const uint32_t v = e.ram[e.ra >> 6 & 3][e.ra & 63]; e.ra = (e.ra + 1) & 255; return v; }
    void esc_dado(uint32_t v) { if (!e.ligado) e.ram[e.ra >> 6 & 3][e.ra & 63] = v, e.ra = (e.ra + 1) & 255; }
    void andar(uint32_t passos);

private:
    void passo();
    void conta(uint32_t i);
    void dma(uint32_t i);
    bool condicao(uint32_t c) const;
    void por(uint32_t d, uint32_t v);
};

}  // namespace rhemu::sat
