// RH-Emu — a fila de som da plataforma (Prompt 9B, D-179): o que sobra de um quadro para o outro, em buffers de tamanho
// fixo, sem estalo quando a fila enche e sem estalo quando o jogo atrasa.
//
//  - Fila cheia (o som adiantou): sai só o excesso do pendente, e a emenda entre o que fica e o que já foi para a fila é
//    feita em 64 amostras (o fim do antigo vai sumindo enquanto o novo aparece). Antes saía todo o pendente de uma vez.
//  - Fila quase vazia sem som novo (o jogo atrasou): o que tem vai num buffer que termina descendo até zero, e o som
//    novo, quando chegar, sobe do zero. É um silêncio curto, sem o clique de a onda parar no meio.
//  - O ajuste de taxa de ±0,5% (Reamostrador::ajuste_pela_ocupacao) continua; a ocupação conta também o pendente.
//
// Portátil e sem a libnx: o Switch (src/switch/main.cpp) passa as funções da fila do audren; os testes, uma fila falsa.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rhemu::app {

class FilaSom {
 public:
  static constexpr int kEmenda = 64;  // amostras (por canal) da emenda e das rampas: 1,3 ms a 48 kHz

  // b: amostras por buffer (por canal); n: buffers na fila do sistema.
  FilaSom(int b, int n) : b_(b), n_(n) {}

  // Som novo do núcleo (n amostras estéreo). Depois de um silêncio, as primeiras sobem do zero.
  void entrar(const int16_t* a, size_t n) {
    const size_t ini = pendente_.size();
    pendente_.insert(pendente_.end(), a, a + n * 2);
    if (subir_ && n) {
      const size_t m = std::min<size_t>(n, kEmenda);
      for (size_t i = 0; i < m; i++)
        for (int k = 0; k < 2; k++) {
          int16_t& v = pendente_[ini + i * 2 + k];
          v = static_cast<int16_t>(v * static_cast<int>(i) / static_cast<int>(m));
        }
      subir_ = false;
    }
  }

  // Manda para a fila o que couber. livre(): o índice de um buffer livre ou -1; mandar(i, dados): põe b amostras
  // estéreo no buffer i; na_fila(): quantos buffers estão tocando ou esperando.
  template <class Livre, class Mandar, class NaFila>
  void descarregar(Livre livre, Mandar mandar, NaFila na_fila) {
    size_t usado = 0;
    const size_t bloco = static_cast<size_t>(b_) * 2;
    bool cheia = false;
    while (pendente_.size() - usado >= bloco) {
      const int i = livre();
      if (i < 0) {
        cheia = true;
        break;
      }
      mandar(i, &pendente_[usado]);
      tinha_som_ = true;
      guardar_ultimo(&pendente_[usado + bloco - 2]);
      usado += bloco;
    }
    pendente_.erase(pendente_.begin(), pendente_.begin() + static_cast<std::ptrdiff_t>(usado));
    // Fila cheia e mais de 2 buffers esperando: fica 1 buffer, emendado no que já está na fila.
    if (cheia && pendente_.size() > bloco * 2) cortar_excesso(static_cast<size_t>(b_));
    // Quase sem som na fila e nada completo para mandar: desce até zero (uma vez; o próximo som sobe do zero).
    if (!silencio_ && na_fila() <= 1 && pendente_.size() < bloco) {
      const int i = livre();
      if (i >= 0) {
        buf_.assign(bloco, 0);
        const size_t tem = pendente_.size() / 2;
        std::copy(pendente_.begin(), pendente_.begin() + static_cast<std::ptrdiff_t>(tem * 2), buf_.begin());
        if (tem) guardar_ultimo(&pendente_[tem * 2 - 2]);
        const size_t resto = static_cast<size_t>(b_) - tem, rampa = std::min<size_t>(resto, kEmenda * 4);
        for (size_t j = 0; j < rampa; j++)
          for (int k = 0; k < 2; k++)
            buf_[(tem + j) * 2 + k] = static_cast<int16_t>(ultimo_[k] * static_cast<int>(rampa - 1 - j) / static_cast<int>(rampa));
        mandar(i, buf_.data());
        if (tem || tinha_som_) silencios_++;
        tinha_som_ = false;
        ultimo_[0] = ultimo_[1] = 0;
        pendente_.clear();
        silencio_ = subir_ = true;
      }
    } else if (silencio_ && na_fila() >= 2) {
      silencio_ = false;  // a fila voltou a ter som
    }
  }

  // 0 a 1: a fila do sistema mais o pendente, em buffers.
  double ocupacao(int na_fila) const {
    return std::min(1.0, (na_fila + static_cast<double>(pendente_.size()) / (2.0 * b_)) / n_);
  }
  unsigned silencios() const { return silencios_; }
  bool em_silencio() const { return silencio_; }
  unsigned long long descartadas() const { return descartadas_; }
  size_t pendente() const { return pendente_.size() / 2; }

 private:
  int b_, n_;
  std::vector<int16_t> pendente_, buf_;
  int ultimo_[2] = {0, 0};
  bool silencio_ = true, subir_ = false;  // começa como silêncio: a fila vazia do início não conta
  bool tinha_som_ = false;  // um buffer do jogo entrou depois do último silêncio
  unsigned silencios_ = 0;
  unsigned long long descartadas_ = 0;

  void guardar_ultimo(const int16_t* v) { ultimo_[0] = v[0], ultimo_[1] = v[1]; }

  // Fica com as "manter" amostras mais novas. As kEmenda primeiras viram a mistura do que vinha logo depois do que já
  // foi para a fila (o começo do pendente, sumindo) com o começo do que fica (aparecendo): a onda não pula.
  void cortar_excesso(size_t manter) {
    const size_t total = pendente_.size() / 2;
    if (total <= manter) return;
    const size_t c = total - manter;
    const size_t f = std::min<size_t>({static_cast<size_t>(kEmenda), c, manter});
    for (size_t i = 0; i < f; i++)
      for (int k = 0; k < 2; k++) {
        const int velho = pendente_[i * 2 + k], novo = pendente_[(c + i) * 2 + k];
        pendente_[(c + i) * 2 + k] =
            static_cast<int16_t>((velho * static_cast<int>(f - i) + novo * static_cast<int>(i)) / static_cast<int>(f));
      }
    pendente_.erase(pendente_.begin(), pendente_.begin() + static_cast<std::ptrdiff_t>(c * 2));
    descartadas_ += c;
  }
};

}  // namespace rhemu::app
