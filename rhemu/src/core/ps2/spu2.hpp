// RH-Emu — SPU2 do PS2 (S6): dois processadores de som iguais ao do PS1 (24 vozes ADPCM, envelope, reverberação), com
// 2 MB de memória, a 48 kHz, mais o som que o IOP manda direto (AutoDMA). As regras das vozes são as do SPU do PS1
// (../ps1/spu.cpp, do ares, ISC); o mapa de registradores vem dos cabeçalhos do ps2sdk.
#pragma once
#include <cstdint>
#include <vector>

#include "iop.hpp"

namespace rhemu::ps2 {

class Spu2 {
public:
    void ligar(Iop& iop);
    void reiniciar();
    void ate(uint64_t t);                  // em ciclos do IOP
    void estado(Arq& a);
    std::vector<int16_t>& som() { return som_; }   // estéreo, 48 kHz
    bool usado() const { return usado_; }  // alguém já ligou uma voz ou mandou som

private:
    static constexpr uint32_t kRam = 0x100000;     // em palavras de 16 bits
    static constexpr uint32_t kPasso = 768;        // ciclos do IOP por amostra
    enum FaseVoz : uint8_t { Desligada, Ataque, Queda, Sustenta, Solta };
    struct Envelope { bool parado, desce, exponencial; uint8_t ritmo; };
    struct Volume { bool ativo, negativo, desce, exponencial; int16_t atual; uint8_t ritmo; };
    struct Voz {
        uint32_t inicio, repete, atual, conta;     // endereços em palavras
        uint16_t taxa, adsr1, adsr2;
        bool tem, ignora_laco, fim_laco, repete_laco, kon, koff, endx;
        uint8_t atraso;
        int16_t ant[2], am[31];
        FaseVoz fase;
        Envelope env;
        int16_t vol_adsr, ultima;
        uint16_t alvo, volr[2];
        Volume vol[2];
    };
    struct Nucleo {
        Voz v[24];
        Volume geral[2];
        uint16_t reg[0x400];                       // como foram escritos (deslocamento em bytes / 2)
        int16_t ruido;
        uint32_t conta_ruido, tsa;
        bool irq;
        uint32_t rev_pos;
        uint8_t rev_n;
        int16_t desce[2][128], sobe[2][64];
        // AutoDMA: blocos de 256 amostras da esquerda e 256 da direita
        std::vector<int16_t> fila;
        size_t pos;
    } n_[2] = {};

    uint16_t ler(uint32_t a);
    void escrever(uint32_t a, uint16_t v);
    uint64_t dma(int c, uint32_t madr, uint32_t palavras, bool para_chip);
    void conferir(uint32_t a);
    void amostra();
    void voz(Nucleo& k, int n, int32_t modula, int32_t& e, int32_t& d);
    void decodificar(Nucleo& k, Voz& v);
    void fase(Voz& v, FaseVoz f);
    void envelope(Voz& v);
    static void por_volume(Volume& v, uint16_t r);
    void andar_volume(Volume& v);
    bool vez(uint32_t inc) const;
    void ruido(Nucleo& k);
    void reverberar(Nucleo& k, int32_t& e, int32_t& d);
    void conta_reverb(Nucleo& k);
    uint32_t end_rev(const Nucleo& k, int r, int32_t menos = 0) const;
    static uint32_t par(const Nucleo& k, uint32_t off) { return ((uint32_t)k.reg[off >> 1] << 16 | k.reg[(off >> 1) + 1]) & (kRam - 1); }

    Iop* iop_ = nullptr;
    int16_t ram_[kRam] = {};
    uint64_t t_ = 0;
    uint32_t relogio_ = 0;
    bool usado_ = false;
    std::vector<int16_t> som_;
};
}  // namespace rhemu::ps2
