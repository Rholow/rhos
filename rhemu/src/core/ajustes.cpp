// RH-Emu — ajustes em camadas.
#include "rhemu/ajustes.hpp"

#include <cctype>
#include <sstream>

#include "rhemu/util.hpp"

namespace rhemu {

static std::string aparar(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r\n");
  if (a == std::string::npos) return {};
  size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

bool ler_ajustes_texto(const std::string& texto, MapaAjustes& saida, std::string& erro) {
  std::istringstream in(texto);
  std::string linha;
  int num = 0;
  while (std::getline(in, linha)) {
    num++;
    std::string t = aparar(linha);
    if (t.empty() || t[0] == '#' || t[0] == ';' || t[0] == '[') continue;
    auto eq = t.find('=');
    if (eq == std::string::npos) {
      erro = "linha " + std::to_string(num) + ": falta '=' (formato: chave = valor)";
      return false;
    }
    std::string k = aparar(t.substr(0, eq)), v = aparar(t.substr(eq + 1));
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
    if (k.empty()) {
      erro = "linha " + std::to_string(num) + ": chave vazia";
      return false;
    }
    saida[k] = v;
  }
  return true;
}

bool ler_ajustes_arquivo(const std::string& caminho, MapaAjustes& saida, std::string& erro) {
  std::vector<uint8_t> d;
  if (!ler_arquivo(caminho, d, erro)) return false;
  std::string texto(d.begin(), d.end());
  if (!ler_ajustes_texto(texto, saida, erro)) {
    erro = caminho + ": " + erro;
    return false;
  }
  return true;
}

std::string escrever_ajustes(const MapaAjustes& m) {
  std::string s;
  for (auto& [k, v] : m) s += k + " = \"" + v + "\"\n";
  return s;
}

void Ajustes::definir(Camada c, const std::string& chave, const std::string& valor) {
  camadas_[c][chave] = valor;
}

void Ajustes::mesclar(Camada c, const MapaAjustes& m) {
  for (auto& [k, v] : m) camadas_[c][k] = v;
}

std::string trocar_ajuste(const std::string& texto, const std::string& chave, const std::string& valor) {
  std::istringstream in(texto);
  std::string linha, r;
  bool posta = valor.empty();
  while (std::getline(in, linha)) {
    const std::string t = aparar(linha);
    const auto eq = t.find('=');
    if (!t.empty() && t[0] != '#' && t[0] != ';' && t[0] != '[' && eq != std::string::npos && aparar(t.substr(0, eq)) == chave) {
      if (posta) continue;
      linha = chave + " = " + valor;
      posta = true;
    }
    r += linha + "\n";
  }
  if (!posta) r += chave + " = " + valor + "\n";
  return r;
}

static std::string arquivo_da_camada(int c, const std::string& raiz, const std::string& sistema, const std::string& jogo) {
  const std::string config = juntar(raiz, "config");
  if (c == Ajustes::Geral) return juntar(config, "geral.conf");
  return juntar(juntar(config, sistema), c == Ajustes::Sistema ? ".sistema.conf" : jogo + ".conf");
}

bool Ajustes::gravar(Camada c, const std::string& raiz, const std::string& sistema, const std::string& jogo, const std::string& chave,
                     const std::string& valor, std::string& erro) {
  camadas_[c][chave] = valor;
  for (int k = c; k <= Jogo; k++) {
    if (k > c && (sistema.empty() || !camadas_[k].erase(chave))) continue;
    if (k == Jogo && jogo.empty()) continue;
    const std::string arq = arquivo_da_camada(k, raiz, sistema, jogo);
    std::vector<uint8_t> d;
    if (existe(arq) && !ler_arquivo(arq, d, erro)) return false;
    const std::string t = trocar_ajuste(std::string(d.begin(), d.end()), chave, k == c ? valor : "");
    if (!gravar_atomico(arq, std::vector<uint8_t>(t.begin(), t.end()), erro)) return false;
  }
  return true;
}

bool Ajustes::apagar(Camada c, const std::string& raiz, const std::string& sistema, const std::string& jogo,
                     const std::function<bool(const std::string&)>& qual, std::string& erro) {
  std::vector<std::string> saem;
  for (auto& [k, v] : camadas_[c])
    if (qual(k)) saem.push_back(k);
  if (saem.empty() || (c != Geral && sistema.empty()) || (c == Jogo && jogo.empty())) {
    for (auto& k : saem) camadas_[c].erase(k);
    return true;
  }
  for (auto& k : saem) camadas_[c].erase(k);
  const std::string arq = arquivo_da_camada(c, raiz, sistema, jogo);
  std::vector<uint8_t> d;
  if (!existe(arq)) return true;
  if (!ler_arquivo(arq, d, erro)) return false;
  std::string t(d.begin(), d.end());
  for (auto& k : saem) t = trocar_ajuste(t, k, "");
  return gravar_atomico(arq, std::vector<uint8_t>(t.begin(), t.end()), erro);
}

bool Ajustes::na_camada(Camada c, const std::string& chave, std::string& valor) const {
  auto it = camadas_[c].find(chave);
  if (it == camadas_[c].end()) return false;
  valor = it->second;
  return true;
}

bool Ajustes::carregar(const std::string& raiz, const std::string& sistema, const std::string& jogo,
                       std::string& erro) {
  const std::string arq_geral = arquivo_da_camada(Geral, raiz, sistema, jogo), arq_sis = arquivo_da_camada(Sistema, raiz, sistema, jogo),
                    arq_jogo = arquivo_da_camada(Jogo, raiz, sistema, jogo);
  if (existe(arq_geral) && !ler_ajustes_arquivo(arq_geral, camadas_[Geral], erro)) return false;
  if (sistema.empty()) return true;
  if (existe(arq_sis) && !ler_ajustes_arquivo(arq_sis, camadas_[Sistema], erro)) return false;
  if (!jogo.empty() && existe(arq_jogo) && !ler_ajustes_arquivo(arq_jogo, camadas_[Jogo], erro))
    return false;
  return true;
}

bool Ajustes::obter(const std::string& chave, std::string& valor) const {
  for (int c = TotalCamadas - 1; c >= 0; c--) {
    auto it = camadas_[c].find(chave);
    if (it != camadas_[c].end()) {
      valor = it->second;
      return true;
    }
  }
  return false;
}

int Ajustes::origem(const std::string& chave) const {
  for (int c = TotalCamadas - 1; c >= 0; c--)
    if (camadas_[c].count(chave)) return c;
  return -1;
}

MapaAjustes Ajustes::final_() const {
  MapaAjustes m;
  for (int c = 0; c < TotalCamadas; c++)
    for (auto& [k, v] : camadas_[c]) m[k] = v;
  return m;
}

void Ajustes::aplicar(Core& core) const {
  for (auto& [k, v] : final_()) core.definir_opcao(k, v);
}

MapaAjustes ajustes_de_fabrica(const std::string& nome_nucleo, bool headless) {
  std::string n = nome_nucleo;
  for (auto& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  MapaAjustes m;
  if (n.find("pcsx2") != std::string::npos || n.find("lrps2") != std::string::npos) {
    if (headless) {
      m["pcsx2_renderer"] = "Software (SW)";  // sem GPU: GS todo na CPU, hash estável
      // VU1 na thread própria (MTVU), como no Switch; no x86 o padrão do LRPS2 é desligado e o
      // VU1 rodaria dentro da thread do EE, sem dar para medir separado.
      m["pcsx2_mtvu"] = "enabled";
    }
    m["pcsx2_fastboot"] = "enabled";
  }
  return m;
}

}  // namespace rhemu
