// RH-Emu — trapaças .cht.
#include "rhemu/trapacas.hpp"

#include <cstdlib>

#include "rhemu/ajustes.hpp"

namespace rhemu {

bool ler_cht(const std::string& texto, std::vector<Trapaca>& saida, std::string& erro) {
  MapaAjustes m;
  if (!ler_ajustes_texto(texto, m, erro)) return false;
  auto it = m.find("cheats");
  if (it == m.end()) {
    erro = "falta a linha 'cheats = N'";
    return false;
  }
  long n = std::strtol(it->second.c_str(), nullptr, 10);
  if (n < 0 || n > 100000) {
    erro = "número de trapaças inválido";
    return false;
  }
  saida.clear();
  for (long i = 0; i < n; i++) {
    std::string p = "cheat" + std::to_string(i) + "_";
    Trapaca t;
    if (auto d = m.find(p + "desc"); d != m.end()) t.descricao = d->second;
    if (auto c = m.find(p + "code"); c != m.end()) t.codigo = c->second;
    if (auto e = m.find(p + "enable"); e != m.end()) t.ligada = (e->second == "true" || e->second == "1");
    saida.push_back(std::move(t));
  }
  return true;
}

std::string escrever_cht(const std::vector<Trapaca>& t) {
  std::string s = "cheats = " + std::to_string(t.size()) + "\n\n";
  for (size_t i = 0; i < t.size(); i++) {
    std::string p = "cheat" + std::to_string(i) + "_";
    s += p + "desc = \"" + t[i].descricao + "\"\n";
    s += p + "code = \"" + t[i].codigo + "\"\n";
    s += p + "enable = " + (t[i].ligada ? "true" : "false") + "\n\n";
  }
  return s;
}

void aplicar_trapacas(Core& c, const std::vector<Trapaca>& t) {
  c.limpar_trapacas();
  for (size_t i = 0; i < t.size(); i++)
    if (t[i].ligada) c.definir_trapaca(static_cast<unsigned>(i), true, t[i].codigo);
}

}  // namespace rhemu
