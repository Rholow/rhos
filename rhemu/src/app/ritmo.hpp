// RH-Emu — quantos quadros do console rodam em cada quadro da tela (Prompt S, D-538).
//
// A tela do Switch anda a 60 Hz. Um console de quase 60 (59,7 a 60,1) roda um quadro por quadro da tela, e o som acompanha a
// diferença sem ninguém ouvir. Um de 50 (os jogos europeus) roda 5 quadros a cada 6 da tela, na velocidade dele.
//
// ritmo=som (de fábrica): quando a tela passou sem um quadro do jogo (um tranco), o seguinte roda dois, se couberem: o jogo e
// a música não atrasam. ritmo=tela: sempre um por quadro da tela; num tranco, o jogo atrasa e o som se estica para esperar.
#pragma once
#include <algorithm>
#include <cmath>

namespace rhemu::app {

class Ritmo {
 public:
  static constexpr double kTela = 60.0;

  void pelo_som(bool sim) { som_ = sim; }
  bool pelo_som() const { return som_; }
  static bool diferente(double fps) { return fps > 1 && std::fabs(fps / kTela - 1) > 0.02; }
  // Quanto o som anda por causa de um quadro do console por quadro da tela (GBA: 60 / 59,73).
  static double base(double fps) { return fps > 1 && !diferente(fps) ? kTela / fps : 1; }

  // rodadas: da velocidade escolhida (1 = normal). atrasou: a fila de som perdeu um quadro. Pode devolver 0.
  int quadros(double fps, int rodadas, bool atrasou) {
    int n = rodadas;
    if (diferente(fps)) {
      resto_ += rodadas * fps / kTela;
      n = static_cast<int>(resto_);
      resto_ -= n;
    }
    if (atrasou && rodadas == 1 && pode()) n++, a_mais_++;
    return n;
  }
  // Dois quadros só se couberem num da tela, pelo que um costuma levar.
  bool pode() const { return som_ && custo_ > 0 && custo_ * 2 < 1000 / kTela * 0.9; }
  // Quanto um quadro do console levou. Um quadro lento sozinho não muda a conta.
  void custou(double ms) { custo_ = custo_ > 0 ? custo_ * 0.95 + std::min(ms, custo_ * 2) * 0.05 : ms; }
  // Quanto do jogo andou, em quadros da tela.
  static double andou(double fps, int n) { return diferente(fps) ? n * kTela / fps : n; }
  // O que falta rodar do acumulador, em segundos de som, em volta da média: num console de 50, a fila balança com ele, e isso
  // não é atraso.
  double divida(double fps) const { return diferente(fps) ? (resto_ - 0.5) / fps : 0; }
  unsigned a_mais() const { return a_mais_; }
  void recomecar() { resto_ = 0, custo_ = 0, a_mais_ = 0; }

 private:
  bool som_ = true;
  double resto_ = 0, custo_ = 0;
  unsigned a_mais_ = 0;
};

// O pulo de quadros automático (Prompt O, D-476): o jogo está atrasado? A conta é em ms, pelo que cada quadro da tela demorou a mais,
// menos a folga dos que couberam.
class Atraso {
 public:
  static constexpr double kQuadro = 1000 / Ritmo::kTela, kPula = kQuadro / 2, kMax = kQuadro * 3;
  // dt: quanto tempo passou desde o quadro da tela anterior; nucleo: quanto disso foi o console; as duas em ms.
  void quadro(double dt, double nucleo) {
    if (dt > 250) return recomecar();   // parou (barra, disco, tranco do sistema): não é o jogo que é pesado
    ms_ = std::clamp(ms_ + std::max(dt - kQuadro, 0.0) - std::max(kQuadro - std::max(dt - kQuadro, 0.0) - nucleo, 0.0), 0.0, kMax);
    if (nucleo > kQuadro) ms_ = std::max(ms_, kPula + 0.1);   // este já passou do tempo
  }
  bool atrasado() const { return ms_ > kPula; }
  void recomecar() { ms_ = 0; }

 private:
  double ms_ = 0;
};

}  // namespace rhemu::app
