// RH-Emu — RetroAchievements (S7, D-116), com o rcheevos oficial (third_party/rcheevos).
//
// O rc_client mora na thread do jogo: todos os métodos daqui são chamados por ela. A internet e a conta do hash do jogo ficam
// numa thread só, que devolve o resultado no próximo quadro. Regras:
//   * modo normal ("casual" no site): conquistas valem e vão para o site; estados salvos, voltar no tempo e velocidade podem;
//   * sem envio: o jogo mostra as conquistas, mas nada do que se joga sai do console (nem a presença "jogando agora");
//   * hardcore: desligado. O site só aceita de emulador aprovado por ele (D-116);
//   * jogo escolhido à mão roda sempre sem envio: o site não reconheceu este arquivo.
// Em <raiz>/conquistas/conta.txt ficam o usuário e o token do site; a senha nunca é gravada nem vai para o log.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../rede/http.hpp"
#include "rhemu/core.hpp"

struct rc_client_t;
struct rc_client_event_t;

namespace rhemu::conquistas {

struct Conquista {
  uint32_t id = 0, pontos = 0;
  std::string titulo, descricao, progresso;   // progresso: "12/50", quando ela conta alguma coisa
  bool ganha = false, sem_suporte = false;
};

struct JogoDoSite { uint32_t id = 0, conquistas = 0; std::string nome, hash; };

struct Aviso { std::string texto; double segundos = 3; };

enum class Fase : uint8_t {
  Desligada,          // sem conta
  Entrando,
  Pronta,             // conta ligada, nenhum jogo aberto
  Procurando,         // achando o jogo no site
  NaoReconhecido,
  SemConquistas,      // o jogo existe no site, ainda sem conquistas
  Jogando,
  Erro,               // sem internet, site fora do ar...
};

struct Situacao {
  Fase fase = Fase::Desligada;
  std::string texto;                  // uma linha para a tela
  std::string usuario, jogo;
  bool a_mao = false, sem_envio = false;   // o que vale para o jogo aberto
  uint32_t ganhas = 0, total = 0, pontos = 0, pontos_total = 0;
  bool conta() const { return !usuario.empty(); }
};

// O número do console no site (0 = o site não tem).
uint32_t console_do_site(const std::string& sistema);
// O resumo que identifica o jogo no site ("" = não deu). Pode demorar num disco: não chame da thread do jogo.
std::string hash_do_jogo(const std::string& sistema, const std::string& caminho);
// "rcheevos/12.5": entra no User-Agent, como o site pede.
std::string agente_rcheevos();

class Conquistas {
 public:
  Conquistas(std::string raiz, std::unique_ptr<rede::Http> http);
  ~Conquistas();
  Conquistas(const Conquistas&) = delete;
  Conquistas& operator=(const Conquistas&) = delete;

  Situacao situacao() const;
  void entrar(const std::string& usuario, std::string& senha);   // apaga `senha` da memória depois de usar
  void sair_da_conta();
  void sem_envio(bool s) { sem_envio_ = s; }                     // vale a partir do próximo jogo aberto

  // Um jogo abriu. `a_mao` = o hash escolhido pela pessoa ("" = reconhecer pelo arquivo).
  void abriu(Core& c, const std::string& sistema, const std::string& caminho, const std::string& a_mao);
  void fechou();
  void quadro();        // depois de cada quadro do jogo
  void parado();        // a cada quadro da tela, com ou sem jogo: recebe respostas e tenta de novo o que falhou
  void reiniciou();
  // O andamento das conquistas (contagens) vai junto com o estado salvo. Vazio = recomeça as contagens.
  std::vector<uint8_t> progresso() const;
  void progresso(std::span<const uint8_t> d);
  void memoria_mudou();   // depois de um estado carregado: os endereços podem ser outros

  std::vector<Conquista> lista() const;

  void pedir_jogos();                                            // a lista do site para este console
  enum class Jogos : uint8_t { Nada, Buscando, Prontos, Falhou };
  Jogos jogos_situacao() const { return jogos_s_; }
  const std::vector<JogoDoSite>& jogos() const { return jogos_; }

  std::vector<Aviso> pegar_avisos() { return std::exchange(avisos_, {}); }
  std::vector<std::string> pegar_log() { return std::exchange(log_, {}); }
  size_t enviando() const { return a_enviar_.size(); }           // conquistas ganhas que o site ainda não confirmou

  // Usados pelas chamadas do rcheevos (C).
  uint32_t ler(uint32_t end, uint8_t* p, uint32_t n) const;
  void chamar_site(const char* url, const char* corpo, const char* tipo, void (*volta)(const void*, void*), void* dados);
  void evento(const rc_client_event_t* e);
  void entrou(int r, const char* erro);
  void carregou(int r, const char* erro);
  void anotar(const std::string& t);

 private:
  using Volta = std::function<void()>;
  void mandar(std::function<Volta()> trabalho);
  void receber();
  void entrar_com_token();
  void procurar();
  void carregar(const std::string& hash);
  void falhou(const std::string& texto);
  void laco();

  std::string raiz_;
  std::unique_ptr<rede::Http> http_;
  rc_client_t* rc_ = nullptr;
  std::string usuario_, token_, texto_;
  Fase fase_ = Fase::Desligada;
  bool sem_envio_ = false, sem_envio_agora_ = false, fechando_ = false;
  double tentar_em_ = 0;         // 0 = nada para tentar de novo

  Core* core_ = nullptr;
  std::vector<TrechoMemoria> memoria_;
  std::string sistema_, caminho_, a_mao_, hash_;
  uint64_t partida_ = 0;         // muda a cada jogo: uma resposta atrasada não mexe no jogo novo
  Jogos jogos_s_ = Jogos::Nada;
  std::vector<JogoDoSite> jogos_;
  std::set<uint32_t> a_enviar_;
  std::vector<Aviso> avisos_;
  std::vector<std::string> log_;

  std::mutex mu_;                // só as duas filas
  std::condition_variable cv_;
  std::deque<std::function<Volta()>> fila_;
  std::deque<Volta> voltas_;
  std::atomic<bool> parar_{false};
  std::thread thread_;
};

}  // namespace rhemu::conquistas
