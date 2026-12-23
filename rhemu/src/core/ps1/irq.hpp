// RH-Emu — interrupções do PlayStation (S4b, D-84): cada fonte marca o I_STAT na subida da linha dela.
#pragma once
#include <cstdint>

namespace rhemu::ps1 {

enum Fonte : uint8_t { IrqVblank, IrqGpu, IrqCd, IrqDma, IrqT0, IrqT1, IrqT2, IrqSio, IrqSio1, IrqSpu, IrqPio };

struct Irq {
    uint16_t estado = 0, mascara = 0, nivel = 0;
    void subir(int f) {
        if (!(nivel >> f & 1)) estado |= (uint16_t)(1u << f);
        nivel |= (uint16_t)(1u << f);
    }
    void baixar(int f) { nivel &= (uint16_t)~(1u << f); }
    void pulsar(int f) { estado |= (uint16_t)(1u << f); }
    void linha(int f, bool l) { l ? subir(f) : baixar(f); }
    bool pendente() const { return estado & mascara & 0x7FF; }
};

}  // namespace rhemu::ps1
