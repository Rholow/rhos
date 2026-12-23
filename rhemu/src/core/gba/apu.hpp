// RH-Emu — som do Game Boy Advance (S4b, D-83): os quatro canais do Game Boy (onda com dois bancos) e as duas filas
// de som direto. Regras do SkyEmu (MIT); a conta é por área: cada amostra é a média exata do nível no período dela.
#pragma once
#include <cstdint>
#include <vector>

namespace rhemu::gba {

class Apu {
public:
    static constexpr uint32_t kCiclosAmostra = 512;  // 32768 Hz

    struct Estado {
        uint64_t t;
        uint8_t reg[0x48];      // 0x60–0xA7 como foram escritos
        uint8_t onda[2][16];
        uint32_t seq_falta, seq_passo, amostra_falta;
        struct Canal {
            uint32_t falta, passo, freq, compr, vol, env_t;
            uint8_t ligado, env_ativo;
        } c[4];
        uint32_t lfsr, sweep_t, sweep_freq;
        uint8_t sweep_ligado;
        struct Fila {
            int8_t d[32];
            uint8_t ini, n;
            int8_t nivel;
        } f[2];
        float ac[2], xa[2], ya[2];  // acumulado da amostra e filtro da corrente contínua
    } e{};

    void reiniciar(uint64_t t);
    void andar(uint64_t t, std::vector<int16_t>& saida);
    uint8_t ler(uint32_t off) const;          // off a partir de 0x60
    void escrever(uint32_t off, uint8_t v);   // já andado até agora
    void empurrar(int fila, uint8_t v);
    bool tirar(int fila);                     // estouro do timer: true = pede mais dados (DMA)
    uint16_t cnt_h() const { return (uint16_t)(e.reg[0x22] | e.reg[0x23] << 8); }
    bool ligado() const { return e.reg[0x24] & 0x80; }

private:
    void disparar(int k);
    void passo_seq();
    uint32_t sweep(bool grava);
    float integrar(int k, uint32_t n);
    uint32_t periodo(int k) const;
};

}  // namespace rhemu::gba
