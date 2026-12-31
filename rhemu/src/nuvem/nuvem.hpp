// RH-Emu — saves, estados e ajustes no Google Drive do dono (S7, D-115).
//
// Quem fala com o Google é uma thread só, de prioridade baixa: a tela nunca espera por ela. Regras:
//   * antes de abrir um jogo, busca o que mudou na nuvem; depois de fechar, sobe o que mudou no console; durante o jogo, nada;
//   * cada arquivo tem três resumos (md5): o do console, o do Drive e o da última vez em que os dois foram iguais (a base).
//     Só um mudou = ele vence. Os dois mudaram = conflito, e quem escolhe é a pessoa. Nos ajustes, o console vence;
//   * tudo o que a nuvem troca no console deixa uma cópia, para o Desfazer;
//   * sem internet, o que falta subir fica numa fila gravada no cartão.
//
// O cliente do Google (Prompt N, D-580): o nuvem.ini do cartão, se existir e estiver certo (vale como troca); senão o que o
// build embutiu no app (dos secrets do repositório); sem os dois, "falta configurar".
//
// Arquivos em <raiz>: nuvem.ini (opcional), nuvem/conta.txt (só o token de renovação), nuvem/base.txt, nuvem/fila.txt e
// nuvem/antes/ (as cópias do Desfazer). Nenhum deles vai para o log nem para a nuvem.
#pragma once
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../rede/http.hpp"
#include "rhemu/estados.hpp"

namespace rhemu::nuvem {

struct Cliente { std::string id, segredo; };
// <raiz>/nuvem.ini: "identificador" e "segredo" (ou client_id e client_secret), ou o arquivo .json do Google colado inteiro.
// Se o arquivo não existe e `criar_modelo`, cria um vazio com as explicações. false = falta configurar; `aviso` diz o que
// está errado.
bool ler_cliente(const std::string& raiz, Cliente& c, std::string& aviso, bool criar_modelo = true);
std::string conferir_cliente(const Cliente& c);   // "" = parece certo; senão, o que falta
// O cliente embutido no build (vazio se o build não tinha os secrets). `revelar` desfaz o embaralhamento.
Cliente cliente_embutido();
std::string revelar(const unsigned char* d, size_t n);

struct Enderecos {   // só os testes mudam
  std::string conta = "https://oauth2.googleapis.com", api = "https://www.googleapis.com";
  const Cliente* embutido = nullptr;   // nullptr = o do build (cliente_embutido)
};

struct Opcoes {
  bool auto_estado = true;   // o "continuar de onde parei"
  bool slots = false;        // os estados dos slots 1 a 4
  bool ajustes = true;       // geral, do console e do jogo
};

// Um arquivo ou uma pasta (cartão do PS2, dados do PSP) que vai para a nuvem. `rel` é o nome dele lá.
struct Item {
  std::string rel, local;
  bool pasta = false, ajuste = false;
};

// Um save, estado ou cartão de memória, na nuvem e/ou no cartão (Prompt N: a página Arquivos).
struct Arquivo {
  std::string rel;                         // o nome na nuvem: "saves/snes/Jogo.srm", "saves/ps2/cartao/BASCUS-1.pasta"
  bool pasta = false;
  bool no_cartao = false, na_nuvem = false, iguais = false;
  uint64_t bytes_cartao = 0, bytes_nuvem = 0;
  std::time_t cartao = 0, nuvem = 0;       // quando mudou
};

struct Conflito {
  std::string o_que;                 // "save", "estado"
  std::time_t console = 0, nuvem = 0;  // quando cada um mudou
  uint64_t bytes_console = 0, bytes_nuvem = 0;
};

enum class Fase : uint8_t {
  SemConfig,     // sem cliente do Google (nem nuvem.ini, nem embutido)
  Desligada,     // configurada, sem conta
  Entrando,      // esperando a pessoa pôr o código no celular
  EmDia, Trabalhando, SemInternet, Conflito, Erro,
};

struct Situacao {
  Fase fase = Fase::SemConfig;
  std::string texto;                 // uma linha para a tela
  std::string url, codigo;           // Entrando: o endereço do QR e o código
  size_t na_fila = 0;                // jogos esperando para subir
  bool ligada() const { return fase >= Fase::EmDia; }
};

class Nuvem {
 public:
  Nuvem(std::string raiz, std::unique_ptr<rede::Http> http, Enderecos e = {});
  ~Nuvem();   // para a thread; a fila fica no cartão
  Nuvem(const Nuvem&) = delete;
  Nuvem& operator=(const Nuvem&) = delete;

  Situacao situacao() const;
  void opcoes(const Opcoes& o);

  void entrar();            // pede o código ao Google; o andamento sai em situacao()
  void desistir_de_entrar();
  void sair_da_conta();     // apaga o token aqui e avisa o Google
  std::string cliente() const;   // de onde veio o cliente: "o nuvem.ini do cartão", "o cliente embutido" ou ""

