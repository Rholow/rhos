// license:BSD-3-Clause
// copyright-holders:ElSemi, Deunan Knute, R. Belmont
// thanks-to: kingshriek
// RH-Emu — som do Dreamcast (D-131): o AICA, com os 64 canais e o DSP. Vem do MAME (sound/aica.cpp e aicadsp.cpp, BSD-3), que
// foi reescrito aqui para andar por amostra e guardar tudo num estado só. Ver third_party/mame/ORIGEM.md.
#pragma once
#include <cstdint>
#include <vector>

namespace rhemu::dc {

class Aica {
public:
    static constexpr uint32_t kRam = 0x200000;
    enum Irq : uint32_t { IrqMidi = 0x8, IrqDma = 0x10, IrqScpu = 0x20, IrqTimerA = 0x40, IrqTimerB = 0x80, IrqTimerC = 0x100, IrqAmostra = 0x400 };
    struct Canal {
        uint32_t pos, passo;           // 20.12
        uint32_t adpcm;                // amostras já decodificadas do ADPCM
        int32_t ant, prox, quant, ant_laco, quant_laco;
        int32_t eg, ar, d1r, d2r, rr, dl;   // volume em 10.16
        int32_t filtro, f1, f2;        // o filtro passa-baixas: valor da curva e as duas saídas de antes
        uint32_t lfo;                  // fase, 8.24
        uint8_t ligado, fase, fase_f, fim_laco;
    };
    struct Dsp {
        int32_t temp[128], mems[32], mixs[16];
        uint32_t dec;
        int16_t exts[2], efreg[16];
    };
    struct Estado {
        uint16_t r[0x1200];            // os registradores, um a cada 4 bytes
        Canal c[64];
        Dsp d;
        uint32_t scipd, mcipd, timer[3];
        uint32_t ruido;
        uint8_t nivel, fiq, armreset;
    } e{};

    Aica();
    void reiniciar();
    void ligar(uint8_t* ram) { ram_ = ram; }
    uint32_t ler(uint32_t o);                          // o = deslocamento no bloco de registradores
    void esc(uint32_t o, uint32_t v, uint32_t mascara = 0xFFFF);
    void amostra(int16_t cd_e, int16_t cd_d, int16_t* sai);   // uma amostra estéreo; anda os timers
    bool fiq() const { return e.fiq; }
    bool irq_sh4() const { return (e.mcipd & reg(0x28B4) & 0x7FF) != 0; }
    void pedir(uint32_t bits) { e.scipd |= bits, e.mcipd |= bits, ver_arm(); }
    void refazer() { programa_novo_ = true; }          // depois de carregar um estado

private:
    uint16_t reg(uint32_t o) const { return e.r[o >> 2]; }
    uint16_t rc(int n, uint32_t o) const { return e.r[(uint32_t)n * 32 + (o >> 2)]; }
    void ver_arm();
    void tecla();
    void comecar(int n);
    void taxas(int n);
    void dma();
    int32_t canal(int n);
    void dsp();
    void preparar_dsp();
    uint8_t m8(uint32_t a) const { return ram_[a & (kRam - 1)]; }
    int16_t m16(uint32_t a) const { a &= kRam - 2; return (int16_t)(ram_[a] | ram_[a + 1] << 8); }

    struct PassoDsp { uint8_t tra, twt, twa, xsel, ysel, ira, iwt, iwa, table, mwt, mrd, ewt, ewa, adrl, frcl, shift, yrl, negb, zero, bsel, nofl, masa, adreb, nxadr; };
    PassoDsp prog_[128];
    int passos_ = 0;
    bool programa_novo_ = true;
    uint8_t* ram_ = nullptr;
    int32_t ar_[64], dr_[64], vol_[1024];              // vol_: atenuação de 0,375/4 dB por passo
    uint32_t lfo_[32];
    int32_t plfo_[8][256];
};

}  // namespace rhemu::dc
