// RH-Emu — reamostrador sinc-Kaiser e controle de velocidade.
#include "rhemu/audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rhemu {

namespace {
constexpr double Pi = 3.14159265358979323846;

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

namespace {
// O corte (-6 dB): a faixa de transição da janela é de ~1 / Coeficientes para cada lado (beta 10); com ele em 0,475 da
// menor das duas taxas, o que passaria da metade dela já sai a -100 dB.
constexpr double kCorte = 0.475;
// Quatro floats de uma vez: o compilador põe no NEON (Switch) ou no SSE (PC), sem intrínsecos.
typedef float V4 __attribute__((vector_size(16)));
inline V4 ler4(const float* p) {
  V4 v;
  std::memcpy(&v, p, sizeof v);
  return v;
}
}  // namespace

void Reamostrador::montar_tabela() {
  constexpr int N = Coeficientes;
  tabela_.assign(static_cast<size_t>(Fases + 1) * N, 0.0f);
  double i0b = bessel_i0(BetaKaiser);
  for (int f = 0; f <= Fases; f++) {
    double frac = static_cast<double>(f) / Fases;
    double soma = 0, v[N];
    for (int k = 0; k < N; k++) {
      // Coeficiente k pega a amostra (base - N/2 + 1 + k); distância até a posição pedida:
      double x = (k - (N / 2 - 1)) - frac;
      double s = (std::fabs(x) < 1e-12) ? 1.0 : std::sin(Pi * x * 2 * corte_) / (Pi * x * 2 * corte_);
      double r = x / (N / 2.0);
      double w = (std::fabs(r) >= 1.0) ? 0.0 : bessel_i0(BetaKaiser * std::sqrt(1.0 - r * r)) / i0b;
      soma += v[k] = s * w;
    }
    for (int k = 0; k < N; k++) tabela_[static_cast<size_t>(f) * N + k] = static_cast<float>(v[k] / soma);
  }
}

void Reamostrador::configurar(double taxa_entrada, double taxa_saida) {
  passo_base_ = taxa_entrada / taxa_saida;
  corte_ = kCorte * std::min(1.0, 1.0 / passo_base_);
  montar_tabela();
  passo_ = alvo_ = passo_base_;
  limpar();
}

void Reamostrador::velocidade(double nominal) {
  const double c = kCorte * std::min(1.0, 1.0 / (passo_base_ * std::clamp(nominal, 1.0, 8.0)));
  if (c == corte_) return;
  corte_ = c;
  montar_tabela();
}

void Reamostrador::ajustar(double fator, double ajuste_fino) {
  alvo_ = passo_base_ * fator * std::clamp(ajuste_fino, 0.995, 1.005);
  if (!comecou_) passo_ = alvo_;
}

void Reamostrador::limpar() {
  hist_.assign(static_cast<size_t>(Coeficientes - 1) * 2, 0.0f);
  pos_ = 0.0;
  comecou_ = false;
}

int16_t Reamostrador::em_16(float v) { return static_cast<int16_t>(std::lrint(std::clamp(v, -32768.0f, 32767.0f))); }

void Reamostrador::processar(const int16_t* entrada, size_t quadros, std::vector<int16_t>& saida) {
  std::vector<float> f;
  processar(entrada, quadros, f);
  saida.reserve(saida.size() + f.size());
  for (const float v : f) saida.push_back(em_16(v));
}

void Reamostrador::processar(const int16_t* entrada, size_t quadros, std::vector<float>& saida) {
  constexpr int N = Coeficientes;
  if (!quadros) return;
  comecou_ = true;
  for (size_t i = 0; i < quadros * 2; i++) hist_.push_back(entrada[i]);
  const size_t disponiveis = hist_.size() / 2;
  // O passo vai do de agora ao pedido em linha reta ao longo deste bloco: um degrau na taxa é um tremor no tom.
  const double saem = std::max(1.0, static_cast<double>(quadros) / ((passo_ + alvo_) / 2)), degrau = (alvo_ - passo_) / saem;
  // pos_ é a posição (em amostras) relativa ao início do histórico + (N/2 - 1).
  while (true) {
    const size_t base = static_cast<size_t>(pos_);
    if (base + N > disponiveis) break;
    const double fr = (pos_ - static_cast<double>(base)) * Fases;
    const int fase = std::min(static_cast<int>(fr), Fases - 1);
    const float t = static_cast<float>(fr - fase);
    const float* h = &tabela_[static_cast<size_t>(fase) * N];
    const float* x = &hist_[base * 2];
    V4 s0{}, s1{};
    for (int k = 0; k < N; k += 4) {
      const V4 a = ler4(h + k), c = a + (ler4(h + k + N) - a) * t;
      s0 += __builtin_shufflevector(c, c, 0, 0, 1, 1) * ler4(x + 2 * k);       // esquerda, direita, esquerda, direita
      s1 += __builtin_shufflevector(c, c, 2, 2, 3, 3) * ler4(x + 2 * k + 4);
    }
    const V4 s = s0 + s1;
    saida.push_back(s[0] + s[2]);
    saida.push_back(s[1] + s[3]);
    pos_ += passo_;
    passo_ += degrau;
    if ((degrau > 0 && passo_ > alvo_) || (degrau < 0 && passo_ < alvo_)) passo_ = alvo_;
  }
  passo_ = alvo_;
  // Descarta o que não será mais usado, guardando N-1 amostras antes da posição atual.
  size_t base = static_cast<size_t>(pos_);
  size_t descartar = std::min(base, disponiveis > static_cast<size_t>(N - 1) ? disponiveis - (N - 1) : 0);
  if (descartar > 0) {
    hist_.erase(hist_.begin(), hist_.begin() + static_cast<std::ptrdiff_t>(descartar * 2));
    pos_ -= static_cast<double>(descartar);
  }
}

void AjusteTaxa::recomecar() {
  f1_ = f2_ = rapido_ = 0;
  n_ = 0, bem_ = 0, lentos_ = 0, seguidos_ = 0, enchendo_ = 0;
  lento_ = atrasou_ = cheia_ = false;
  esticar_ = vel_ = 1;
}

void AjusteTaxa::quadro(double falta, double dt, double andou, bool pode_correr) {
  dt = std::clamp(dt, 0.0, 0.1);
  // A ocupação balança com a hora de cada quadro e de cada bloco: dois filtros de 0,5 s antes de mexer no tom. O ajuste
  // fecha a diferença em uns 10 s, e a integral aprende a tela que não é de 60 Hz exatos (a TV é de 59,94).
  constexpr double kFiltro = 0.5, kP = 2e-6, kI = 4.8e-8;
  // No começo (e depois de uma parada) a fila ainda está enchendo: isso não é atraso.
  if (falta > -600 || ++enchendo_ > 30) cheia_ = true;
  atrasou_ = cheia_ && (falta - std::min(f2_, 0.0) < -600 || falta < -1400);
  const double a = dt / (kFiltro + dt);
  f1_ += (falta - f1_) * a;
  f2_ += (f1_ - f2_) * a;
  if (!lento_) integral_ = std::clamp(integral_ + f2_ * dt * kI, -0.003, 0.003);
  fino_ = 1 + std::clamp(f2_ * kP + integral_, -kFino, kFino);

  // O jogo não acompanha a tela: o som passa a andar na velocidade que o jogo está conseguindo, mais grave e sem buracos.
  dts_[n_ % kJanela] = dt, andou_[n_ % kJanela] = andou, n_++;
  // A velocidade sai dos últimos 12 quadros, para reagir logo; com o jogo lento há tempo, de até 48, para o tom não tremer.
  double t = 0, s = 0;
  const int olhar = std::min({n_, 12 + lentos_, kJanela});
  for (int i = 1; i <= olhar; i++) t += dts_[(n_ - i) % kJanela], s += andou_[(n_ - i) % kJanela];
  vel_ = n_ >= 6 && t > 0 ? std::clamp(s / (t * 60), kMinimo, 1.0) : 1;
  rapido_ += (falta - rapido_) * (dt / (0.03 + dt));
  bem_ = vel_ > 0.985 && rapido_ > -300 ? bem_ + 1 : 0;
  seguidos_ = dt * 60 > andou * 1.03 ? seguidos_ + 1 : 0;   // um quadro lento sozinho a fila aguenta sem mexer no tom
  if (pode_correr || !cheia_) lento_ = false;   // quem recupera é o jogo, com quadros a mais: o tom fica
  else if (rapido_ < -1100 || (rapido_ < -250 && seguidos_ >= 4)) lento_ = true;
  else if (bem_ > 30) lento_ = false;
  // Perto da meta, a fila mal mexe no tom; longe dela (o jogo ficou mais lento, ou voltou ao normal), ela manda.
  const double longe = std::max(0.0, std::fabs(rapido_) - 700);
  lentos_ = lento_ && longe <= 0 ? std::min(lentos_ + 1, kJanela) : 0;
  const double fila = std::clamp(rapido_ * 3e-5 + std::copysign(longe * 1.5e-4, rapido_), -0.3, 0.3);
  const double alvo = lento_ ? std::clamp(vel_ * (1 + fila), kMinimo, 1.02) : 1;
  esticar_ += (alvo - esticar_) * (dt / ((lento_ && lentos_ < 24 ? 0.06 : 0.3) + dt));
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
