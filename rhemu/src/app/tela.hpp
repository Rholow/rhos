// RH-Emu — tela de texto do app (menus, avisos e o contador de FPS).
//
// Uma imagem ARGB de 32 bits na memória (0xAARRGGBB; alfa 0 = transparente). O vídeo de cada plataforma só sobe a imagem
// pronta. É portátil e testada no PC.
//
// Dois jeitos (Prompt V, D-455 e D-456):
//   * o de sempre (Tela(l, a)): um ponto da conta é um pixel e o texto sai na fonte 8×8 de domínio público
//     (third_party/font8x8), com acentos. É o que o núcleo do PSP usa nas mensagens do sistema dele, dentro do quadro do
//     jogo: não muda (os hashes dos jogos ficam iguais).
//   * o do app (tamanho_app): a imagem tem o tamanho da tela de verdade (1280×720 no portátil, 1920×1080 na TV) e as contas
//     continuam em 640×360 pontos (um ponto = 2 pixels no portátil, 3 na TV). O texto sai na fonte lisa (fonte.hpp),
//     desenhada no tamanho de pixel da tela, nada ampliado; sem a fonte, na 8×8 ampliada (a reserva). Todo texto é posto
//     pela largura medida, dentro da margem segura: o que não cabe diminui um pouco e, se ainda não couber, quebra a linha.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rhemu::app {

class Fonte;

class Tela {
 public:
  Tela(unsigned largura, unsigned altura);

  // Prompt V: a imagem no tamanho da tela (pixels), com as contas em 640×360 pontos. `fonte` nula ou fechada = a 8×8 de
  // reserva. `letra` multiplica todo texto (1 normal, 1,15 grande: tamanho_letra no rhemu.ini).
  void tamanho_app(unsigned px_l, unsigned px_a, Fonte* fonte, float letra = 1.0f);
  // Uma imagem de fora da tela (um quadro guardado para copiar depois), com o mesmo ponto e a mesma letra de outra.
  void tamanho_livre(unsigned px_l, unsigned px_a, float k, Fonte* fonte, float letra);
  Fonte* fonte() const { return fonte_; }
  float letra() const { return letra_; }
  static constexpr int kLogL = 640, kLogA = 360;
  // A margem segura, em pontos: nenhum texto passa dela (D-457).
  static constexpr int kMargemX = 8, kMargemY = 5;

  unsigned largura() const { return largura_; }   // pixels
  unsigned altura() const { return altura_; }
  const uint32_t* pixels() const { return px_.data(); }
  bool modo_app() const { return app_; }
  bool fonte_lisa() const;
  float k() const { return k_; }                  // pixels por ponto
  int px(float pontos) const;                     // pontos -> pixels (arredondado)

  void limpar(uint32_t argb);
  void retangulo(int x, int y, int l, int a, uint32_t argb);
  // Desenha texto UTF-8 (com "\n" quebrando linha); devolve a largura, em pontos, da linha mais larga.
  int texto(int x, int y, const std::string& utf8, uint32_t argb, int escala = 1);
  // Texto com sombra (legível por cima do jogo).
  int texto_sombra(int x, int y, const std::string& utf8, uint32_t argb, int escala = 1);
  // A largura na fonte 8×8, sem ampliar (o núcleo do PSP usa).
  static int largura_texto(const std::string& utf8, int escala = 1);

  // ---- Prompt V: só no modo do app (no outro, valem como a 8×8) ----
  struct Letra {
    float tam = 11;            // altura da linha, em pontos (antes de `letra`)
    bool forte = false;        // a SemiBold
    float largura_max = 0;     // 0 = até a margem segura da direita
    int alinhar = 0;           // 0 esquerda (x é o começo), 1 centro (x é o meio), 2 direita (x é o fim)
    bool sombra = false;
    float encolher = 0.72f;    // até onde a letra diminui antes de quebrar a linha
    int linhas_max = 4;        // quebrando, no máximo isto (as outras saem, com "…", só se nem a letra menor couber)
  };
  // Escreve com `y` no alto da linha; devolve a altura usada, em pontos (várias linhas se quebrou).
  float escrever(float x, float y, const std::string& utf8, uint32_t argb, const Letra& l);
  float medir(const std::string& utf8, float tam = 11, bool forte = false);   // largura em pontos (a linha mais larga)
  int medir_t(const std::string& utf8, int escala = 1);                       // como largura_texto, na fonte desta tela
  float altura_linha(float tam) const;                                         // com `letra`
  // Quebra pela largura medida (pontos).
  std::vector<std::string> quebrar_l(const std::string& utf8, float largura, float tam = 11, bool forte = false);

