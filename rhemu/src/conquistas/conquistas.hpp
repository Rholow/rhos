// RH-Emu — RetroAchievements (S7, D-116), com o rcheevos oficial (third_party/rcheevos).
//
// O rc_client mora na thread do jogo: todos os métodos daqui são chamados por ela. A internet e a conta do hash do jogo ficam
// numa thread só, que devolve o resultado no próximo quadro. Regras:
//   * modo normal ("casual" no site): conquistas valem e vão para o site; estados salvos, voltar no tempo e velocidade podem;
//   * sem envio: o jogo mostra as conquistas, mas nada do que se joga sai do console (nem a presença "jogando agora");
//   * hardcore: desligado. O site só aceita de emulador aprovado por ele (D-116);
//   * jogo escolhido à mão roda sempre sem envio: o site não reconheceu este arquivo.
// Em <raiz>/conquistas/conta.txt ficam o usuário e o token do site; a senha nunca é gravada nem vai para o log.
// Sem internet (Prompt 5B, D-170 a D-174): cada desbloqueio entra na fila do cartão (fila.hpp) na hora e só sai quando o site
// confirma; quem manda é o RH-Emu, não o rc_client. A lista de conquistas de cada jogo e o que a conta já ganhou nele ficam em
// <raiz>/conquistas/cache/, para jogar sem internet um jogo que já abriu com ela.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../rede/http.hpp"
#include "fila.hpp"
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

struct Aviso { std::string texto; double segundos = 3; bool lista = false; };   // lista: aparece também fora do jogo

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
  bool sem_internet = false;               // a última conversa com o site falhou (a conta e o jogo vêm do cartão)
  size_t guardadas = 0, de_outros = 0;     // na fila do cartão: desta conta e de outras
  uint32_t ganhas = 0, total = 0, pontos = 0, pontos_total = 0;
  // Prompt R (D-646): o que deu errado na última tentativa de entrar ("" = nada). Fica até a próxima tentativa ou limpar_erro().
  std::string erro;
  bool conta() const { return !usuario.empty(); }
};

// O número do console no site (0 = o site não tem).
uint32_t console_do_site(const std::string& sistema);
// O resumo que identifica o jogo no site ("" = não deu). Pode demorar num disco: não chame da thread do jogo.
std::string hash_do_jogo(const std::string& sistema, const std::string& caminho);
// Prompt 4 (D-510): o hash da ROM que o núcleo recebeu (com os patches de fã), como o site calcula.
std::string hash_dos_dados(const std::string& sistema, const std::string& caminho, const std::vector<uint8_t>& dados);
// "rcheevos/12.5": entra no User-Agent, como o site pede.
std::string agente_rcheevos();

class Conquistas {
 public:
  Conquistas(std::string raiz, std::unique_ptr<rede::Http> http);
  ~Conquistas();
  Conquistas(const Conquistas&) = delete;
  Conquistas& operator=(const Conquistas&) = delete;

  Situacao situacao() const;
  // Apaga `senha` da memória depois de usar. Prompt R (D-646): usuário vazio, senha vazia ou um e-mail no lugar do usuário não
  // vão ao site; o erro fica em situacao().erro.
  void entrar(const std::string& usuario, std::string& senha);
  void limpar_erro() { erro_.clear(); if (fase_ == Fase::Desligada) texto_.clear(); }
  void sair_da_conta();
  void sem_envio(bool s) { sem_envio_ = s; }                     // vale a partir do próximo jogo aberto
  // Prompt 4 (D-507): uma trapaça ligada (ou um patch que o site não conhece): desta hora até fechar o jogo, nada é enviado.
  void sem_envio_nesta_partida();

  // Um jogo abriu. `a_mao` = o hash escolhido pela pessoa ("" = reconhecer pelo arquivo).
  // `hash_pronto`: o hash já calculado (o jogo com patch); vazio = pelo arquivo. `com_patch`: o jogo abriu com patch de fã;
  // se o site não conhece este hash, as conquistas ficam desligadas nesta partida, com aviso (D-510).
  void abriu(Core& c, const std::string& sistema, const std::string& caminho, const std::string& a_mao, const std::string& hash_pronto = "",
             bool com_patch = false);
  void fechou();
  void quadro();        // depois de cada quadro do jogo
  void parado();        // a cada quadro da tela, com ou sem jogo: recebe respostas e tenta de novo o que falhou
  void reiniciou();
  void trocou_disco(const std::string& caminho);   // D-387: o disco que entrou no leitor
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
  bool mandando() const { return fila_no_ar_; }                  // um desbloqueio da fila está no caminho do site
  size_t guardadas() const { return usuario_.empty() ? 0 : cartao_.de(usuario_); }   // desta conta, esperando o site
  // Manda a fila agora, sem esperar a próxima tentativa. `forcar` = manda mesmo com "Enviar ao site: Não" (a pessoa pediu).
  void enviar_agora(bool forcar);

  // Usados pelas chamadas do rcheevos (C).
  uint32_t ler(uint32_t end, uint8_t* p, uint32_t n) const;
  void chamar_site(const char* url, const char* corpo, const char* tipo, void (*volta)(const void*, void*), void* dados);
  void evento(const rc_client_event_t* e);
  void entrou(int r, const char* erro);
  void carregou(int r, const char* erro);
  void anotar(const std::string& t);
  int pode_mandar(uint32_t id);   // o gancho do rc_client antes de um desbloqueio: põe na fila e diz "não mande"

 private:
  using Volta = std::function<void()>;
  void mandar(std::function<Volta()> trabalho);
  void receber();
  void entrar_com_token();
  void procurar();
  void carregar(const std::string& hash);
  void falhou(const std::string& texto, const std::string& log = "");
  void laco();
  void tentar_fila();
  void resposta_fila(const Desbloqueio& d, int codigo, const std::string& corpo);
  void falou_com_o_site();
  std::string sessao_com_fila(const std::string& corpo, const std::string& usuario, uint32_t jogo) const;
  std::string cache_de(const std::string& r, const std::string& corpo) const;

  std::string raiz_;
  std::unique_ptr<rede::Http> http_;
  rc_client_t* rc_ = nullptr;
  std::string usuario_, token_, texto_;
  std::string erro_, tentando_;   // Prompt R: o erro do último login e o usuário que está tentando (só para tirar do log)
  Fase fase_ = Fase::Desligada;
  bool sem_envio_ = false, sem_envio_agora_ = false, fechando_ = false;
  double tentar_em_ = 0;         // 0 = nada para tentar de novo

  Core* core_ = nullptr;
  std::vector<TrechoMemoria> memoria_;
  std::string sistema_, caminho_, a_mao_, hash_;
  bool com_patch_ = false;
  uint64_t partida_ = 0;         // muda a cada jogo: uma resposta atrasada não mexe no jogo novo
  Jogos jogos_s_ = Jogos::Nada;
  std::vector<JogoDoSite> jogos_;
  Fila cartao_;
  bool fila_no_ar_ = false, forcar_ = false, login_recusado_ = false, sem_internet_ = false, avisou_sem_internet_ = false;
  bool novo_ = false, completou_ = false;
  int falhas_ = 0;
  double fila_em_ = 0;           // a próxima tentativa da fila (0 = nenhuma marcada)
  size_t enviadas_ = 0;          // das que esperaram, quantas subiram nesta leva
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
