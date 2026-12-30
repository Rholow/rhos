// RH-Emu — som: reamostragem própria e controle de velocidade (recursos.md #9 e #23).
//
// Reamostrador: sinc com janela de Kaiser, 96 coeficientes × 512 fases com reta entre as fases (Prompt S, D-537), saída
// estéreo a 48 kHz, em float ou em 16 bits. A taxa muda aos poucos, amostra a amostra: nunca em degraus.
//
// AjusteTaxa: o ajuste fino (±0,5%) que mantém a fila de som na metade e deixa o ritmo ficar pela tela, e o esticar do som
// quando o jogo não acompanha a tela.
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
  static constexpr int Coeficientes = 96;
  static constexpr int Fases = 512;
  static constexpr double BetaKaiser = 10.0;  // ~ -100 dB nas laterais

  Reamostrador();
  void configurar(double taxa_entrada, double taxa_saida);
  // Fator extra da taxa de entrada: 1.0 normal; 1.003 consome 0,3% mais rápido (fila cheia); 2.0 = som em velocidade 2×. O
  // ajuste fino é limitado a ±0,5% em volta do fator. O passo novo chega aos poucos, durante o próximo processar().
  void ajustar(double fator, double ajuste_fino);
  // Velocidade escolhida (2 = 2×): refaz o filtro para o som mais agudo não dobrar (aliasing). Leva alguns milissegundos:
  // só na troca, com o menu aberto.
  void velocidade(double nominal);
  // Acrescenta "quadros" pares estéreo de entrada e escreve a saída no fim de "saida": em 16 bits, ou em float na mesma
  // escala (-32768 a 32767, sem arredondar nem cortar), para quem ainda vai mexer no volume.
  void processar(const int16_t* entrada, size_t quadros, std::vector<int16_t>& saida);
  void processar(const int16_t* entrada, size_t quadros, std::vector<float>& saida);
  void limpar();
  double corte() const { return corte_; }   // em ciclos por amostra de entrada
  double passo() const { return passo_; }   // amostras de entrada por amostra de saída, agora
  static int16_t em_16(float v);            // arredonda e corta no limite

 private:
  std::vector<float> tabela_;  // [fase][coeficiente], com uma fase a mais no fim para a reta
  std::vector<float> hist_;    // histórico estéreo intercalado (Coeficientes - 1 pares + novos)
  double passo_base_ = 1.0, passo_ = 1.0, alvo_ = 1.0, pos_ = 0.0;
  double corte_ = 0.5;
  bool comecou_ = false;       // antes da primeira amostra, o passo muda na hora
  void montar_tabela();
};

// Quanto o som anda mais rápido ou mais devagar do que a taxa do núcleo, uma vez por quadro da tela (D-537).
class AjusteTaxa {
 public:
  static constexpr double kFino = 0.005;     // ±0,5%: 8 centésimos de semitom, ninguém ouve
  static constexpr double kMinimo = 0.25;    // o som mais esticado: o jogo a um quarto da velocidade

  // falta: amostras (a 48 kHz) que sobram (+) ou faltam (-) na fila para a meta; dt: segundos desde o quadro anterior;
  // andou: quanto do jogo rodou neste quadro da tela, em quadros da tela (1 = o normal).
  // pode_correr: há tempo de sobra para rodar quadros a mais (Ritmo::pode); aí o som não se estica.
  void quadro(double falta, double dt, double andou, bool pode_correr = false);
  double fino() const { return fino_; }          // 0,995 a 1,005
  double esticar() const { return esticar_; }    // 1 = sem esticar; 0,8 = o jogo a 80%, o som também
  double velocidade() const { return vel_; }     // a velocidade medida do jogo (1 = a da tela)
  bool lento() const { return lento_; }
  // Faltou som de repente, mais do que a média: um quadro da tela passou sem um quadro do jogo.
  bool atrasou() const { return atrasou_; }
  // O som parou (barra, estado, foco): a fila recomeça; o que foi aprendido da tela fica.
  void recomecar();

 private:
  double f1_ = 0, f2_ = 0, rapido_ = 0, integral_ = 0, fino_ = 1, esticar_ = 1, vel_ = 1;
  static constexpr int kJanela = 48;
  double dts_[kJanela] = {}, andou_[kJanela] = {};
  int n_ = 0, bem_ = 0, lentos_ = 0, seguidos_ = 0, enchendo_ = 0;
  bool lento_ = false, atrasou_ = false, cheia_ = false;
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
