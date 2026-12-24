// license:BSD-3-Clause
// copyright-holders:Angelo Salese, R. Belmont
// RH-Emu — o SMPC do Saturn (D-133): liga e desliga os processadores, relógio, área de saves pequena e controles. A partir do MAME
// (sega/smpc.cpp, BSD-3), com os controles escritos aqui.
#pragma once
#include <cstdint>

namespace rhemu::sat {

class Smpc {
public:
    enum Comando : uint8_t { MshOn = 0, SshOn = 2, SshOff = 3, SndOn = 6, SndOff = 7, CdOn = 8, CdOff = 9, SysRes = 13, Ck352 = 14, Ck320 = 15, IntBack = 16, SetTime = 22, SetSmem = 23, Nmi = 24, ResEnab = 25, ResDisa = 26 };
    struct Controle { uint16_t botoes = 0xFFFF; uint8_t x = 128, y = 128, l = 0, r = 0, modo3d = 0, ligado = 0; };   // botões em zero = apertado
    struct Estado {
        uint64_t t_cmd, t_seg;            // quando o comando acaba; próximo segundo do relógio
        uint8_t ireg[7], oreg[32], comreg, sr, sf, pdr[2], ddr[2], iosel, exle;
        uint8_t smem[4], relogio[7], ajustado, etapa, modo, sem_reset, regiao;
        uint8_t escravo, som, cd, clock352;
    } e{};
    Controle c[2];
    void* dono = nullptr;
    void (*comando)(void*, uint8_t) = nullptr;        // o que mexe com o resto do console
    void (*irq)(void*) = nullptr;

    void reiniciar(uint64_t t, uint8_t regiao);
    void por_hora(uint32_t unix_s);
    uint32_t ler(uint32_t o);
    void esc(uint32_t o, uint8_t v, uint64_t t);
    uint64_t evento() const { return e.t_cmd < e.t_seg ? e.t_cmd : e.t_seg; }
    void andar(uint64_t t, uint32_t hz);

private:
    void intback();
    void perifericos();
    uint8_t porta(int p) const;
    void segundo();
};

}  // namespace rhemu::sat
