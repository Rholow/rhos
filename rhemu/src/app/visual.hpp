// RH-Emu — o visual novo do app (Prompt V, D-456 a D-458): o fundo com a onda suave, os ícones dos consoles (formas simples
// desenhadas aqui, sem logotipo de ninguém), o quadro no lugar de uma capa que falta e a barra de dicas de baixo, posta pela
// largura medida de cada dica. Tudo desenha na Tela, em pontos (640×360).
#pragma once

#include <cstdint>
#include <map>
#include <tuple>
#include <string>
#include <utility>
#include <vector>

#include "tela.hpp"

namespace rhemu::app::visual {

// As cores do fundo de cada console (a lista muda de cor ao trocar de console, como o menu do PSP muda com o mês).
struct Tema {
  uint32_t topo, baixo, onda;
};
Tema tema(const std::string& sistema);

// O fundo inteiro: o degradê e três ondas claras e suaves que andam com `quadro` (paradas se `anda` = false). Guarda a faixa
// das ondas já desenhada (refeita só quando o tema ou o tamanho da tela muda).
class Fundo {
 public:
  void desenhar(Tela& t, const Tema& c, long quadro, bool anda);

 private:
  int w_ = 0, h_ = 0, y0_ = 0, y1_ = 0;
  Tema tema_{};
  std::vector<uint32_t> faixa_;
};

// O ícone de um console, guardado por tamanho de pixel (só é desenhado de novo quando o tamanho muda).
class Icones {
 public:
  // Centro e lado em pontos; `alfa` de 0 a 255 (os consoles longe da seleção ficam mais apagados).
  void desenhar(Tela& t, const std::string& sistema, float cx, float cy, float lado, unsigned alfa = 255);
  // O quadro no lugar de uma capa (a caixa, o ícone e, no grande, o nome do console), guardado pronto por tamanho.
  void sem_capa(Tela& t, const std::string& sistema, const std::string& nome_console, float x, float y, float lado, bool grande,
                unsigned alfa = 255);

 private:
  const std::vector<uint32_t>& base(const std::string& sistema, int n);
  std::map<std::pair<std::string, int>, std::vector<uint32_t>> feitos_;   // por console e lado em pixels
  std::map<std::tuple<std::string, int, unsigned>, std::vector<uint32_t>> claros_;   // e com o brilho (de 8 em 8)
  std::map<std::tuple<std::string, int, bool>, std::vector<uint32_t>> caixas_;
};

// No lugar da capa: um quadro com o ícone e o nome do console (sem internet, ou sem capa achada).
void sem_capa(Tela& t, Icones& ic, const std::string& sistema, const std::string& nome_console, float x, float y, float l, float a, bool grande,
              unsigned alfa = 255);

// Prompt L (D-590): a faixa do jogo escolhido na lista, de ponta a ponta: o miolo claro e translúcido (misturado de uma vez,
// linha a linha) e a borda, uma moldura guardada pronta por tamanho (quase toda transparente: só a borda é misturada).
class Faixa {
 public:
  // Em pontos; `esp` = a espessura da borda.
  void desenhar(Tela& t, float x, float y, float l, float a, float raio, uint32_t miolo, uint32_t borda, float esp);

 private:
  int w_ = 0, h_ = 0;
  uint32_t borda_ = 0;
  float raio_ = 0, esp_ = 0;
  std::vector<uint32_t> moldura_;
};

// A barra de dicas de baixo: cada uma é o botão (A, B, X, Y, L, R, ZR, +, −...) num botãozinho e o que ele faz. Posta da
// esquerda, dentro da margem segura, pela largura medida; o que não cabe numa linha vai para a de cima e, se nem em duas, a
// letra diminui. Devolve o alto da barra (pontos).
struct Dica {
  std::string botao, texto;
};
float dicas(Tela& t, const std::vector<Dica>& d, float y_fundo = Tela::kLogA - Tela::kMargemY);
// Só o botãozinho, com o alto dele em `x, y`; devolve a largura.
float botao(Tela& t, float x, float y, const std::string& nome, float alto);

}  // namespace rhemu::app::visual
