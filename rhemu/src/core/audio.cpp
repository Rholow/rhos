// RH-Emu — reamostrador sinc-Kaiser e controle de velocidade.
#include "rhemu/audio.hpp"

#include <algorithm>
#include <cmath>

namespace rhemu {

namespace {
constexpr double Pi = 3.14159265358979323846;
constexpr double BetaKaiser = 8.0;  // ~ -80 dB nas laterais

double bessel_i0(double x) {
  double soma = 1.0, termo = 1.0;
  for (int k = 1; k < 50; k++) {
    termo *= (x / (2.0 * k)) * (x / (2.0 * k));
    soma += termo;
    if (termo < soma * 1e-12) break;
  }
  return soma;
}
}  // namespace

Reamostrador::Reamostrador() { configurar(48000, 48000); }

void Reamostrador::montar_tabela() {
  constexpr int N = Coeficientes;
  tabela_.assign(static_cast<size_t>(Fases) * N, 0.0f);
  double i0b = bessel_i0(BetaKaiser);
  for (int f = 0; f < Fases; f++) {
    double frac = static_cast<double>(f) / Fases;
    double soma = 0;
    for (int k = 0; k < N; k++) {
      // Coeficiente k pega a amostra (base - N/2 + 1 + k); distância até a posição pedida:
      double x = (k - (N / 2 - 1)) - frac;
      double s = (std::fabs(x) < 1e-12) ? 1.0 : std::sin(Pi * x * 2 * corte_) / (Pi * x * 2 * corte_);
      double r = x / (N / 2.0);
      double w = (std::fabs(r) >= 1.0) ? 0.0 : bessel_i0(BetaKaiser * std::sqrt(1.0 - r * r)) / i0b;
      double v = s * w;
      tabela_[static_cast<size_t>(f) * N + k] = static_cast<float>(v);
      soma += v;
    }
    for (int k = 0; k < N; k++) tabela_[static_cast<size_t>(f) * N + k] /= static_cast<float>(soma);
  }
}

void Reamostrador::configurar(double taxa_entrada, double taxa_saida) {
  passo_base_ = taxa_entrada / taxa_saida;
  // Corta abaixo da menor das duas metades (com folga de 5% para a transição).
  corte_ = 0.5 * std::min(1.0, 1.0 / passo_base_) * 0.95;
  montar_tabela();
  passo_ = passo_base_;
  limpar();
}

void Reamostrador::velocidade(double nominal) {
  const double c = 0.5 * std::min(1.0, 1.0 / (passo_base_ * std::clamp(nominal, 1.0, 8.0))) * 0.95;
  if (c == corte_) return;
  corte_ = c;
  montar_tabela();
}

void Reamostrador::ajustar(double fator_velocidade, double ajuste_fino) {
  ajuste_fino = std::clamp(ajuste_fino, 0.995, 1.005);
  passo_ = passo_base_ * fator_velocidade * ajuste_fino;
}

void Reamostrador::limpar() {
  hist_.assign(static_cast<size_t>(Coeficientes - 1) * 2, 0.0f);
  pos_ = 0.0;
}

double Reamostrador::ajuste_pela_ocupacao(double ocupacao) {
  // Buffer mais cheio que a meta -> consome mais rápido (passo maior).
  return 1.0 + std::clamp((ocupacao - 0.5) * 0.01, -0.005, 0.005);
}

void Reamostrador::processar(const int16_t* entrada, size_t quadros, std::vector<int16_t>& saida) {
  constexpr int N = Coeficientes;
  for (size_t i = 0; i < quadros * 2; i++) hist_.push_back(entrada[i] / 32768.0f);
  size_t disponiveis = hist_.size() / 2;
  // pos_ é a posição (em amostras) relativa ao início do histórico + (N/2 - 1).
  while (true) {
    size_t base = static_cast<size_t>(pos_);
    if (base + N > disponiveis) break;
    double frac = pos_ - base;
    int fase = static_cast<int>(frac * Fases);
    if (fase >= Fases) fase = Fases - 1;
    const float* h = &tabela_[static_cast<size_t>(fase) * N];
    const float* x = &hist_[base * 2];
    float l = 0, r = 0;
    for (int k = 0; k < N; k++) {
      l += h[k] * x[2 * k];
      r += h[k] * x[2 * k + 1];
    }
    auto conv = [](float v) {
      v = std::clamp(v * 32768.0f, -32768.0f, 32767.0f);
      return static_cast<int16_t>(std::lrint(v));
    };
    saida.push_back(conv(l));
    saida.push_back(conv(r));
    pos_ += passo_;
  }
  // Descarta o que não será mais usado, guardando N-1 amostras antes da posição atual.
  size_t base = static_cast<size_t>(pos_);
  size_t descartar = std::min(base, disponiveis > static_cast<size_t>(N - 1) ? disponiveis - (N - 1) : 0);
  if (descartar > 0) {
    hist_.erase(hist_.begin(), hist_.begin() + static_cast<std::ptrdiff_t>(descartar * 2));
    pos_ -= static_cast<double>(descartar);
  }
}

int ControleVelocidade::rodadas() {
  if (maximo()) return Teto;
  acumulado_ += std::clamp(fator_, 1.0, static_cast<double>(Teto));
  int n = static_cast<int>(acumulado_);
  acumulado_ -= n;
  return std::clamp(n, 1, Teto);
}

bool ControleVelocidade::continuar(int feitas, double gasto_ms, double quadro_ms) const {
  if (feitas >= Teto) return false;
  if (feitas == 0) return true;
  double por_rodada = gasto_ms / feitas;
  return gasto_ms + por_rodada <= quadro_ms * 0.75;
}

}  // namespace rhemu
