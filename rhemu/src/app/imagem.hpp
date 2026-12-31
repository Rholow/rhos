// RH-Emu — imagens das capas (Prompt V, D-460): PNG e JPG lidos pelo stb_image (third_party/stb), reduzidos com média por
// área e gravados em PNG pelo stb_image_write. Pixels em 0xAARRGGBB, como a Tela.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rhemu::app {

struct Imagem {
  int l = 0, a = 0;
  std::vector<uint32_t> px;   // l × a, 0xAARRGGBB
  bool vazia() const { return px.empty(); }
};

// false = não é PNG nem JPG (ou estragado).
bool ler_imagem(const std::vector<uint8_t>& bytes, Imagem& img);
// Do tamanho que couber em l × a sem mudar a proporção (nunca aumenta além do original quando `so_diminui`).
Imagem caber(const Imagem& img, int l, int a, bool so_diminui = false);
// PNG em memória (vazio = falhou).
std::vector<uint8_t> png(const Imagem& img);

}  // namespace rhemu::app
