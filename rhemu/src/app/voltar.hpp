// RH-Emu — voltar no tempo (S7, D-111): fotos do estado do console, tiradas durante o jogo, para voltar até 1 minuto.
//
// Só a foto mais nova fica inteira; cada outra guarda só a diferença (XOR) para a seguinte, com os zeros juntados. A conta
// da diferença é feita numa thread de prioridade baixa; no quadro do jogo fica só o salvar_estado do núcleo. A memória tem
// teto por console: passando dele, a foto mais velha sai.
//
// Vale em todos os consoles (D-378): quando o estado é grande ou lento, as fotos ficam mais espaçadas (até uma a cada 20 s) em
// vez de o voltar no tempo desligar; sem memória livre para uma foto, só aquela é pulada.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "rhemu/core.hpp"

namespace rhemu::app {

struct LimiteVoltar {
  size_t bytes = 0;          // teto da memória das fotos
  int quadros = 0;           // uma foto a cada tantos quadros, no começo
};
// O limite de cada console (os números e a conta estão na D-111 e na D-378).
LimiteVoltar limite_voltar(const std::string& sistema);

class VoltarNoTempo {
 public:
  static constexpr int kSegundos = 60;
  static constexpr int kMaxQuadros = 20 * 60;
  static constexpr double kMaxMs = 6.0;

  VoltarNoTempo() = default;
  ~VoltarNoTempo() { fechar(); }
  VoltarNoTempo(const VoltarNoTempo&) = delete;
  VoltarNoTempo& operator=(const VoltarNoTempo&) = delete;

  // Um jogo abriu. max_ms: acima disso as fotos ficam mais espaçadas (os testes mudam, para não depender da velocidade da
  // máquina). livre: a memória livre agora (0 = não sei): as fotos usam no máximo um terço dela.
  void abrir(const std::string& sistema, double max_ms = kMaxMs, std::function<uint64_t()> livre = {});
  void fechar();
  // Depois de cada quadro do jogo. Tira a foto quando chega a hora.
  void quadro(Core& c);
  // Volta `segundos` (ou o máximo que houver). As fotos depois do ponto somem. false = não há foto.
  bool voltar(Core& c, double segundos, double& voltou);
  void esquecer();                          // outro estado foi carregado: as fotos não valem mais
  void desligar(const std::string& por);    // solta tudo até o próximo jogo (a memória acabou)

  void acompanhar();                        // espera a thread guardar o que já chegou (para o teste)

  double segundos() const;                  // quanto dá para voltar agora
  size_t bytes() const;
  double entre_fotos() const { return quadros_ / 60.0; }   // segundos
  // "" = ligado. Senão, por que o item do menu está apagado.
  std::string motivo() const;

  // XOR de `novo` com `velho`, com os trechos iguais juntados; e a volta (exposto para o teste).
  static void diferenca(const std::vector<uint8_t>& velho, const std::vector<uint8_t>& novo, std::vector<uint8_t>& d);
  static bool aplicar(const std::vector<uint8_t>& d, std::vector<uint8_t>& estado);

 private:
  struct Foto { uint64_t quadro; std::vector<uint8_t> dados; };
  void laco();
  void esperar_(std::unique_lock<std::mutex>& t);

  mutable std::mutex mu_;
  std::condition_variable cv_, cv_vazia_;
  std::deque<Foto> fotos_;      // da mais velha para a mais nova; só a última está inteira
  std::deque<Foto> chegando_;   // para a thread juntar
  std::vector<uint8_t> livre_;  // memória reaproveitada entre fotos
  bool trabalhando_ = false, parar_ = false;
  size_t bytes_ = 0;
  LimiteVoltar limite_;
  std::atomic<int> quadros_{60};     // o espaço de agora entre as fotos
  std::function<uint64_t()> livre_agora_;
  size_t ultimo_ = 0;                // tamanho do último estado
  uint64_t proxima_ = 0, espacou_ = 0;
  bool pulou_ = false;
  uint64_t quadro_ = 0;
  std::string motivo_ = "nenhum jogo aberto";
  int lentas_ = 0, demoradas_ = 0;  // D-181: fotos seguidas acima de 1 ms
  double max_ms_ = kMaxMs;
  std::thread t_;
};

}  // namespace rhemu::app
