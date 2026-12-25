// RH-Emu — Prompt U1: tabelas dos botões de cada console e as contas das teclas (controles.hpp).
#include "controles.hpp"

#include <sstream>

namespace rhemu::app {

namespace {
struct Tecla1 { uint32_t t; const char* chave; const char* nome; };
constexpr Tecla1 kTeclas[] = {
    {TA, "a", "A"}, {TB, "b", "B"}, {TX, "x", "X"}, {TY, "y", "Y"}, {TL, "l", "L"}, {TR, "r", "R"}, {TZL, "zl", "ZL"}, {TZR, "zr", "ZR"},
    {TMais, "mais", "+"}, {TMenos, "menos", "−"}, {TCima, "cima", "↑"}, {TBaixo, "baixo", "↓"}, {TEsquerda, "esquerda", "←"},
    {TDireita, "direita", "→"}, {TL3, "l3", "L3"}, {TR3, "r3", "R3"}, {TAnCima, "an_cima", "Analógico ↑"},
    {TAnBaixo, "an_baixo", "Analógico ↓"}, {TAnEsquerda, "an_esquerda", "Analógico ←"}, {TAnDireita, "an_direita", "Analógico →"}};

// Os botões que todo console com direcional tem; o direcional também pelo analógico nos consoles sem analógico.
void direcional(std::vector<BotaoConsole>& v, bool analogico) {
  const uint32_t an = analogico ? 0 : 1;
  v.push_back({"cima", "↑ (cima)", BotaoCima, TCima | (an ? uint32_t(TAnCima) : 0u)});
  v.push_back({"baixo", "↓ (baixo)", BotaoBaixo, TBaixo | (an ? uint32_t(TAnBaixo) : 0u)});
  v.push_back({"esquerda", "← (esquerda)", BotaoEsquerda, TEsquerda | (an ? uint32_t(TAnEsquerda) : 0u)});
  v.push_back({"direita", "→ (direita)", BotaoDireita, TDireita | (an ? uint32_t(TAnDireita) : 0u)});
}
}  // namespace

std::vector<BotaoConsole> botoes_do_console(const std::string& s, bool analogico) {
  std::vector<BotaoConsole> v;
  const auto b = [&v](const char* chave, const char* nome, uint32_t botao, uint32_t padrao) { v.push_back({chave, nome, botao, padrao}); };
  if (s == "nes" || s == "gb" || s == "gbc" || s == "gba") {
    b("a", "A", BotaoA, TA | TX);
    b("b", "B", BotaoB, TB | TY);
    if (s == "gba") b("l", "L", BotaoL, TL), b("r", "R", BotaoR, TR);
    b("select", "Select", BotaoSelect, TMenos);
    b("start", "Start", BotaoStart, TMais);
  } else if (s == "snes" || s == "nds") {
    b("a", "A", BotaoA, TA), b("b", "B", BotaoB, TB), b("x", "X", BotaoX, TX), b("y", "Y", BotaoY, TY);
    b("l", "L", BotaoL, TL), b("r", "R", BotaoR, TR);
    b("select", "Select", BotaoSelect, TMenos);
    b("start", "Start", BotaoStart, TMais);
    if (s == "nds") b("caneta", "Caneta (tocar)", BotaoR3, TR3 | TZR | TZL);
  } else if (s == "sms" || s == "gg") {
    b("1", "1", BotaoB, TB | TY);
    b("2", "2", BotaoA, TA | TX);
    b("start", s == "gg" ? "Start" : "Pause", BotaoStart, TMais);
  } else if (s == "md") {
    b("a", "A", BotaoY, TY), b("b", "B", BotaoB, TB), b("c", "C", BotaoA, TA);
    b("x", "X", BotaoL, TL), b("y", "Y", BotaoX, TX), b("z", "Z", BotaoR, TR);
    b("start", "Start", BotaoStart, TMais);
    b("mode", "Mode", BotaoSelect, TMenos);
  } else if (s == "ps1" || s == "ps2" || s == "psp") {
    b("cruz", "×", BotaoB, TB), b("circulo", "○", BotaoA, TA), b("quadrado", "□", BotaoY, TY), b("triangulo", "△", BotaoX, TX);
    if (s == "psp") {
      b("l", "L", BotaoL, TL), b("r", "R", BotaoR, TR);
    } else {
      b("l1", "L1", BotaoL, TL), b("r1", "R1", BotaoR, TR), b("l2", "L2", BotaoL2, TZL), b("r2", "R2", BotaoR2, TZR);
      b("l3", "L3", BotaoL3, TL3), b("r3", "R3", BotaoR3, TR3);
    }
    b("select", "Select", BotaoSelect, TMenos);
    b("start", "Start", BotaoStart, TMais);
  } else if (s == "n64") {
    b("a", "A", BotaoA, TA), b("b", "B", BotaoB, TB), b("z", "Z", BotaoL2, TZL | TZR);
    b("l", "L", BotaoL, TL), b("r", "R", BotaoR, TR);
    b("c_cima", "C ↑", BotaoX, TX), b("c_esquerda", "C ←", BotaoY, TY);
    b("start", "Start", BotaoStart, TMais);
  } else if (s == "dc") {
    b("a", "A", BotaoB, TB), b("b", "B", BotaoA, TA), b("x", "X", BotaoY, TY), b("y", "Y", BotaoX, TX);
    b("l", "L", BotaoL, TL | TZL), b("r", "R", BotaoR, TR | TZR);
    b("start", "Start", BotaoStart, TMais);
  } else if (s == "saturn") {
    b("a", "A", BotaoB, TB), b("b", "B", BotaoA, TA), b("c", "C", BotaoR, TR);
    b("x", "X", BotaoY, TY), b("y", "Y", BotaoX, TX), b("z", "Z", BotaoL, TL);
    b("l", "L", BotaoL2, TZL), b("r", "R", BotaoR2, TZR);
    b("start", "Start", BotaoStart, TMais);
  } else {   // outro console: os botões com os nomes do Switch, um para um
    b("a", "A", BotaoA, TA), b("b", "B", BotaoB, TB), b("x", "X", BotaoX, TX), b("y", "Y", BotaoY, TY);
    b("l", "L", BotaoL, TL), b("r", "R", BotaoR, TR), b("zl", "ZL", BotaoL2, TZL), b("zr", "ZR", BotaoR2, TZR);
    b("l3", "L3", BotaoL3, TL3), b("r3", "R3", BotaoR3, TR3);
    b("select", "Select", BotaoSelect, TMenos);
    b("start", "Start", BotaoStart, TMais);
  }
  direcional(v, analogico);
  return v;
}

uint32_t tecla_da_chave(const std::string& c) {
  for (const auto& t : kTeclas)
    if (c == t.chave) return t.t;
  return 0;
}
std::string chave_da_tecla(uint32_t t) {
  for (const auto& k : kTeclas)
    if (k.t == t) return k.chave;
  return "nenhum";
}
std::string nome_tecla(uint32_t t) {
  for (const auto& k : kTeclas)
    if (k.t == t) return k.nome;
  return "?";
}
int bits(uint32_t m) {
  int n = 0;
  for (; m; m &= m - 1) n++;
  return n;
}
std::string nome_teclas(uint32_t m, const char* entre) {
  if (!m) return "nenhum";
  std::string r;
  for (const auto& k : kTeclas)
    if (m & k.t) r += (r.empty() ? "" : entre) + std::string(k.nome);
  return r;
}

uint32_t combinacao(const std::string& v) {
  if (v.empty() || v == "nenhum") return 0;
  uint32_t m = 0;
  std::stringstream in(v);
  std::string p;
  int n = 0;
  while (std::getline(in, p, '+')) {
    const uint32_t t = tecla_da_chave(p);
    if (!t || ++n > 2) return 0xFFFFFFFFu;
    m |= t;
  }
  return m;
}
std::string valor_combinacao(uint32_t m) {
  if (!m) return "nenhum";
  std::string r;
  for (const auto& k : kTeclas)
    if (m & k.t) r += (r.empty() ? "" : "+") + std::string(k.chave);
  return r;
}

uint32_t botoes_das_teclas(const std::vector<BotaoConsole>& botoes, const std::vector<uint32_t>& ligado, uint32_t teclas) {
  uint32_t b = 0;
  for (size_t i = 0; i < botoes.size() && i < ligado.size(); i++)
    if (teclas & ligado[i]) b |= 1u << botoes[i].botao;
  return b;
}

}  // namespace rhemu::app
