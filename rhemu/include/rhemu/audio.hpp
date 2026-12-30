// RH-Emu — som: reamostragem própria e controle de velocidade (recursos.md #9 e #23).
//
// Reamostrador: sinc com janela de Kaiser, 32 coeficientes × 512 fases, saída estéreo de 16 bits
// (48 kHz no Switch e no PC), com ajuste fino da taxa (±0,5%) pela ocupação do buffer de som —
// é o que deixa o ritmo ficar pela tela sem o som estalar.
//
// Velocidade: 1× · 1,5× · 2× · 3× · Máximo. Em velocidades acima de 1× o núcleo roda várias vezes
// por quadro da tela (até 8), dentro de um orçamento de 3/4 do quadro; o som vai mais agudo (o
// reamostrador recebe o fator) e fica mudo no Máximo.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace rhemu {

class Reamostrador {
 public:
  static constexpr int Coeficientes = 32;
  static constexpr int Fases = 512;
  static constexpr double BetaKaiser = 8.0;  // ~ -80 dB nas laterais

  Reamostrador();
  void configurar(double taxa_entrada, double taxa_saida);
  // Fator extra da taxa de entrada: 1.0 normal; 1.003 consome 0,3% mais rápido (buffer cheio);
  // 2.0 = som em velocidade 2×. O ajuste fino é limitado a ±0,5% em volta do fator de velocidade.
  void ajustar(double fator_velocidade, double ajuste_fino);
  // Velocidade escolhida (2 = 2×): refaz o filtro para o som mais agudo não dobrar (aliasing). Leva alguns milissegundos:
  // só na troca, com o menu aberto.
  void velocidade(double nominal);
  // Acrescenta "quadros" pares estéreo de entrada e escreve a saída no fim de "saida".
  void processar(const int16_t* entrada, size_t quadros, std::vector<int16_t>& saida);
  void limpar();
  double corte() const { return corte_; }   // em ciclos por amostra de entrada

  // Ajuste fino pela ocupação (0..1) do buffer de som: meta 0,5; devolve 1 ± até 0,005.
  static double ajuste_pela_ocupacao(double ocupacao);

 private:
  std::vector<float> tabela_;  // [fase][coeficiente]
  std::vector<float> hist_;    // histórico estéreo intercalado (Coeficientes - 1 pares + novos)
  double passo_base_ = 1.0, passo_ = 1.0, pos_ = 0.0;
  double corte_ = 0.5;
  void montar_tabela();
};

class ControleVelocidade {
 public:
  // 0 = Máximo; senão 1.0, 1.5, 2.0, 3.0 (outros valores entre 1 e 8 também servem).
  void definir(double fator) {
    fator_ = fator;
    acumulado_ = 0;
  }
  double fator() const { return fator_; }
  bool maximo() const { return fator_ == 0; }
  bool mudo() const { return maximo(); }

  // Quantas rodadas do núcleo neste quadro da tela (antes de começar). No Máximo, devolve o teto e
  // quem chama para quando continuar() disser não.
  int rodadas();
  // No Máximo: continua rodando se ainda cabe outra rodada no orçamento de 3/4 do quadro.
  bool continuar(int feitas, double gasto_ms, double quadro_ms) const;

  static constexpr int Teto = 8;

 private:
  double fator_ = 1.0;
  double acumulado_ = 0.0;
};

}  // namespace rhemu
