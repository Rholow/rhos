// RH-Emu — capas dos jogos (Prompt V, D-460 a D-462). Ficam no cartão, em <raiz>/capas/<console>/:
//   <nome do arquivo do jogo>.png ou .jpg   a imagem que o dono pôs (com ou sem a extensão do jogo no nome); nunca é apagada
//   baixadas-<tipo>/<nome do arquivo>.png   as baixadas da Libretro, já reduzidas para o tamanho da lista
//   escolhas.txt                            "<nome do arquivo>\t<nome na Libretro>" ("-" = sem capa, a pessoa apagou)
//   nao-achou-<tipo>.txt                    os jogos que não acharam capa (o "Baixar capas de todos" tenta de novo)
//   libretro-indice.txt                     "crc:XXXXXXXX\t<nome>" e "serial:XXXX\t<nome>", do .dat do libretro-database
//   libretro-<tipo>.txt                     os nomes das imagens do repositório da Libretro (para "Escolher capa")
// A ordem para achar a capa: a imagem do dono; a escolha guardada; a já baixada; o nome oficial pelo CRC do cartucho ou
// pelo código do disco (o .dat); o nome do arquivo; o nome do arquivo sem as etiquetas "(...)" e "[...]" (pela lista).
// Tudo numa thread de fundo, uma capa por vez, só com internet; sem internet ou sem achar, a lista mostra o quadro do
// console e nada espera por isso (nem o jogo para abrir).
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../rede/http.hpp"
#include "imagem.hpp"

namespace rhemu::app::capas {

// O nome do console na Libretro ("Nintendo - Super Nintendo Entertainment System"; vazio = sem capas para ele) e se o .dat
// é do redump (discos) ou do no-intro (cartuchos).
std::string repositorio(const std::string& sistema, bool* redump = nullptr);
// A pasta do tipo na Libretro: Named_Boxarts (caixa), Named_Titles (titulo) ou Named_Snaps (jogo).
std::string pasta_tipo(const std::string& tipo);
// O nome como a Libretro grava o arquivo: &*/:`<>?\|" viram "_".
std::string nome_libretro(const std::string& nome);
// "Super Mario World (USA) [!]" -> "Super Mario World".
std::string sem_etiquetas(const std::string& nome);
// Os `n` nomes da lista mais parecidos com `nome` (o primeiro é o melhor), sem repetir.
std::vector<std::string> parecidos(const std::string& nome, const std::vector<std::string>& lista, size_t n = 10);
// O endereço da imagem e do .dat (os testes conferem).
std::string url_imagem(const std::string& sistema, const std::string& tipo, const std::string& nome);
std::string url_dat(const std::string& sistema);
uint32_t crc32(const uint8_t* d, size_t n, uint32_t crc = 0);
// O .dat (clrmamepro) vira o índice: "crc:XXXXXXXX\tnome" e "serial:XXXX\tnome" (código só com letras e números).
std::string indice_do_dat(const std::string& dat);

// O lado, em pixels, das capas gravadas no cartão (cabe a capa grande da lista na TV: 48 pontos × 3).
constexpr int kLadoCartao = 160;

class Capas {
 public:
  using CriarHttp = std::function<std::unique_ptr<rede::Http>()>;
  // `sozinho` = capas=1 (baixa sem pedir); com 0 só baixa quando a pessoa pede no menu.
  Capas(std::string raiz, std::string tipo, bool sozinho, CriarHttp criar_http);
  ~Capas();
  Capas(const Capas&) = delete;
  Capas& operator=(const Capas&) = delete;

  // A capa do jogo do tamanho pedido (lado × lado em pixels, a imagem centrada; nulo = ainda não, ou não tem). Nunca
  // espera: a busca vai para a thread de fundo. Chame a cada quadro para os jogos que estão na tela.
  const Imagem* capa(const std::string& sistema, const std::string& caminho, int lado);
  // Com o jogo aberto a thread para depois da capa que estiver baixando (o jogo tem o processador e a rede).
  void pausar(bool sim);
  // Quantas faltam na fila e o que está fazendo (para a linha de aviso da lista; vazio = nada).
  std::string situacao();

