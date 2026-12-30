// RH-Emu — o som do app (S7, D-109): do núcleo para a fila da plataforma, pelo reamostrador, sem estalo.
//
// Um estalo é a onda pulando de um valor para outro. Por isso toda parada desce até zero em 10 ms e toda volta sobe do
// zero em 10 ms: ao abrir a barra lateral, ao fechá-la, ao carregar um estado, ao voltar no tempo e ao mudar para o
// Máximo (que é mudo). Com o jogo parado, a fila continua recebendo silêncio: ela nunca esvazia.
//
// O ajuste da taxa é feito uma vez por quadro da tela (quadro()), pela média da fila, e chega ao tom aos poucos (Prompt S,
// D-537). O volume e o corte para 16 bits são feitos uma vez só, no fim.
#pragma once
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "app.hpp"
#include "fila_som.hpp"
#include "rhemu/audio.hpp"

namespace rhemu::app {

class SaidaApp final : public Saida {
 public:
  static constexpr int kRampa = 480;  // 10 ms a 48 kHz

  explicit SaidaApp(Plataforma& p) : p_(p) {}
  // taxa: a do som do núcleo; base: quanto o jogo anda na tela em relação ao console (Ritmo::base).
  void configurar(double taxa, double base = 1) {
    ream_.configurar(taxa, 48000.0);
    ream_.limpar();
    ganho_ = 0, alvo_ = 1;
    calar();
    fator_ = 1, base_ = base;
    ajuste_.recomecar();
    ajuste_min_ = ajuste_max_ = 1;
  }
  // Antes de rodar o jogo, uma vez por quadro da tela. dt: segundos desde o anterior; andou: quanto do jogo rodou no
  // anterior, em quadros da tela (Ritmo::andou); divida: segundos de som que o Ritmo ainda deve (Ritmo::divida); pode_correr:
  // Ritmo::pode. true = a fila perdeu um quadro (Ritmo::quadros).
  bool quadro(double dt, double andou, double divida = 0, bool pode_correr = false) {
    ajuste_.quadro((p_.ocupacao_audio() - 0.5) * FilaSom::kCheia + divida * 48000, dt, andou, pode_correr);
    const double f = base_ * ajuste_.esticar();
    ream_.ajustar(fator_ * f, ajuste_.fino());
    ajuste_min_ = std::min(ajuste_min_, f * ajuste_.fino()), ajuste_max_ = std::max(ajuste_max_, f * ajuste_.fino());
    return ajuste_.atrasou();
  }
  void base(double b) { base_ = b; }
  // O menor e o maior ajuste da taxa desde a última leitura, para o log.
  std::pair<double, double> ajuste_usado() {
    const std::pair<double, double> r{ajuste_min_, ajuste_max_};
    ajuste_min_ = ajuste_max_ = base_ * ajuste_.esticar() * ajuste_.fino();
    return r;
  }
  const AjusteTaxa& ajuste() const { return ajuste_; }
  const Reamostrador& reamostrador() const { return ream_; }
  void video(const Quadro& q) override {
    if (q.pixels && !pular_video) p_.video_jogo(q);
  }
  void audio(const int16_t* a, size_t n) override {
    flut_.clear();
    ream_.processar(a, n, flut_);
    saida_.clear();
    for (size_t i = 0; i + 1 < flut_.size(); i += 2) {
      for (size_t k = 0; k < 2; k++) saida_.push_back(ultimo_[k] = Reamostrador::em_16(flut_[i + k] * ganho_));
      andar();
    }
    if (!saida_.empty()) mandar();
  }
  // Som mais agudo na velocidade que o jogo está conseguindo de verdade (a média dos últimos quadros).
  void velocidade(double conseguida, double pedida) {
    fator_ = std::clamp(conseguida, 1.0, 8.0);
    ream_.velocidade(pedida);
    ream_.ajustar(fator_ * base_ * ajuste_.esticar(), ajuste_.fino());
  }
  void mudo(bool m) { alvo_ = m ? 0.0f : 1.0f; }

  // O jogo parou: o último valor desce até zero, e a partir daí é silêncio.
  void parar() {
    // Mais um bloco de zeros atrás da descida: a fila pode secar em seguida, e já é silêncio.
    saida_.assign((kRampa + 560) * 2, 0);
    for (int i = 0; i < kRampa; i++)
      for (int k = 0; k < 2; k++) saida_[static_cast<size_t>(i * 2 + k)] = static_cast<int16_t>(ultimo_[k] * (kRampa - 1 - i) / kRampa);
    ultimo_[0] = ultimo_[1] = 0;
    mandar();
    recomecar();
  }
  // Um quadro da tela com o jogo parado: silêncio, só o que mantém a fila pela metade.
  void silencio() {
    const double falta = 0.5 + 800.0 / FilaSom::kCheia - p_.ocupacao_audio();
    if (falta <= 0) return;
    saida_.assign(static_cast<size_t>(falta * FilaSom::kCheia) * 2, 0);
    if (!saida_.empty()) mandar();
  }
  // O que vem agora não continua o que estava tocando (estado carregado): desce até zero, some com o antigo e sobe do zero.
  void recomecar() {
    if (ultimo_[0] || ultimo_[1]) return parar();
    ream_.limpar();
    ajuste_.recomecar();
    ganho_ = 0;
    calar();
  }
  bool pular_video = false;
  std::vector<int16_t>* copia = nullptr;   // "Teste de som": tudo o que foi mandado à plataforma

 private:
  void mandar() {
    p_.audio(saida_.data(), saida_.size() / 2);
    if (copia) copia->insert(copia->end(), saida_.begin(), saida_.end());
  }
  // O filtro do reamostrador leva um pouco para encher; o começo cru do som novo passaria com o ganho já subindo.
  void calar() { calar_ = static_cast<int>(Reamostrador::Coeficientes / ream_.passo()); }
  void andar() {
    if (calar_ > 0) {
      calar_--;
      return;
    }
    constexpr float d = 1.0f / kRampa;
    if (ganho_ < alvo_) ganho_ = std::min(alvo_, ganho_ + d);
    else if (ganho_ > alvo_) ganho_ = std::max(alvo_, ganho_ - d);
  }
  Plataforma& p_;
  Reamostrador ream_;
  AjusteTaxa ajuste_;
  std::vector<float> flut_;
  std::vector<int16_t> saida_;
  double fator_ = 1, base_ = 1, ajuste_min_ = 1, ajuste_max_ = 1;
  float ganho_ = 0, alvo_ = 1;
  int16_t ultimo_[2] = {};
  int calar_ = 0;
};

}  // namespace rhemu::app
