// RH-Emu — som do Nintendo DS (D-127): 16 canais (PCM de 8 e 16 bits, IMA-ADPCM, onda quadrada e ruído), as duas capturas e
// o misturador a 32,7 kHz. Escrito aqui, pela documentação pública (GBATEK).
#pragma once
#include <cstdint>
#include <vector>

#include "../jit/executor.hpp"

namespace rhemu::nds {

class Som {
public:
    static constexpr uint32_t kCiclosAmostra = 1024;   // do ARM7
    void reiniciar(uint64_t t) { e = {}, e.t = t, e.bias = 0x200; }
    void ligar(const jit::Mapa* m, void* dono, void (*gravar)(void*, uint32_t, uint32_t, uint32_t)) { mapa_ = m, dono_ = dono, gravar_ = gravar; }
    void andar(uint64_t t, std::vector<int16_t>& saida);
    uint32_t ler(uint32_t o) const;                         // 32 bits, o = 0x000..0x11C (de 4000400h)
    void esc(uint32_t o, uint32_t v, uint32_t masc);

    struct Canal {
        uint32_t cnt, sad, len, tmr_pnt;   // tmr nos 16 bits de baixo, pnt nos de cima
        int32_t pos;                       // amostra atual (negativa = ainda começando)
        uint32_t conta;                    // do timer
        int32_t valor, indice;             // valor atual em 16 bits e índice do ADPCM
        int32_t laco_valor, laco_indice;
        uint32_t ruido;
    };
    struct Captura { uint32_t cnt, dad, len, conta, pos; };
    struct Estado {
        uint64_t t;
        Canal canal[16];
        Captura cap[2];
        uint32_t cntg, bias;
    } e{};

private:
    void comecar(int k);
    void passo(int k);
    void capturar(int k, int32_t v);
    uint32_t mem8(uint32_t a) const { const uint8_t* p = mapa_->ler[(a & 0x0FFFFFFF) >> mapa_->bits_pagina]; return p ? p[a & (mapa_->tamanho_pagina() - 1)] : 0; }
    const jit::Mapa* mapa_ = nullptr;
    void* dono_ = nullptr;
    void (*gravar_)(void*, uint32_t, uint32_t, uint32_t) = nullptr;   // endereço, valor, largura
};

}  // namespace rhemu::nds
