// RH-Emu — "Teste de velocidade" (v0.4, Prompt 1, item 7b; D-237): roda os nossos próprios programas de teste
// (tests/dados: DS, Dreamcast, Saturn, PS1, PS2, GBA e os chips do SNES, código nosso) por 600 quadros cada, sem esperar a tela, e compara
// o tempo do núcleo com a estimativa do docs/desempenho.md (instruções ARM64 contadas no qemu ÷ 1,9 bilhão por segundo).
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "rhemu/core.hpp"

namespace rhemu::app {

// Estimativas do docs/desempenho.md (ms por quadro no Switch a 1785 MHz) dos mesmos programas, com os laços de espera
// e o gerador ARM64 do Prompt 2 da v0.4 (DS, Dreamcast e Saturn da tabela "antes e depois"; PS1 16,9 e GBA 0,5 milhões
// de instruções por quadro) e, no Prompt 7, a medição da v0.4 (run 51934143976: Saturn 49,8 e o PS2 30,6, com o desenho
// por trechos de linha da D-373; D-331).
// Prompt 5 (run 52944870790): DS, Dreamcast e Saturn com o vídeo noutra thread, a maior das duas partes (D-406).
// Prompt PS2: o mais cheio dos dois núcleos, pelo processador (o GS dividido em duas metades, D-446).
inline constexpr double kEstimativaNds = 7.8, kEstimativaDc = 3.3, kEstimativaSat = 45.7;
inline constexpr double kEstimativaPs1 = 8.9, kEstimativaPs2 = 5.9, kEstimativaPs2Jogo = 43.6, kEstimativaGba = 0.3;   // D-237, D-331, D-448
inline constexpr double kEstimativaSa1 = 8.7, kEstimativaGsu = 10.8;   // SNES com SA-1 e com SuperFX (D-419 a D-421)

struct ProgramaTeste {
  std::string console;    // id do sistema ("nds", "dc"...)
  std::string nome;       // o nome do arquivo ("teste.nds")
  std::string arquivo;    // onde ficou no cartão
  std::vector<std::pair<std::string, std::string>> opcoes;
  std::string video3d;    // "processador" (o mesmo trabalho da estimativa) ou "placa" (como no jogo); "" nos 2D
  double estimativa_ms = 0;   // desempenho.md, a 1785 MHz (0 = sem estimativa)
};

// Grava os programas em <pasta> (apaga o que havia lá) e devolve a lista, na ordem do teste.
std::vector<ProgramaTeste> programas_de_teste(const std::string& pasta);

struct ResultadoTeste {
  ProgramaTeste p;
  std::string erro;        // não abriu (ex.: sem a BIOS do PS1)
  int quadros = 0;
  double media_ms = 0, p99_ms = 0, placa_ms = 0;   // núcleo por quadro; espera da placa por quadro
};

class TesteVelocidade {
 public:
  TesteVelocidade(std::vector<ProgramaTeste> programas, Pastas pastas, int quadros);
  ~TesteVelocidade();
  // Roda até `orcamento_ms` de núcleo (ou até trocar de programa). false = acabou.
  bool passo(double orcamento_ms);
  void cancelar();
  bool cancelado() const { return cancelado_; }
  size_t atual() const { return atual_; }
  size_t total() const { return programas_.size(); }
  int quadro() const { return static_cast<int>(tempos_.size()); }
  int quadros() const { return quadros_; }
  const ProgramaTeste* rodando() const { return atual_ < programas_.size() ? &programas_[atual_] : nullptr; }
  const std::vector<ResultadoTeste>& resultados() const { return resultados_; }
  // O texto do teste-velocidade.txt. `cabecalho`: data, modo, clock, como abriu.
  std::string relatorio(const std::string& cabecalho, uint32_t cpu_mhz) const;
  // Estimativa no clock real (a do desempenho.md é a 1785 MHz).
  static double no_clock(double estimativa_1785, uint32_t cpu_mhz) { return cpu_mhz ? estimativa_1785 * 1785.0 / cpu_mhz : estimativa_1785; }

 private:
  void terminar_programa();
  std::string obs(const ResultadoTeste& r) const;
  std::vector<ProgramaTeste> programas_;
  Pastas pastas_;
  int quadros_;
  size_t atual_ = 0;
  std::unique_ptr<Core> n_;
  std::vector<double> tempos_;
  uint64_t placa0_ = 0;
  bool cancelado_ = false;
  std::vector<ResultadoTeste> resultados_;
};

}  // namespace rhemu::app