  // Menu do jogo.
  void escolher(const std::string& sistema, const std::string& caminho, const std::string& nome);   // "Escolher capa"
  void apagar(const std::string& sistema, const std::string& caminho);                              // "Apagar capa"
  bool tem_capa(const std::string& sistema, const std::string& caminho);
  bool do_dono(const std::string& sistema, const std::string& caminho);   // a imagem posta pelo dono (não se apaga)
  // Os nomes parecidos, da lista da Libretro (baixada uma vez). Assíncrono: pedir, e depois `parecidos_prontos` a cada
  // quadro até devolver true. `busca` vazia = pelo nome do arquivo; senão, pelo que a pessoa digitou.
  void pedir_parecidos(const std::string& sistema, const std::string& caminho, const std::string& busca = "");
  bool parecidos_prontos(std::vector<std::string>& nomes, std::string& erro);
  // "Baixar capas de todos": todos os jogos da lista, também os que não acharam antes.
  void baixar_todos(const std::vector<std::pair<std::string, std::string>>& jogos);   // (sistema, caminho)
  // Testes: espera a fila esvaziar (false = passou do tempo).
  bool esperar(double segundos);

 private:
  enum class Estado { Pedida, Pronta, Nenhuma };
  struct Entrada {
    Estado estado = Estado::Pedida;
    Imagem base;                        // do cartão (até kLadoCartao)
    std::map<int, Imagem> lados;        // as reduzidas para a tela
    uint64_t uso = 0;
    uint64_t ger = 0;                   // a tarefa que vale (escolher outra capa faz uma nova)
    bool sem_rede = false;              // não achou por falta de internet: pede de novo depois
  };
  struct Tarefa {
    std::string sistema, caminho;
    bool forcar = false;                // tenta a internet mesmo com capas=0 e com o "não achou"
    bool lista = false;                 // pedido de parecidos
    std::string busca;
    uint64_t ger = 0;
  };

  void trabalhar();
  void fazer(const Tarefa& t);
  void fazer_parecidos(const Tarefa& t);
  bool achar_no_cartao(const std::string& sis, const std::string& arq, Imagem& img);
  bool baixar(const std::string& sis, const std::string& arq, const std::string& caminho, bool forcar, Imagem& img);
  bool baixar_nome(const std::string& sis, const std::string& nome, Imagem& img, bool& sem_internet);
  bool preparar_indice(const std::string& sis);
  bool preparar_lista(const std::string& sis, std::vector<std::string>& lista, std::string& erro);
  std::string nome_pelo_hash(const std::string& sis, const std::string& caminho);
  std::map<std::string, std::string> ler_tabela(const std::string& arq);
  void gravar_tabela(const std::string& arq, const std::map<std::string, std::string>& t);
  std::string pasta(const std::string& sis) const;
  std::string baixadas(const std::string& sis) const;
  rede::Resposta pedir(const std::string& url);
  void pedir_tarefa(Tarefa t, bool frente);
  void pedir_capa(const std::string& sis, const std::string& cam, bool forcar, bool frente);   // com mu_

  std::string raiz_, tipo_;
  bool sozinho_;
  CriarHttp criar_http_;
  std::unique_ptr<rede::Http> http_;   // só a thread usa

  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<Tarefa> fila_;
  std::map<std::string, Entrada> capas_;   // "<sistema>/<nome do arquivo>"
  uint64_t relogio_ = 0, ger_ = 0;
  bool pausa_ = false, parar_ = false, ocupada_ = false;
  std::atomic<bool> cancelar_{false};
  double sem_internet_ate_ = 0;            // não tenta a internet de novo antes disto (segundos do relógio)
  std::string fazendo_;
  bool parecidos_ok_ = false;
  std::vector<std::string> parecidos_;
  std::string parecidos_erro_;
  std::thread thread_;
};

}  // namespace rhemu::app::capas
