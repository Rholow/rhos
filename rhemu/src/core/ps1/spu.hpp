// RH-Emu — SPU do PlayStation (S4b, D-84): 24 vozes ADPCM, envelope, ruído, reverberação, som do CD e a memória de
// 512 KB. As regras vêm do ares (ISC, third_party/ares/ORIGEM.md); aqui o som anda em blocos, um passo a cada 256
// ciclos da CPU (três passos por amostra de 44,1 kHz), só quando alguém olha ou quando pode haver interrupção.
#pragma once
#include <cstdint>
#include <vector>

#include "irq.hpp"
#include "mdec.hpp"  // Fila

namespace rhemu::ps1 {

// De onde vem o som do CD (faixas de áudio e XA), uma amostra por vez.
class SomDoCd {
public:
    virtual ~SomDoCd() = default;
    virtual void amostra(int32_t& e, int32_t& d) = 0;
};

class Spu {
public:
    enum FaseVoz : uint8_t { Desligada, Ataque, Queda, Sustenta, Solta };
    struct Envelope {
        bool parado;     // ritmo máximo: não anda mais
        uint8_t ritmo;
        bool desce, exponencial;
    };
    struct Volume {
        bool ativo;
        int16_t atual;
        uint8_t ritmo;
        bool negativo, desce, exponencial;
    };
    struct Voz {
        uint32_t inicio, repete, atual, conta;
        uint16_t taxa;
        bool tem, ignora_laco, primeira;
        uint8_t atraso;             // amostras até a voz começar depois do KON
        int16_t ant[2];
        int16_t am[3 + 28];         // as três últimas do bloco anterior e as 28 do atual
        bool fim_laco, repete_laco;
        FaseVoz fase;
        Envelope env;
        int16_t vol_adsr, ultima;
        uint16_t alvo;
        Volume vol[2];
        bool kon, koff, endx;
    };
    struct Estado {
        uint8_t ram[512 * 1024];
        uint16_t reg[256];          // 1F801C00–1F801DFF como foram escritos
        Voz v[24];
        Volume geral[2];
        uint64_t t;
        uint8_t passo;
        uint32_t relogio;           // dos envelopes
        int16_t ruido;
        uint32_t conta_ruido;
        Fila<uint16_t, 32> fila;
        uint32_t destino;
        bool pede;
        bool irq;
        uint16_t captura;
        // reverberação
        uint32_t rev_pos;
        uint8_t rev_n;
        int16_t desce[2][128], sobe[2][64];
    } e{};

    Spu(Irq& i, SomDoCd& cd) : irq_(i), cd_(cd) {}
    void reiniciar();
    void andar(uint64_t t);
    // Próximo instante em que algo visível pode mudar: transferência andando ou interrupção ligada.
    uint64_t proximo() const {
        if (modo() >= 2 && !(modo() == 2 ? e.fila.vazia() && e.pede : e.fila.cheia() && e.pede)) return e.t + 256;
        return (e.reg[0xD5] & 0x8040) == 0x8040 ? e.t + (3 - e.passo) * 256u : ~0ull;
    }
    uint16_t ler(uint32_t off);              // off = endereço − 1F801C00
    void escrever(uint32_t off, uint16_t v);
    bool pode_ler() const { return modo() == 3 && e.pede && !e.fila.vazia(); }
    bool pode_escrever() const { return modo() == 2 && e.pede && !e.fila.cheia(); }
    uint32_t dma_ler();
    void dma_escrever(uint32_t v);
    std::vector<int16_t>& som() { return som_; }

private:
    uint32_t modo() const { return e.reg[0xD5] >> 4 & 3; }
    void conferir(uint32_t end) {
        if ((e.reg[0xD5] & 0x40) && !e.irq && e.reg[0xD2] == (uint16_t)(end >> 3)) {
            e.irq = true;
            irq_.subir(IrqSpu);
        }
    }
    uint16_t r16(uint32_t a) const { return (uint16_t)(e.ram[a & 0x7FFFE] | e.ram[(a & 0x7FFFE) | 1] << 8); }
    void w16(uint32_t a, uint16_t v) { e.ram[a & 0x7FFFE] = (uint8_t)v, e.ram[(a & 0x7FFFE) | 1] = (uint8_t)(v >> 8); }
    uint16_t ram_ler(uint32_t a) { conferir(a & 0x7FFFF); return r16(a); }
    void ram_esc(uint32_t a, uint16_t v) { conferir(a & 0x7FFFF); w16(a, v); }
    void bloco_da_fila(bool escreve);
    void despejar();
    void amostra();
    int32_t voz(Voz& v, int n, int32_t modula, int32_t& esq, int32_t& dir);
    void decodificar(Voz& v);
    void fase(Voz& v, int n, FaseVoz f);
    void envelope(Voz& v, int n);
    void por_volume(Volume& v, uint16_t r);
    void andar_volume(Volume& v);
    bool vez(uint32_t inc) const;
    void ruido();
    int32_t interpolar(const Voz& v) const;
    void reverberar(int32_t& e, int32_t& d);
    void conta_reverb();
    uint32_t end_rev(uint32_t a) const;
    int16_t rev_ler(int r, int32_t menos = 0);
    void rev_esc(int r, int32_t v);

    Irq& irq_;
    SomDoCd& cd_;
    std::vector<int16_t> som_;
};

}  // namespace rhemu::ps1
