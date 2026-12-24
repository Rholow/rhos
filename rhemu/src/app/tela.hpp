// RH-Emu — tela de texto do app (menus, avisos e o contador de FPS).
//
// Uma imagem ARGB de 32 bits na memória (0xAARRGGBB; alfa 0 = transparente), desenhada com a fonte
// 8×8 de domínio público (third_party/font8x8), com acentos (U+00A0–U+00FF). O vídeo de cada
// plataforma (OpenGL no Switch, Vulkan no PC) só sobe a imagem pronta. É portátil e testada no PC.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rhemu::app {

class Tela {
 public:
  Tela(unsigned largura, unsigned altura);

  unsigned largura() const { return largura_; }
  unsigned altura() const { return altura_; }
  const uint32_t* pixels() const { return px_.data(); }

  void limpar(uint32_t argb);
  void retangulo(int x, int y, int l, int a, uint32_t argb);
  // Desenha texto UTF-8 (com "\n" quebrando linha); devolve a largura em pixels da linha mais larga.
  int texto(int x, int y, const std::string& utf8, uint32_t argb, int escala = 1);
  // Texto com sombra de 1 pixel (legível por cima do jogo).
  int texto_sombra(int x, int y, const std::string& utf8, uint32_t argb, int escala = 1);
  static int largura_texto(const std::string& utf8, int escala = 1);

  // Testes: cada texto escrito desde o último limpar(), com a cor (nulo = não anota, o normal).
  struct Escrito { int x, y; uint32_t argb; std::string texto; };
  std::vector<Escrito>* diario = nullptr;

  // Quebra o texto em linhas de no máximo "colunas" caracteres (por palavra).
  static std::vector<std::string> quebrar(const std::string& utf8, size_t colunas);

 private:
  unsigned largura_, altura_;
  std::vector<uint32_t> px_;
  void ponto(int x, int y, uint32_t argb);
};

// Decodifica UTF-8 em pontos de código (inválido vira '?').
std::u32string utf8_para_u32(const std::string& s);

// Cores da interface: fundo escuro, texto claro, destaque azul.
namespace cor {
constexpr uint32_t Fundo = 0xFF14171C;
constexpr uint32_t Painel = 0xFF20252D;
constexpr uint32_t Texto = 0xFFE8EAED;
constexpr uint32_t Apagado = 0xFF8A919C;
constexpr uint32_t Destaque = 0xFF3D8BFD;
constexpr uint32_t Aviso = 0xFFFFB020;
constexpr uint32_t Erro = 0xFFFF5A5A;
constexpr uint32_t Ok = 0xFF4CD07D;
constexpr uint32_t Transparente = 0x00000000;
constexpr uint32_t Sombra = 0xC0000000;
}  // namespace cor

}  // namespace rhemu::app
