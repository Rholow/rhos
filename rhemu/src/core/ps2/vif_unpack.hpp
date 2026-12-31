// RH-Emu — PS2: o UNPACK do VIF (D-445), que espalha os vértices do jogo na memória da VU.
#pragma once
#include <cstddef>
#include <cstdint>

namespace rhemu::ps2 {

struct PedidoUnpack {
    uint32_t cmd, cycle, mode, mask, tops, lim;   // tops: já 0 na VU0; lim: última linha da memória
    uint32_t* row;                                // os modos 2 e 3 escrevem aqui
    const uint32_t* col;
    const uint8_t* dados;
    size_t tam;                                   // em bytes; o que faltar vale 0
    uint8_t* mem;
};
void unpack_devagar(const PedidoUnpack& p);       // uma palavra de cada vez, qualquer caso: a referência dos testes
void unpack_vif(const PedidoUnpack& p);           // um vetor de cada vez no caso comum; igual ao de cima

}  // namespace rhemu::ps2
