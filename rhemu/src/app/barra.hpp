// RH-Emu — a barra lateral por cima do jogo (S7, D-108): uma coluna à esquerda, com o jogo parado atrás. Aqui fica só o
// desenho e a navegação; o que cada item faz é do app (app.cpp). As páginas (Medir, Conquistas, Nuvem) usam a mesma barra.
//
// Cima e baixo andam; A escolhe; esquerda e direita mudam o valor de um item que tem um ("‹ 2× ›"). Um item desligado
// continua na lista, apagado, e o motivo aparece no rodapé quando ele está selecionado.
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "app.hpp"
#include "teclas.hpp"
#include "tela.hpp"

namespace rhemu::app {

struct ItemBarra {
  std::string texto;
  std::string valor;                  // à direita ("" = nenhum)
  std::function<void()> acao;         // A
  std::function<void(int)> mudar;     // esquerda (-1) e direita (+1); sem `acao`, A vale como direita
  std::string desligado;              // o motivo de não dar para usar ("" = dá)
  std::string ajuda;                  // o rodapé quando ele está selecionado
  std::function<void()> limpar = {};  // Y (Prompt U1: "sem botão" na tela Controles)
};

class Barra {
 public:
  static constexpr int kLargura = 288;

  // Põe a página: o título e os itens deste quadro. A seleção fica no mesmo lugar enquanto o título for o mesmo.
  // Prompt R: `aviso` = a situação na cor de aviso (um erro que a pessoa precisa ver).
  void pagina(const std::string& titulo, std::vector<ItemBarra> itens, const std::string& rodape = "", const std::string& situacao = "", bool aviso = false);
  // Anda e aciona. O que a pessoa escolheu corre aqui dentro.
  void usar(const Teclas& t);
  // `fundo` = cor do resto da tela (o jogo escurecido atrás); sem `limpar`, a barra vai por cima do que já está na tela.
  void desenhar(Tela& t, uint32_t fundo, bool limpar = true) const;
  void ao_topo(const std::string& titulo) { sel_[titulo] = 0; }
  void selecionar(const std::string& titulo, int i) { sel_[titulo] = i; }   // Prompt R: o próximo campo a preencher
  // O texto do item selecionado agora ("" = nenhum).
  std::string selecionado() const;

 private:
  std::string titulo_, rodape_, situacao_;   // situação: logo abaixo do título (a conta, o que a nuvem está fazendo)
  bool aviso_ = false;
  std::vector<ItemBarra> itens_;
  std::map<std::string, int> sel_;    // por página
};

}  // namespace rhemu::app
