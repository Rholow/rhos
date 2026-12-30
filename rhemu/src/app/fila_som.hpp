// RH-Emu — a fila de som entre o jogo e o aparelho (D-179, refeita no Prompt S, D-536).
//
// O jogo põe o som de um quadro inteiro de cada vez, na hora em que o quadro acaba; o aparelho toca sem parar. Uma thread do
// som, acordada a cada 5 ms (no Switch, src/switch/som_audren.hpp), tira daqui blocos pequenos e mantém o serviço de som
// cheio, sem depender de quando o quadro do jogo termina.
//
//  - Começo, e volta de um silêncio: só toca quando há som para ~23 ms, e sobe do zero.
//  - O jogo atrasou e a fila secou: o que resta desce até zero em 5 ms, e a volta sobe do zero. Conta como falta. A decisão
//    só é tomada quando o serviço está mesmo no fim (5 ms): até lá, vai o que houver e se espera o som do quadro atrasado.
//  - Fila cheia (o som adiantou mais de 171 ms): sai o excesso, com uma emenda de 256 amostras. Conta como emenda.
//
// Portátil e sem a libnx. entrar() vem da thread do jogo e tirar() da thread do som.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace rhemu::app {

class FilaSom {
 public:
  static constexpr int kCheia = 6144;      // amostras (por canal) com a ocupação em 1: 128 ms a 48 kHz
  static constexpr int kMeta = kCheia / 2;  // o que o app tenta manter: 64 ms, contando o que está no serviço
  static constexpr int kMaxima = 8192;     // passou disto, sai o excesso (171 ms)
  static constexpr int kComecar = 1100;    // o que junta antes de começar a tocar: com os 40 ms do serviço, dá a meta
  static constexpr int kPasso = 240;       // o que o serviço toca entre duas voltas da thread do som: 5 ms
  static constexpr int kPouco = 64;        // menos do que isto não vale um bloco
  static constexpr int kRampa = 256;       // a descida, a subida e a emenda: 5,3 ms

  struct Medida {
    double min = 1, max = 0;               // ocupação desde a última leitura
    unsigned faltas = 0, emendas = 0;      // desde a abertura
  };

  // Som novo do jogo (n amostras estéreo).
  void entrar(const int16_t* a, size_t n) {
    std::lock_guard<std::mutex> l(mu_);
    fila_.insert(fila_.end(), a, a + n * 2);
    if (tem() + no_servico_ > kMaxima) cortar();
    anotar();
  }

  // Até b amostras para o aparelho; no_servico = quantas ele ainda tem para tocar. Devolve quantas pôs em saida; 0 = ainda dá
  // para esperar o som do quadro que está atrasado: pergunte de novo na próxima volta.
  int tirar(int16_t* saida, int b, int no_servico) {
    std::lock_guard<std::mutex> l(mu_);
    no_servico_ = no_servico;
    int t = tem();
    if (parada_) {
      if (t < kComecar) {
        std::fill(saida, saida + b * 2, int16_t(0));
        no_servico_ += b;
        return b;
      }
      parada_ = false, subir_ = kRampa;
    }
    if (t < b && no_servico > b) return 0;
    if (t >= kPouco) {   // um bloco inteiro ou, no aperto, o que houver
      b = std::min(b, t);
      std::copy(fila_.begin(), fila_.begin() + b * 2, saida);
      fila_.erase(fila_.begin(), fila_.begin() + b * 2);
      for (int i = 0; i < b && subir_ > 0; i++, subir_--)
        for (int k = 0; k < 2; k++) saida[i * 2 + k] = escalar(saida[i * 2 + k], kRampa - subir_, kRampa);
    } else {
      if (no_servico > kPasso) return 0;
      descer(saida, b, t);
    }
    for (int i = 0; i < b; i++) calado_ = saida[i * 2] || saida[i * 2 + 1] ? 0 : calado_ + 1;
    ultimo_[0] = saida[b * 2 - 2], ultimo_[1] = saida[b * 2 - 1];
    no_servico_ += b;
    anotar();
    return b;
  }

  // Quanto o serviço ainda tem para tocar, visto agora.
  void no_servico(int n) {
    std::lock_guard<std::mutex> l(mu_);
    no_servico_ = n;
    anotar();
  }

  // O serviço secou antes de alguém repor (a thread do som não rodou a tempo).
  void secou() {
    std::lock_guard<std::mutex> l(mu_);
    if (!parada_) m_.faltas++;
  }

  // 0 a 1: o que está aqui mais o que está no serviço.
  double ocupacao() const {
    std::lock_guard<std::mutex> l(mu_);
    return ocupacao_();
  }
  Medida medida(bool zerar = false) {
    std::lock_guard<std::mutex> l(mu_);
    const Medida m = m_;
    if (zerar) m_.min = m_.max = ocupacao_();
    return m;
  }
  unsigned faltas() const {
    std::lock_guard<std::mutex> l(mu_);
    return m_.faltas;
  }
  int na_fila() const {
    std::lock_guard<std::mutex> l(mu_);
    return tem();
  }

 private:
  mutable std::mutex mu_;
  std::vector<int16_t> fila_;
  int no_servico_ = 0, subir_ = 0;
  int calado_ = 1 << 20;       // amostras seguidas de zero no fim do que já saiu
  int16_t ultimo_[2] = {};
  bool parada_ = true;         // em silêncio, juntando som para começar
  Medida m_;

  int tem() const { return static_cast<int>(fila_.size() / 2); }
  double ocupacao_() const { return std::min(1.0, static_cast<double>(tem() + no_servico_) / kCheia); }
  void anotar() {
    const double o = ocupacao_();
    m_.min = std::min(m_.min, o), m_.max = std::max(m_.max, o);
  }
  static int16_t escalar(int v, int num, int den) { return static_cast<int16_t>(v * num / den); }

  void descer(int16_t* saida, int b, int t) {
    // t < kPouco. Se o que já tocou e o que resta são silêncio, ninguém ouve a falta.
    bool som = calado_ < 64;
    for (int i = 0; i < t * 2; i++) som |= fila_[static_cast<size_t>(i)] != 0;
    const int rampa = std::min(kRampa, b), de = std::min(t, b - rampa);
    int16_t v[2] = {ultimo_[0], ultimo_[1]};
    for (int i = 0; i < b; i++)
      for (int k = 0; k < 2; k++) {
        if (i < t) v[k] = fila_[static_cast<size_t>(i * 2 + k)];
        saida[i * 2 + k] = i < de ? v[k] : escalar(v[k], std::max(0, rampa - 1 - (i - de)), rampa);
      }
    fila_.clear();
    if (som) m_.faltas++;
    parada_ = true, subir_ = 0;
  }

  // Volta à meta. O começo do que fica se mistura com o que viria agora (que some aos poucos): a onda não pula.
  void cortar() {
    const int manter = std::max(kRampa, kMeta - no_servico_), c = tem() - manter;
    if (c <= 0) return;
    const int f = std::min(kRampa, c);
    for (int i = 0; i < f; i++)
      for (int k = 0; k < 2; k++) {
        const int velho = fila_[static_cast<size_t>(i * 2 + k)];
        int16_t& novo = fila_[static_cast<size_t>((c + i) * 2 + k)];
        novo = static_cast<int16_t>((velho * (f - i) + novo * i) / f);
      }
    fila_.erase(fila_.begin(), fila_.begin() + static_cast<std::ptrdiff_t>(c) * 2);
    m_.emendas++;
  }
};

}  // namespace rhemu::app