  // A página Arquivos: a lista junta (feita na thread) e o que fazer com cada um. Nada disso roda com um jogo aberto.
  enum class Acao : uint8_t { Listar, Enviar, Baixar, ApagarNuvem, ApagarCartao };
  void pedir(Acao a, const std::string& rel = "");
  std::vector<Arquivo> arquivos() const;
  bool listando() const;    // há pedido da página Arquivos esperando ou correndo

  // Antes de abrir: busca o jogo e o app espera por abrir(). `desistir_de_abrir` larga a busca ("jogar sem esperar"): depois
  // dele a nuvem não troca mais nenhum arquivo deste jogo.
  enum class Abrir : uint8_t { Nada, Buscando, Escolher, Pronto };
  void antes_de_abrir(const LocalJogo& j);
  Abrir abrir() const;
  std::vector<Conflito> conflitos() const;
  void escolher(bool console);
  void desistir_de_abrir();
  std::string aviso_ao_abrir() const;   // "Save da nuvem: 24/12 10:32" ou o erro; "" = nada mudou

  void jogando(bool sim);   // durante o jogo a thread não faz nada
  void depois_de_fechar(const LocalJogo& j);
  bool parada() const;      // nada para fazer agora (ao sair do app: esperar por isto)

  bool tem_na_nuvem(const std::string& rel) const;   // pela última lista
  bool pode_desfazer(const LocalJogo& j) const;
  bool desfazer(const LocalJogo& j, std::string& erro);

  std::vector<std::string> pegar_log();

 private:
  struct Remoto { std::string id, md5; std::time_t mudou = 0; uint64_t bytes = 0; };
  struct Base { std::string md5; };
  enum class Decisao : uint8_t { Nada, Baixar, Subir, Conflito };
  struct Passo { Item item; Decisao d = Decisao::Nada; std::string md5_local; std::vector<uint8_t> local; bool tem_local = false; };
  struct Falha { bool rede = false; std::string texto; };   // rede = tentar de novo depois

  void laco();
  void fazer_entrada();
  void fazer_saida();
  void fazer_abrir();
  void fazer_pedido(Acao a, const std::string& rel);
  void montar_lista();
  bool item_de(const std::string& rel, Item& i) const;
  std::string nome_do_cliente() const;
  bool fazer_fila();        // true = trabalhou
  bool token();
  rede::Resposta api(rede::Pedido p);
  bool listar();
  bool pasta_de(const std::string& nome, std::string& id);
  std::vector<Item> itens(const LocalJogo& j, const Opcoes& o) const;   // com mu_ solto
  bool decidir(const std::vector<Item>& v, std::vector<Passo>& p);
  bool baixar(const Passo& p, bool so_copia);
  bool subir(Passo& p);
  bool guardar_antes(const Item& i, const std::vector<uint8_t>& d);
  void limpar_antes(const std::vector<Item>& v);
  std::string caminho_antes(const Item& i) const;
  void falhou(const rede::Resposta& r, const std::string& o_que);
  void perdeu_a_conta(const std::string& motivo);
  void fase(Fase f, const std::string& texto);
  void log(const std::string& t);
  void gravar_base();
  void gravar_fila();
  bool cancelado() const { return cancelar_ || parar_; }

  const std::string raiz_;
  const Enderecos end_;
  std::unique_ptr<rede::Http> http_;
  Cliente cliente_;
  bool do_ini_ = false;

  // Só a thread mexe:
  std::string acesso_;                    // token de acesso, nunca gravado
  std::time_t acesso_ate_ = 0;
  std::map<std::string, std::string> pastas_;
  std::map<std::string, Base> base_;      // por rel
  Falha falha_;
  std::vector<Passo> passos_;             // do jogo que está abrindo

  mutable std::mutex mu_;
  std::condition_variable cv_;
  Situacao sit_;
  Opcoes op_;
  std::string renovar_;                   // token de renovação ("" = sem conta)
  bool quer_entrar_ = false, quer_sair_ = false, jogando_ = false, ocupada_ = false;
  std::atomic<bool> parar_{false}, cancelar_{false};
  Abrir abrir_ = Abrir::Nada;
  LocalJogo jogo_;
  int escolha_ = -1;
  std::vector<Conflito> conflitos_;
  std::string aviso_;
  bool de_novo_ = false;        // pediram o jogo da frente enquanto ele subia: ele fica na fila para mais uma volta
  std::deque<LocalJogo> fila_;
  std::deque<std::pair<Acao, std::string>> pedidos_;
  bool pedido_correndo_ = false;
  std::vector<Arquivo> lista_;
  std::map<std::string, Remoto> remotos_;  // por rel
  double tentar_de_novo_ = 0;
  int tentativas_ = 0;
  std::vector<std::string> log_;
  std::thread t_;
};

std::string quando(std::time_t t);   // "24/12 10:32"
// Pasta em um arquivo só, sempre igual para o mesmo conteúdo. abrir_pasta recusa nomes que saiam da pasta.
std::vector<uint8_t> fechar_pasta(const std::string& pasta);
bool abrir_pasta(const std::vector<uint8_t>& d, const std::string& pasta, std::string& erro);

}  // namespace rhemu::nuvem
