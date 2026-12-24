// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
// thanks-to: kingshriek
// RH-Emu — som do Saturn (D-137): o SCSP, com os 32 canais, a modulação de um canal pelo outro (FM) e o DSP. Vem do MAME
// (sound/scsp.cpp e scspdsp.cpp, BSD-3), que foi reescrito aqui para andar por amostra e guardar tudo num
// estado só; a curva de volume, o LFO e a fila de memória do DSP seguem o que se mediu no chip. Ver
// third_party/mame/ORIGEM.md.
#pragma once
#include <cstdint>

namespace rhemu::sat {

class Scsp {
public:
    static constexpr uint32_t kRam = 0x80000;
    enum Irq : uint32_t { IrqMidi = 0x8, IrqDma = 0x10, IrqCpu = 0x20, IrqTimerA = 0x40, IrqAmostra = 0x400 };
    struct Canal {
        uint32_t pos;                  // posição da amostra (16 bits) e a fração (14 bits)
        int32_t eg;                    // atenuação: 0 (cheio) a 0x3FF (mudo)
        uint16_t lfo_conta;
        uint8_t lfo, toca, fase, volta, no_laco, quieto;   // volta: de trás para a frente
    };
    struct Dsp {
        int32_t temp[128], mems[32], mixs[16];
        int32_t acc, ent, yreg, frc, adrs, lido;
        uint32_t dec, ende;
        int16_t exts[2], efreg[16];
        uint16_t escrito;
        uint8_t pende;                 // 1 = leitura com expoente, 2 = leitura direta, 3 = escrita
    };
    struct Estado {
        uint16_t r[0x800];             // os registradores como foram escritos
        Canal c[32];
        Dsp d;
        int16_t pilha[64], atraso[4];
        uint32_t scipd, mcipd, conta, ruido;   // conta: um por canal
        int32_t recarga[3];
        uint8_t timer[3], tecla;
        uint16_t monitor;
    } e{};
    void* dono = nullptr;
    void (*sujou)(void*, uint32_t off, uint32_t n) = nullptr;   // a DMA dele escreveu na memória do som

    Scsp() { reiniciar(); }
    void reiniciar();
    void ligar(uint8_t* ram) { ram_ = ram; }
    uint16_t ler(uint32_t o);                          // o = deslocamento no bloco de registradores
    void esc(uint32_t o, uint16_t v, uint16_t mascara = 0xFFFF);
    void amostra(int16_t cd_e, int16_t cd_d, int16_t* sai);   // uma amostra estéreo; anda os timers
    uint32_t nivel() const;                            // interrupção do 68000 (0 a 7)
    bool irq_sh2() const { return (e.mcipd & e.r[0x42A / 2] & 0x7FF) != 0; }
    void refazer() { programa_novo_ = true; }          // depois de carregar um estado

private:
    uint16_t reg(uint32_t o) const { return e.r[o >> 1]; }
    uint16_t rc(int n, uint32_t o) const { return e.r[((uint32_t)n * 32 + o) >> 1]; }
    void dma();
    void curva(int n);
    void posicao(int n);
    int32_t canal(int n);
    void dsp();
    void preparar_dsp();
    int32_t m8(uint32_t a) const { a &= 0xFFFFF; return a < kRam ? (int16_t)(ram_[a] << 8) : 0; }
    int32_t m16(uint32_t a) const { a &= 0xFFFFE; return a < kRam ? (int16_t)(ram_[a] << 8 | ram_[a + 1]) : 0; }

    struct PassoDsp { uint8_t tra, twt, twa, xsel, ysel, ira, iwt, iwa, table, mwt, mrd, ewt, ewa, adrl, frcl, shift, yrl, negb, zero, bsel, nofl, coef, masa, adreb, nxadr; };
    PassoDsp prog_[128];
    int passos_ = 0;
    bool programa_novo_ = true;
    uint8_t* ram_ = nullptr;
};

}  // namespace rhemu::sat
