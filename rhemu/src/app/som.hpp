// RH-Emu — o som do app (S7, D-109): do núcleo para a fila da plataforma, pelo reamostrador, sem estalo.
//
// Um estalo é a onda pulando de um valor para outro. Por isso toda parada desce até zero em 10 ms e toda volta sobe do
// zero em 10 ms: ao abrir a barra lateral, ao fechá-la, ao carregar um estado, ao voltar no tempo e ao mudar para o
// Máximo (que é mudo). Com o jogo parado, a fila continua recebendo silêncio: ela nunca esvazia.
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

#include "app.hpp"
#include "rhemu/audio.hpp"

namespace rhemu::app {

class SaidaApp final : public Saida {
 public:
  static constexpr int kRampa = 480;  // 10 ms a 48 kHz

  explicit SaidaApp(Plataforma& p) : p_(p) {}
  void configurar(double taxa) {
    ream_.configurar(taxa, 48000.0);
    ream_.limpar();
    ganho_ = 0, alvo_ = 1;
    fator_ = 1;
  }
  void video(const Quadro& q) override {
    if (q.pixels && !pular_video) p_.video_jogo(q);
  }
  void audio(const int16_t* a, size_t n) override {
    ream_.ajustar(fator_, Reamostrador::ajuste_pela_ocupacao(p_.ocupacao_audio()));
    saida_.clear();
    ream_.processar(a, n, saida_);
    for (size_t i = 0; i + 1 < saida_.size(); i += 2) {
      saida_[i] = passar(saida_[i], 0);
      saida_[i + 1] = passar(saida_[i + 1], 1);
      andar();
    }
    if (!saida_.empty()) p_.audio(saida_.data(), saida_.size() / 2);
  }
  // Som mais agudo na velocidade que o jogo está conseguindo de verdade (a média dos últimos quadros).
  void velocidade(double conseguida, double pedida) {
    fator_ = std::clamp(conseguida, 1.0, 8.0);
    ream_.velocidade(pedida);
  }
  void mudo(bool m) { alvo_ = m ? 0.0f : 1.0f; }

  // O jogo parou: o último valor desce até zero, e a partir daí é silêncio.
  void parar() {
    saida_.assign(kRampa * 2, 0);
    for (int i = 0; i < kRampa; i++)
      for (int k = 0; k < 2; k++) saida_[static_cast<size_t>(i * 2 + k)] = static_cast<int16_t>(ultimo_[k] * (kRampa - 1 - i) / kRampa);
    ultimo_[0] = ultimo_[1] = 0;
    p_.audio(saida_.data(), kRampa);
    recomecar();
  }
  // Um quadro da tela com o jogo parado: silêncio, só o que mantém a fila pela metade.
  void silencio() {
    const double o = p_.ocupacao_audio();
    if (o > 0.7) return;
    saida_.assign(static_cast<size_t>(o < 0.4 ? 1024 : 800) * 2, 0);
    p_.audio(saida_.data(), saida_.size() / 2);
  }
  // O que vem agora não continua o que estava tocando (estado carregado): some com o antigo e sobe do zero.
  void recomecar() {
    ream_.limpar();
    ganho_ = 0;
  }
  bool pular_video = false;

 private:
  int16_t passar(int16_t v, int canal) {
    const float s = static_cast<float>(v) * ganho_;
    return static_cast<int16_t>(ultimo_[canal] = static_cast<int>(s));
  }
  void andar() {
    constexpr float d = 1.0f / kRampa;
    if (ganho_ < alvo_) ganho_ = std::min(alvo_, ganho_ + d);
    else if (ganho_ > alvo_) ganho_ = std::max(alvo_, ganho_ - d);
  }
  Plataforma& p_;
  Reamostrador ream_;
  std::vector<int16_t> saida_;
  double fator_ = 1;
  float ganho_ = 0, alvo_ = 1;
  int ultimo_[2] = {};
};

}  // namespace rhemu::app
