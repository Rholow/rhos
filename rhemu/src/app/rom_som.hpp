// RH-Emu — o programa de NES do "Teste de som" (Prompt S, D-541): nosso, montado aqui. A cada 16 quadros troca a nota dos
// dois pulsos (com o volume caindo), do triângulo e do ruído: uma musiquinha que usa quatro dos cinco canais.
#pragma once
#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace rhemu::app {
inline std::vector<uint8_t> rom_som_nes() {
  std::vector<uint8_t> r(16 + 0x4000 + 0x2000);   // NROM: 16 KB de programa em C000, 8 KB de imagem em branco
  const uint8_t cab[] = {'N', 'E', 'S', 0x1A, 1, 1};
  std::copy(std::begin(cab), std::end(cab), r.begin());
  size_t em = 16;
  const auto p = [&](std::initializer_list<int> b) { for (const int v : b) r[em++] = static_cast<uint8_t>(v); };
  const auto grava = [&](int valor, int reg) { p({0xA9, valor, 0x8D, reg, 0x40}); };       // LDA #valor; STA $40reg
  const auto nota = [&](int reg, bool metade) {                                            // LDA $FF00,X; (LSR A;) STA $40reg
    p({0xBD, 0x00, 0xFF});
    if (metade) p({0x4A});
    p({0x8D, reg, 0x40});
  };
  p({0x78, 0xD8, 0xA2, 0xFF, 0x9A});       // SEI; CLD; LDX #$FF; TXS
  grava(0x40, 0x17), grava(0x0F, 0x15);    // sem o IRQ do APU; pulsos, triângulo e ruído ligados
  grava(0x08, 0x01), grava(0x08, 0x05);    // pulsos sem deslize
  p({0xA9, 0, 0x85, 0, 0x85, 1});          // quadro e nota = 0
  const size_t laco = em;
  p({0x2C, 0x02, 0x20, 0x10, 0xFB});       // espera o vblank
  p({0xE6, 0, 0xA5, 0, 0x29, 0x0F, 0xD0, static_cast<int>(laco) - static_cast<int>(em) - 8});   // só a cada 16 quadros
  p({0xE6, 1, 0xA5, 1, 0x29, 7, 0xAA});    // X = a nota, de 0 a 7
  grava(0x86, 0x00), nota(0x02, false), grava(0x08, 0x03);   // pulso 1: 50%
  grava(0x44, 0x04), nota(0x06, true), grava(0x08, 0x07);    // pulso 2: 25%, uma oitava acima
  grava(0xFF, 0x08), nota(0x0A, false), grava(0x08, 0x0B);   // triângulo, uma oitava abaixo
  grava(0x02, 0x0C), p({0x8A, 0x8D, 0x0E, 0x40}), grava(0x08, 0x0F);   // ruído curto
  const int volta = 0xC000 + static_cast<int>(laco) - 16;
  p({0x4C, volta & 255, volta >> 8});
  em = 16 + 0x3F00;
  p({213, 169, 142, 106, 142, 169, 190, 159});   // dó, mi, sol, dó, sol, mi, ré, fá
  em = 16 + 0x3FFA;
  p({volta & 255, volta >> 8, 0x00, 0xC0, volta & 255, volta >> 8});
  return r;
}
}  // namespace rhemu::app