  // Desenho por cima do que já há (mistura pelo alfa da cor), em pontos.
  void misturar(float x, float y, float l, float a, uint32_t argb);
  void arredondado(float x, float y, float l, float a, float raio, uint32_t argb);
  void gradiente(float y0, float y1, uint32_t c0, uint32_t c1);   // a largura toda, de cima (c0) para baixo (c1), sem misturar
  // Uma imagem já no tamanho de pixel certo (xp, yp em pixels). `alfa` = mistura pelo alfa de cada ponto.
  void imagem(int xp, int yp, const uint32_t* img, int l, int a, bool alfa, unsigned mult = 255);   // mult: um alfa a mais (0..255)
  // Prompt L (D-592): uma imagem opaca do tamanho da tela inteira por cima do que há, com `alfa` de 0 a 255 (255 = copiar):
  // o esmaecer de um fundo para o outro. Em NEON no Switch, com a mesma conta, byte a byte, do laço comum.
  void cobrir(const uint32_t* img, unsigned alfa);
  // Uma linha de pixels, para quem desenha ponto a ponto (o fundo animado); marca a linha como mudada.
  uint32_t* linha_px(int yp, int x0p, int x1p);
  // Enche n pixels com a cor, 16 por volta (Prompt V, D-457: a tela de 1080p inteira, todo quadro).
  static void encher(uint32_t* p, size_t n, uint32_t c);

  // As linhas de pixels que mudaram desde zerar_faixa() (y1 = y0 = nenhuma): o vídeo sobe só elas (D-456).
  int faixa_y0() const { return faixa0_; }
  int faixa_y1() const { return faixa1_; }
  void zerar_faixa() { faixa0_ = faixa1_ = 0; }
  // Um quadro novo sem limpar (o fundo da lista cobre a tela inteira): o diário recomeça, como no limpar().
  void novo_quadro() { if (diario) diario->clear(); }

  // Testes: cada texto escrito desde o último limpar(), com a cor e a caixa (pontos; nulo = não anota, o normal).
  struct Escrito {
    int x, y;
    uint32_t argb;
    std::string texto;
    float l = 0, a = 0;          // a caixa em pontos (Prompt V): de (x, y) a (x + l, y + a)
    float xf = 0, yf = 0;        // o canto, sem arredondar
    float tam = 0;               // a letra usada (menor que a pedida = encolheu)
    int linhas = 1;
  };
  std::vector<Escrito>* diario = nullptr;

  // Quebra o texto em linhas de no máximo "colunas" caracteres (por palavra).
  static std::vector<std::string> quebrar(const std::string& utf8, size_t colunas);

 private:
  unsigned largura_, altura_;
  std::vector<uint32_t> px_;
  bool app_ = false;
  float k_ = 1, letra_ = 1;
  Fonte* fonte_ = nullptr;
  // O que foi desenhado desde o último limpar (para limpar só ali, com a mesma cor) e as linhas mudadas.
  int s0x_ = 0, s0y_ = 0, s1x_ = 0, s1y_ = 0;
  uint32_t limpa_ = 0;
  bool limpa_valida_ = false;
  int faixa0_ = 0, faixa1_ = 0;
  void ponto(int x, int y, uint32_t argb);
  void marcar(int x0, int y0, int x1, int y1);
  float linha_px_(const std::u32string& u, int px, bool forte);
  void desenhar_linha(float x, float y, const std::u32string& u, uint32_t argb, int px, bool forte);
  int texto_8x8(int x, int y, const std::string& utf8, uint32_t argb, int escala);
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
