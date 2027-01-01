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

// Prompt L (D-591): o fundo da lista com a cena do jogo, pronto para a tela inteira (l × a pixels, opaco): a imagem cobre a
// tela sem mudar a proporção (corta as sobras, no meio), é desfocada (três passadas de caixa num quarto do tamanho) e
// escurecida, com um pouco do tom do console (`tom`, 0xRRGGBB) e o alto e o pé mais escuros, onde ficam os consoles e as dicas.
// Só contas inteiras: o mesmo resultado, byte a byte, no PC e no Switch. `de_cima` = usa só a metade de cima de uma imagem em
// pé (a tela de cima do DS).
Imagem preparar_fundo(const Imagem& base, int l, int a, uint32_t tom, bool de_cima = false);

}  // namespace rhemu::app
