// RH-Emu — quais otimizações cada console tem, o que cada modo de velocidade liga e a lista por jogo (Prompt O, D-484 e D-485). O que
// cada uma faz dentro dos núcleos está em otimiza.hpp; de onde vieram, em docs/otimizacoes.md.
//
// De quem é o valor de cada chave, do mais forte ao mais fraco: a escolha do dono (jogo, console, todos e rhemu.ini, D-108), a lista
// por jogo e o modo de velocidade. "modo" em qualquer camada do dono quer dizer "segue o modo".
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace rhemu::otimizacoes {

enum Modo { Exato, Equilibrado, Rapido };

struct Opcao { const char* valor; const char* nome; const char* consoles = ""; };   // consoles: só nestes ("" = em todos os do item)
struct Item {
  const char* chave;      // a mesma do rhemu.ini, dos ajustes e do Core::definir_opcao
  const char* nome;       // na barra
  const char* consoles;   // " psp ps2 "; "" = todos
  std::vector<Opcao> opcoes;
  const char* ajuda;
};
const std::vector<Item>& itens();
const Item* item(const std::string& chave);
bool tem(const Item& i, const std::string& sistema);
bool tem(const Item& i, const std::string& sistema, const std::string& valor);   // o valor existe neste console?

constexpr const char* kModo = "modo_velocidade";
const char* nome(Modo m);                                        // "Equilibrado"
bool modo_de(const std::string& valor, Modo& m);                 // "equilibrado"; falso = não é um modo
Modo modo_de_fabrica(const std::string& sistema);                // Exato nos 2D, Equilibrado nos 3D
std::string do_modo(const std::string& sistema, const std::string& chave, Modo m);

// config/otimizacoes-jogos.txt (o formato está nele).
class ListaPorJogo {
 public:
  void ler(const std::string& texto, std::vector<std::string>* erros = nullptr);
  // O que a lista diz deste jogo neste modo. No Exato, nada.
  std::map<std::string, std::string> obter(const std::string& sistema, const std::string& codigo, Modo m) const;
  size_t jogos() const { return jogos_.size(); }
  bool fala_de(const std::string& sistema) const;   // há algum jogo deste console?

 private:
  struct Regra { int modos; std::string chave, valor; };
  std::vector<Regra> regras_;
  std::map<std::string, std::vector<size_t>> jogos_;   // "psp ULUS10041" -> as regras, na ordem do arquivo
};
const ListaPorJogo& lista_de_fabrica();
std::string limpar_codigo(const std::string& c);   // "SLUS_203.12" -> "SLUS20312"

enum class De { DoModo, DaLista, DoDono };
struct Valor { std::string chave, valor; De de; };
struct Decisao {
  Modo modo = Exato;
  bool modo_do_dono = false;
  std::vector<Valor> valores;      // um por item que o console tem
  std::string texto() const;       // para o diário
};
// `dono(chave)` = o que as camadas dizem ("" ou "modo" = nada). `tv`: 2x só vale na TV. `do_cartao`: a lista que o dono pôs no cartão.
Decisao decidir(const std::string& sistema, const std::string& codigo, bool tv, const std::function<std::string(const std::string&)>& dono,
                const ListaPorJogo* do_cartao = nullptr);

}  // namespace rhemu::otimizacoes
