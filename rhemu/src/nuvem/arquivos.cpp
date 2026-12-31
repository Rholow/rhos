// RH-Emu — nuvem: o nuvem.ini (opcional desde o Prompt N) e as pastas (cartão do PS2, dados do PSP) num arquivo só.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "../rede/json.hpp"
#include "nuvem.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;

namespace rhemu::nuvem {
namespace {
fs::path cam(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string txt(const fs::path& p) {
  const auto u = p.generic_u8string();
  return std::string(u.begin(), u.end());
}
std::string sem_bordas(std::string s) {
  const auto borda = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '"' || c == '\''; };
  while (!s.empty() && borda(s.back())) s.pop_back();
  size_t k = 0;
  while (k < s.size() && borda(s[k])) k++;
  return s.substr(k);
}
constexpr char kModelo[] =
    "; RH-Emu — saves no Google Drive. Este RH-Emu foi compilado sem o cliente do Google embutido, então a nuvem precisa\n"
    "; do seu: o passo a passo está no guia do RH Pack (teste final, parte da v0.3). Com o cliente embutido (o normal), este\n"
    "; arquivo é opcional e só serve para trocar o cliente.\n"
    "; Cole abaixo os dois textos que o Google mostra. O segredo aparece uma vez só, na hora em que o cliente é criado.\n"
    "; Não mande este arquivo para ninguém.\n"
    "identificador=\n"
    "segredo=\n";
constexpr char kMarca[] = "RHPASTA1\n";
}  // namespace

std::string conferir_cliente(const Cliente& c) {
  static const std::string fim = ".apps.googleusercontent.com";
  if (c.id.empty()) return "falta o identificador";
  if (c.segredo.empty()) return "falta o segredo";
  if (c.id.size() <= fim.size() || c.id.compare(c.id.size() - fim.size(), fim.size(), fim) != 0) return "o identificador tem de terminar em " + fim;
  return "";
}

bool ler_cliente(const std::string& raiz, Cliente& c, std::string& aviso, bool criar_modelo) {
  const std::string arq = juntar(raiz, "nuvem.ini");
  c = Cliente();
  aviso.clear();
  std::vector<uint8_t> d;
  std::string erro;
  if (!existe(arq)) {
    if (!criar_modelo) return false;
    const std::string m = kModelo;
    gravar_atomico(arq, std::span(reinterpret_cast<const uint8_t*>(m.data()), m.size()), erro);
    return false;
  }
  if (!ler_arquivo(arq, d, erro)) { aviso = "nuvem.ini não lido"; return false; }
  std::string t(d.begin(), d.end());
  if (t.rfind("\xEF\xBB\xBF", 0) == 0) t.erase(0, 3);
  if (const size_t a = t.find('{'); a != std::string::npos) {   // o .json que o Google oferece para baixar
    rede::Json j;
    if (!rede::Json::ler(t.substr(a, t.rfind('}') + 1 - a), j)) { aviso = "nuvem.ini: o texto colado do Google está incompleto"; return false; }
    const rede::Json& x = j["installed"].tipo() == rede::Json::Objeto ? j["installed"] : j;
    c.id = x["client_id"].texto(), c.segredo = x["client_secret"].texto();
  } else {
    for (size_t i = 0; i < t.size();) {
      const size_t f = std::min(t.find('\n', i), t.size());
      const std::string l = sem_bordas(t.substr(i, f - i));
      i = f + 1;
      const size_t p = l.find('=');
      if (l.empty() || l[0] == ';' || l[0] == '#' || l[0] == '[' || p == std::string::npos) continue;
      std::string n = sem_bordas(l.substr(0, p));
      std::transform(n.begin(), n.end(), n.begin(), [](char x) { return x >= 'A' && x <= 'Z' ? static_cast<char>(x + 32) : x; });
      const std::string v = sem_bordas(l.substr(p + 1));
      if (n == "identificador" || n == "client_id") c.id = v;
      else if (n == "segredo" || n == "client_secret") c.segredo = v;
    }
  }
  if (c.id.empty() && c.segredo.empty()) return false;
  if (const std::string e = conferir_cliente(c); !e.empty()) aviso = "nuvem.ini: " + e;
  return aviso.empty();
}

std::string quando(std::time_t t) {
  if (t <= 0) return "sem data";
  char b[32];
  const std::tm* l = std::localtime(&t);
  if (!l || !std::strftime(b, sizeof b, "%d/%m %H:%M", l)) return "sem data";
  return b;
}

std::vector<uint8_t> fechar_pasta(const std::string& pasta) {
  std::vector<std::pair<std::string, fs::path>> v;
  std::error_code ec;
  for (fs::recursive_directory_iterator i(cam(pasta), ec), f; !ec && i != f; i.increment(ec))
    if (i->is_regular_file()) v.emplace_back(txt(i->path().lexically_relative(cam(pasta))), i->path());
  if (v.empty()) return {};
  std::sort(v.begin(), v.end());
  std::vector<uint8_t> r(kMarca, kMarca + sizeof kMarca - 1), d;
  std::string erro;
  for (const auto& [nome, c] : v) {
    if (!ler_arquivo(txt(c), d, erro)) return {};   // melhor nenhuma do que uma pasta pela metade
    const std::string cab = nome + "\n" + std::to_string(d.size()) + "\n";
    r.insert(r.end(), cab.begin(), cab.end());
    r.insert(r.end(), d.begin(), d.end());
  }
  return r;
}

bool abrir_pasta(const std::vector<uint8_t>& d, const std::string& pasta, std::string& erro) {
  const size_t m = sizeof kMarca - 1;
  erro = "a pasta que veio da nuvem está estragada";
  if (d.size() < m || std::memcmp(d.data(), kMarca, m) != 0) return false;
  const std::string novo = pasta + ".nuvem", velho = pasta + ".antes";
  std::error_code ec;
  fs::remove_all(cam(novo), ec);
  size_t i = m;
  const auto linha = [&](std::string& l) {
    const auto f = std::find(d.begin() + static_cast<long>(i), d.end(), '\n');
    if (f == d.end()) return false;
    l.assign(d.begin() + static_cast<long>(i), f);
    i = static_cast<size_t>(f - d.begin()) + 1;
    return true;
  };
  while (i < d.size()) {
    std::string nome, tam;
    if (!linha(nome) || !linha(tam)) return false;
    const size_t n = std::strtoull(tam.c_str(), nullptr, 10);
    if (n > d.size() - i || nome.empty()) return false;
    const fs::path p = cam(nome);
    if (p.is_absolute() || p.has_root_name() || nome[0] == '/' || nome.find('\\') != std::string::npos || nome.find(':') != std::string::npos) return false;
    for (const auto& parte : p) if (parte == "..") return false;
    fs::create_directories((cam(novo) / p).parent_path(), ec);
    std::string e;
    if (!gravar_atomico(txt(cam(novo) / p), std::span(d.data() + i, n), e)) { erro = e; return false; }
    i += n;
  }
  // Troca as duas pastas; se a segunda troca falhar, a de antes volta.
  fs::remove_all(cam(velho), ec);
  ec.clear();
  if (existe(pasta)) fs::rename(cam(pasta), cam(velho), ec);
  if (ec) { erro = "não consegui trocar a pasta do save"; return false; }
  fs::create_directories(cam(pasta).parent_path(), ec);
  ec.clear();
  fs::rename(cam(novo), cam(pasta), ec);
  if (ec) {
    std::error_code e2;
    fs::rename(cam(velho), cam(pasta), e2);
    erro = "não consegui trocar a pasta do save";
    return false;
  }
  fs::remove_all(cam(velho), ec);
  erro.clear();
  return true;
}

}  // namespace rhemu::nuvem
