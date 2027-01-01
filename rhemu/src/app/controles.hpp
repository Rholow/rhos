// RH-Emu — Prompt U1 (D-195 a D-199): os botões do console emulado e os atalhos do RH-Emu, trocados pela pessoa na tela
// "Controles" da barra lateral. Aqui ficam só as tabelas e as contas (portáveis, testadas na nuvem); a tela é do app.cpp.
//
// Chaves nos arquivos de ajuste (as mesmas camadas do resto, D-108): botao.<nome> = <tecla do Switch> e
// atalho.<nome> = <tecla>[+<tecla>]. Tecla: a, b, x, y, l, r, zl, zr, mais, menos, cima, baixo, esquerda, direita, l3, r3,
// an_cima, an_baixo, an_esquerda, an_direita (o analógico esquerdo como direcional) ou nenhum.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "app.hpp"

namespace rhemu::app {

// O analógico esquerdo como direcional, separado do direcional de verdade (só para os botões e atalhos).
enum : uint32_t { TAnCima = 1u << 16, TAnBaixo = 1u << 17, TAnEsquerda = 1u << 18, TAnDireita = 1u << 19 };
constexpr int kBitsTeclas = 20;
constexpr uint32_t kDirecional = TCima | TBaixo | TEsquerda | TDireita;

// As teclas de agora, com o direcional e o analógico separados. `teclas` = Plataforma::teclas() (o analógico vale como
// direcional); `cruz` = Plataforma::cruz() (só o direcional).
inline uint32_t teclas_separadas(uint32_t teclas, uint32_t cruz) {
  const uint32_t so_analogico = teclas & ~cruz & kDirecional;
  return (teclas & ~kDirecional) | (cruz & kDirecional) | (so_analogico >> 10 << 16);
}

// Um botão do console: chave (botao.<chave>), nome na tela (com os nomes do console), o bit dele em Entrada (Botao) e as
// teclas do Switch que o apertam de fábrica.
struct BotaoConsole {
  std::string chave, nome;
  uint32_t botao = 0;
  uint32_t padrao = 0;
};
// `analogico` = o console tem analógico (o analógico esquerdo não vale também como direcional).
std::vector<BotaoConsole> botoes_do_console(const std::string& sistema, bool analogico);

uint32_t tecla_da_chave(const std::string& c);    // "a" -> TA; "nenhum", "" ou desconhecida -> 0
std::string chave_da_tecla(uint32_t t);           // um bit -> "a"
std::string nome_tecla(uint32_t t);               // um bit -> "A", "−", "Analógico ↑"
std::string nome_teclas(uint32_t m, const char* entre = " ou ");  // "A ou X"; 0 = "nenhum"
// "menos+mais" -> TMenos | TMais; "nenhum" ou "" -> 0; mais de 2 teclas ou tecla desconhecida -> 0xFFFFFFFF (inválido).
uint32_t combinacao(const std::string& v);
std::string valor_combinacao(uint32_t m);        // TMenos | TMais -> "menos+mais"; 0 -> "nenhum"
int bits(uint32_t m);

struct Atalho { const char* chave; const char* nome; const char* padrao; };
enum { AtalhoMenu, AtalhoSalvar, AtalhoCarregar, AtalhoRapido, AtalhoVoltar, TotalAtalhos };
inline constexpr Atalho kAtalhos[TotalAtalhos] = {
    {"menu", "Abrir o menu", "menos+mais"}, {"salvar", "Salvar estado", "nenhum"}, {"carregar", "Carregar estado", "nenhum"},
    {"rapido", "Avanço rápido", "nenhum"}, {"voltar", "Voltar no tempo", "nenhum"}};
// Segurar − e + por este tanto de quadros (3 s) abre o menu sempre, qualquer que seja o atalho dele (D-198).
constexpr int kQuadrosMenuSeguro = 180;

// Os botões do console a partir das teclas (separadas): `ligado[i]` = as teclas que apertam botoes[i].
uint32_t botoes_das_teclas(const std::vector<BotaoConsole>& botoes, const std::vector<uint32_t>& ligado, uint32_t teclas);

// Chave de controle (botao.* ou atalho.*): o "Voltar ao padrão" da tela Controles apaga só estas.
// Prompt 4: botao2.* é o Jogador 2.
inline bool chave_de_controle(const std::string& k) { return k.rfind("botao.", 0) == 0 || k.rfind("botao2.", 0) == 0 || k.rfind("atalho.", 0) == 0; }

}  // namespace rhemu::app
