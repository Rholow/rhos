// RH-Emu — o que mora dentro de cada SH-2 do Saturn (D-133): divisor, relógios FRT e WDT, DMA (os registradores; quem copia é o
// núcleo), o controlador de interrupções e a memória do cache usada como RAM. Escrito aqui pelo manual do SH7604.
#pragma once
#include <cstdint>

namespace rhemu::sat {

constexpr uint64_t kNunca = ~0ull;

class Sh2Chip {
public:
    struct Dma { uint32_t sar, dar, tcr, chcr, vcr, drcr; uint64_t fim; };
    struct Estado {
        uint64_t t_frc, t_wdt;
        uint32_t dvsr, dvdnt, dvcr, vcrdiv, dvdnth, dvdntl, dvdntuh, dvdntul;
        Dma dma[2];
        uint32_t dmaor, bsc[8], ubc[16];
        uint16_t frc, ocra, ocrb, icr, ipra, iprb, vcra, vcrb, vcrc, vcrd, vcrwdt, icr_int;
        uint8_t tier, ftcsr, tcr, tocr, wtcsr, wtcnt, rstcsr, sbycr, ccr, sci[6];
        uint8_t irl, irl_vetor, nmi, mestre;
    } e{};
    alignas(4096) uint8_t cache[4096] = {};

    void reiniciar(bool mestre, uint64_t t);
    // o = endereço & 0x1FF (0xFFFFFE00 a 0xFFFFFFFF); t = agora, em ciclos.
    uint32_t ler(uint32_t o, uint32_t larg, uint64_t t);
    void esc(uint32_t o, uint32_t v, uint32_t larg, uint64_t t);
    void captura(uint64_t t);                         // o outro processador escreveu no MINIT/SINIT
    void andar(uint64_t t) { frt(t), wdt(t); }
    uint64_t evento(uint64_t t) const;                // quando um relógio pode pedir interrupção
    uint32_t ftcsr_vale(uint64_t t) const;            // por quantos ciclos o FTCSR lido agora ainda é o mesmo (D-246)
    int dma_pronta() const {                          // canal que deve começar agora, ou -1
        if ((e.dmaor & 7) != 1) return -1;
        for (int k = 0; k < 2; k++) if ((e.dma[k].chcr & 3) == 1 && e.dma[k].fim == kNunca) return k;
        return -1;
    }
    // O pedido mais alto: nível em `nivel` (0 = nenhum; 16 = NMI), devolve o vetor.
    uint32_t pedido(uint32_t& nivel) const;

private:
    void frt(uint64_t t);
    void wdt(uint64_t t);
    void dividir(bool longo);
    uint32_t ler8(uint32_t o, uint64_t t);
    void esc8(uint32_t o, uint8_t v, uint64_t t);
    uint8_t tmp_ = 0;   // metade alta das escritas de 16 bits do FRT
};

}  // namespace rhemu::sat
