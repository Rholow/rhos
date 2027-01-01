// RH-Emu — capas dos jogos (Prompt V, D-460 a D-462). Ver capas.hpp.
#include "capas.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <cstring>
#include <span>

#include "../core/leitor/leitor.hpp"
#include "../core/sistemas.hpp"
#include "../rede/json.hpp"
#include "rhemu/util.hpp"
#include "visual.hpp"

namespace rhemu::app::capas {

namespace fs = std::filesystem;

namespace {

struct Repo {
  const char* sis;
  const char* nome;
  bool redump;
};
// Os repositórios conferidos em github.com/libretro-thumbnails e os .dat em libretro/libretro-database (D-460).
constexpr Repo kRepos[] = {
    {"nes", "Nintendo - Nintendo Entertainment System", false},
    {"snes", "Nintendo - Super Nintendo Entertainment System", false},
    {"gb", "Nintendo - Game Boy", false},
    {"gbc", "Nintendo - Game Boy Color", false},
    {"gba", "Nintendo - Game Boy Advance", false},
    {"sms", "Sega - Master System - Mark III", false},
    {"gg", "Sega - Game Gear", false},
    {"md", "Sega - Mega Drive - Genesis", false},
    {"n64", "Nintendo - Nintendo 64", false},
    {"nds", "Nintendo - Nintendo DS", false},
    {"ps1", "Sony - PlayStation", true},
    {"ps2", "Sony - PlayStation 2", true},
    {"psp", "Sony - PlayStation Portable", true},
    {"saturn", "Sega - Saturn", true},
    {"dc", "Sega - Dreamcast", true},
};

double agora() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

fs::path caminho(const std::string& s) {
  return fs::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}
std::string texto(const fs::path& p) {
  const std::u8string u = p.u8string();
  return std::string(reinterpret_cast<const char*>(u.data()), u.size());
}
std::string arquivo_de(const std::string& c) { return texto(caminho(c).filename()); }

std::string normal_serial(const std::string& s) {
  std::string r;
  for (const char c : s)
    if (std::isalnum(static_cast<unsigned char>(c))) r += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return r;
}

// Minúsculas sem acento, só letras e números separados por um espaço.
std::string normalizar(const std::string& s) {
  static const std::pair<const char*, char> acentos[] = {
      {"á", 'a'}, {"à", 'a'}, {"â", 'a'}, {"ã", 'a'}, {"ä", 'a'}, {"é", 'e'}, {"è", 'e'}, {"ê", 'e'}, {"ë", 'e'},
      {"í", 'i'}, {"ì", 'i'}, {"î", 'i'}, {"ï", 'i'}, {"ó", 'o'}, {"ò", 'o'}, {"ô", 'o'}, {"õ", 'o'}, {"ö", 'o'},
      {"ú", 'u'}, {"ù", 'u'}, {"û", 'u'}, {"ü", 'u'}, {"ç", 'c'}, {"ñ", 'n'}, {"Á", 'a'}, {"É", 'e'}, {"Í", 'i'},
      {"Ó", 'o'}, {"Ú", 'u'}, {"Ç", 'c'}, {"Ã", 'a'}, {"Õ", 'o'}, {"Â", 'a'}, {"Ê", 'e'}, {"Ô", 'o'}};
  std::string r;
  bool espaco = true;
  for (size_t i = 0; i < s.size();) {
    char c = s[i];
    size_t n = 1;
    if (static_cast<unsigned char>(c) >= 0x80) {
      c = 0;
      for (const auto& [a, b] : acentos)
        if (s.compare(i, std::strlen(a), a) == 0) {
          c = b, n = std::strlen(a);
          break;
        }
      if (!c) {   // outro caractere de fora: pula a sequência inteira
        while (i + n < s.size() && (static_cast<unsigned char>(s[i + n]) & 0xC0) == 0x80) n++;
      }
    }
    i += n;
    if (c && std::isalnum(static_cast<unsigned char>(c))) {
      r += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      espaco = false;
    } else if (!espaco) {
      r += ' ';
      espaco = true;
    }
  }
  while (!r.empty() && r.back() == ' ') r.pop_back();
  return r;
}

std::vector<uint32_t> pares(const std::string& s) {   // os pares de letras de cada palavra
  std::vector<uint32_t> v;
  std::string p = " " + s + " ";
  for (size_t i = 0; i + 1 < p.size(); i++)
    if (!(p[i] == ' ' && p[i + 1] == ' ')) v.push_back(static_cast<uint8_t>(p[i]) << 8 | static_cast<uint8_t>(p[i + 1]));
  std::sort(v.begin(), v.end());
  return v;
}

double nota(const std::string& q, const std::vector<uint32_t>& pq, const std::set<std::string>& palavras, const std::string& c) {
  const std::string cn = normalizar(sem_etiquetas(c));
  const std::vector<uint32_t> pc = pares(cn);
  size_t comum = 0;
  for (size_t i = 0, j = 0; i < pq.size() && j < pc.size();)
    if (pq[i] == pc[j]) comum++, i++, j++;
    else if (pq[i] < pc[j]) i++;
    else j++;
  double n = pq.empty() && pc.empty() ? 0 : 2.0 * static_cast<double>(comum) / static_cast<double>(pq.size() + pc.size());
  if (!palavras.empty()) {
    size_t tem = 0;
    std::set<std::string> pcs;
    for (size_t i = 0; i < cn.size();) {
      size_t f = cn.find(' ', i);
      if (f == std::string::npos) f = cn.size();
      pcs.insert(cn.substr(i, f - i));
      i = f + 1;
    }
    for (const auto& p : palavras) tem += pcs.count(p);
    n += 0.5 * static_cast<double>(tem) / static_cast<double>(palavras.size());
  }
  if (cn == q) n += 1;
  return n;
}

}  // namespace

std::string repositorio(const std::string& s, bool* redump) {
  for (const Repo& r : kRepos)
    if (s == r.sis) {
      if (redump) *redump = r.redump;
      return r.nome;
    }
  return {};
}

std::vector<std::string> tipos_do_fundo(const std::string& f) {
  if (f == "titulo") return {"titulo", "jogo"};
  return {"jogo", "titulo"};
}

std::string pasta_tipo(const std::string& tipo) {
  if (tipo == "titulo") return "Named_Titles";
  if (tipo == "jogo") return "Named_Snaps";
  return "Named_Boxarts";
}

std::string nome_libretro(const std::string& nome) {
  std::string r = nome;
  for (char& c : r)
    if (std::string_view("&*/:`<>?\\|\"").find(c) != std::string_view::npos) c = '_';
  return r;
}

std::string sem_etiquetas(const std::string& nome) {
  std::string r;
  int nivel = 0;
  for (const char c : nome) {
    if (c == '(' || c == '[') nivel++;
    else if ((c == ')' || c == ']') && nivel > 0) nivel--;
    else if (!nivel) r += c;
  }
  // os espaços que sobraram das etiquetas
  std::string s;
  for (const char c : r)
    if (!(c == ' ' && (s.empty() || s.back() == ' '))) s += c;
  while (!s.empty() && s.back() == ' ') s.pop_back();
  return s.empty() ? nome : s;
}

std::vector<std::string> parecidos(const std::string& nome, const std::vector<std::string>& lista, size_t n) {
  const std::string q = normalizar(sem_etiquetas(nome));
  const std::vector<uint32_t> pq = pares(q);
  std::set<std::string> palavras;
  for (size_t i = 0; i < q.size();) {
    size_t f = q.find(' ', i);
    if (f == std::string::npos) f = q.size();
    if (f > i) palavras.insert(q.substr(i, f - i));
    i = f + 1;
  }
  // As etiquetas do próprio nome (a região, a versão) desempatam: "(Europe)" no arquivo prefere a capa "(Europe)".
  const std::string etiquetas = normalizar(nome);
  std::vector<std::pair<double, const std::string*>> notas;
  notas.reserve(lista.size());
  for (const auto& c : lista) {
    double v = nota(q, pq, palavras, c);
    if (v <= 0.15) continue;
    const std::string cn = normalizar(c);
    if (cn == etiquetas) v += 0.5;
    else if (c.find("(USA") != std::string::npos || c.find("(World") != std::string::npos) v += 0.02;
    notas.push_back({v, &c});
  }
  std::stable_sort(notas.begin(), notas.end(), [](const auto& a, const auto& b) {
    if (a.first != b.first) return a.first > b.first;
    if (a.second->size() != b.second->size()) return a.second->size() < b.second->size();
    return *a.second < *b.second;
  });
  std::vector<std::string> r;
  std::set<std::string> vistos;
  for (const auto& [v, c] : notas) {
    if (r.size() >= n) break;
    if (vistos.insert(*c).second) r.push_back(*c);
  }
  return r;
}

std::string url_imagem(const std::string& sis, const std::string& tipo, const std::string& nome) {
  std::string repo = repositorio(sis);
  std::replace(repo.begin(), repo.end(), ' ', '_');
  return "https://raw.githubusercontent.com/libretro-thumbnails/" + repo + "/master/" + pasta_tipo(tipo) + "/" +
         rede::codificar_url(nome_libretro(nome)) + ".png";
}

std::string url_dat(const std::string& sis) {
  bool redump = false;
  const std::string repo = repositorio(sis, &redump);
  return "https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/" + std::string(redump ? "redump/" : "no-intro/") +
         rede::codificar_url(repo) + ".dat";
}

uint32_t crc32(const uint8_t* d, size_t n, uint32_t crc) {
  static const auto tab = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  crc = ~crc;
  for (size_t i = 0; i < n; i++) crc = tab[(crc ^ d[i]) & 255] ^ (crc >> 8);
  return ~crc;
}

std::string indice_do_dat(const std::string& dat) {
  std::map<std::string, std::string> t;
  std::string nome;
  bool no_jogo = false;
  const auto valor = [](const std::string& l, const std::string& chave, size_t de = 0) -> std::string {
    const size_t p = l.find(chave + " \"", de);
    if (p == std::string::npos) return {};
    const size_t i = p + chave.size() + 2, f = l.find('"', i);
    return f == std::string::npos ? std::string() : l.substr(i, f - i);
  };
  const auto serial = [&](const std::string& v) {
    size_t i = 0;
    while (i < v.size()) {   // "SLUS-00001, SLUS-00002"
      size_t f = v.find_first_of(", ", i);
      if (f == std::string::npos) f = v.size();
      const std::string s = normal_serial(v.substr(i, f - i));
      if (s.size() >= 4) t.emplace("serial:" + s, nome);
      i = f + 1;
    }
  };
  for (size_t i = 0; i < dat.size();) {
    size_t f = dat.find('\n', i);
    if (f == std::string::npos) f = dat.size();
    std::string l = dat.substr(i, f - i);
    i = f + 1;
    if (!l.empty() && l.back() == '\r') l.pop_back();
    const size_t ini = l.find_first_not_of(" \t");
    if (ini == std::string::npos) continue;
    l = l.substr(ini);
    if (l.rfind("game (", 0) == 0) {
      no_jogo = true, nome.clear();
    } else if (!no_jogo) {
      continue;
    } else if (l == ")") {
      no_jogo = false;
    } else if (l.rfind("name \"", 0) == 0 && nome.empty()) {
      nome = valor(l, "name");
    } else if (l.rfind("serial \"", 0) == 0 && !nome.empty()) {
      serial(valor(l, "serial"));
    } else if (l.rfind("rom (", 0) == 0 && !nome.empty()) {
      const size_t c = l.find(" crc ");
      if (c != std::string::npos && c + 13 <= l.size()) {
        std::string x = l.substr(c + 5, 8);
        for (char& ch : x) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        t.emplace("crc:" + x, nome);
      }
      if (const std::string s = valor(l, "serial"); !s.empty()) serial(s);
    }
  }
  std::string r;
  for (const auto& [k, v] : t) r += k + "\t" + v + "\n";
  return r;
}

// ------------------------------------------------------------------ a thread

namespace {
Opcoes opcoes_da_capa(const std::string& tipo) {
  Opcoes o;
  o.tipos = {tipo == "titulo" || tipo == "jogo" ? tipo : "caixa"};
  return o;
}
}  // namespace

Capas::Capas(std::string raiz, std::string tipo, bool sozinho, CriarHttp criar_http)
    : Capas(std::move(raiz), opcoes_da_capa(tipo), sozinho, std::move(criar_http)) {}

Capas::Capas(std::string raiz, Opcoes o, bool sozinho, CriarHttp criar_http)
    : raiz_(std::move(raiz)), op_(std::move(o)), sozinho_(sozinho), criar_http_(std::move(criar_http)) {
  for (auto& t : op_.tipos)
    if (t != "titulo" && t != "jogo") t = "caixa";
  if (op_.tipos.empty()) op_.tipos = {"caixa"};
  tipo_ = op_.tipos[0];
  thread_ = std::thread([this] { trabalhar(); });
}

Capas::~Capas() {
  {
    std::lock_guard t(mu_);
    parar_ = true;
  }
  cancelar_ = true;
  cv_.notify_all();
  if (thread_.joinable()) thread_.join();
}

std::string Capas::pasta(const std::string& sis) const { return juntar(juntar(raiz_, "capas"), sis); }
std::string Capas::pasta_img(const std::string& sis) const { return op_.sub.empty() ? pasta(sis) : juntar(pasta(sis), op_.sub); }
std::string Capas::baixadas(const std::string& sis, const std::string& tipo) const { return juntar(pasta_img(sis), "baixadas-" + tipo); }

void Capas::pedir_tarefa(Tarefa t, bool frente) {
  {
    std::lock_guard g(mu_);
    if (frente) fila_.push_front(std::move(t));
    else fila_.push_back(std::move(t));
  }
  cv_.notify_all();
}

void Capas::pedir_capa(const std::string& sis, const std::string& cam, bool forcar, bool frente, int l, int a) {
  Entrada& e = capas_[sis + "/" + arquivo_de(cam)];
  e = Entrada{};
  e.uso = ++relogio_;
  e.ger = ++ger_;
  e.l = l, e.a = a;
  Tarefa t{sis, cam, forcar, false, "", e.ger, l, a, false};
  if (frente) fila_.push_front(std::move(t));
  else fila_.push_back(std::move(t));
}

const Imagem* Capas::capa(const std::string& sis, const std::string& cam, int lado) {
  const std::string chave = sis + "/" + arquivo_de(cam);
  std::lock_guard g(mu_);
  auto it = capas_.find(chave);
  if (it == capas_.end() || (it->second.estado == Estado::Nenhuma && it->second.sem_rede && agora() >= sem_internet_ate_)) {
    pedir_capa(sis, cam, false, false);
    cv_.notify_all();
    return nullptr;
  }
  Entrada& e = it->second;
  e.uso = ++relogio_;
  if (e.estado != Estado::Pronta || lado < 4) return nullptr;
  auto l = e.lados.find(lado);
  if (l == e.lados.end()) l = e.lados.emplace(lado, caber(e.base, lado, lado)).first;
  // As capas guardadas na memória: as 120 usadas por último (cada uma tem até 160 × 160 e as reduzidas).
  size_t prontas = 0;
  for (const auto& [k, x] : capas_) prontas += x.estado == Estado::Pronta;
  if (prontas > 120) {
    auto velha = capas_.end();
    for (auto i = capas_.begin(); i != capas_.end(); ++i)
      if (i->second.estado == Estado::Pronta && i != it && (velha == capas_.end() || i->second.uso < velha->second.uso)) velha = i;
    if (velha != capas_.end()) capas_.erase(velha);
  }
  return &l->second;
}

void Capas::pausar(bool sim) {
  {
    std::lock_guard g(mu_);
    pausa_ = sim;
  }
  cv_.notify_all();
}

std::string Capas::situacao() {
  std::lock_guard g(mu_);
  if (fazendo_.empty()) return {};
  const size_t n = fila_.size() + 1;
  return fazendo_ + (n > 1 ? " (faltam " + std::to_string(n) + ")" : "");
}

bool Capas::tem_capa(const std::string& sis, const std::string& cam) {
  std::lock_guard g(mu_);
  auto it = capas_.find(sis + "/" + arquivo_de(cam));
  return it != capas_.end() && it->second.estado == Estado::Pronta;
}

bool Capas::do_dono(const std::string& sis, const std::string& cam) {
  const std::string arq = arquivo_de(cam), nome = nome_sem_extensao(cam);
  for (const std::string& b : {nome, arq})
    for (const char* e : {".png", ".jpg", ".jpeg", ".PNG", ".JPG"})
      if (existe(juntar(pasta_img(sis), b + e))) return true;
  return false;
}

void Capas::escolher(const std::string& sis, const std::string& cam, const std::string& nome) {
  const std::string arq = arquivo_de(cam);
  {
    std::lock_guard g(mu_);   // a thread também lê e grava as tabelas
    auto esc = ler_tabela(juntar(pasta_img(sis), "escolhas.txt"));
    esc[arq] = nome;
    gravar_tabela(juntar(pasta_img(sis), "escolhas.txt"), esc);
    std::error_code ec;
    for (const auto& tp : op_.tipos) fs::remove(caminho(juntar(baixadas(sis, tp), arq + ".png")), ec);
    int l = 0, a = 0;
    if (auto it = capas_.find(sis + "/" + arq); it != capas_.end()) l = it->second.l, a = it->second.a;
    pedir_capa(sis, cam, true, true, l, a);
  }
  cv_.notify_all();
}

void Capas::apagar(const std::string& sis, const std::string& cam) {
  const std::string arq = arquivo_de(cam);
  std::lock_guard g(mu_);
  auto esc = ler_tabela(juntar(pasta_img(sis), "escolhas.txt"));
  esc[arq] = "-";
  gravar_tabela(juntar(pasta_img(sis), "escolhas.txt"), esc);
  std::error_code ec;
  for (const auto& tp : op_.tipos) fs::remove(caminho(juntar(baixadas(sis, tp), arq + ".png")), ec);
  capas_.erase(sis + "/" + arq);
}

void Capas::baixar_todos(const std::vector<std::pair<std::string, std::string>>& jogos) {
  {
    std::lock_guard g(mu_);
    for (const auto& [sis, cam] : jogos) {
      if (repositorio(sis).empty()) continue;
      const std::string chave = sis + "/" + arquivo_de(cam);
      auto it = capas_.find(chave);
      if (it != capas_.end() && it->second.estado == Estado::Pronta) continue;
      if (op_.fundo) {   // o fundo: só a imagem para o cartão; o pronto sai quando a lista chegar no jogo
        if (it != capas_.end() && it->second.estado == Estado::Nenhuma) capas_.erase(it);
        fila_.push_back({sis, cam, true, false, "", 0, 0, 0, true});
        continue;
      }
      pedir_capa(sis, cam, true, false);   // a que já estava na fila vai de novo, forçada (a velha é pulada)
    }
    sem_internet_ate_ = 0;
  }
  cv_.notify_all();
}

void Capas::pedir_parecidos(const std::string& sis, const std::string& cam, const std::string& busca) {
  {
    std::lock_guard g(mu_);
    parecidos_ok_ = false;
    parecidos_.clear(), parecidos_erro_.clear();
    sem_internet_ate_ = 0;
  }
  pedir_tarefa({sis, cam, true, true, busca, 0, 0, 0, false}, true);
}

bool Capas::parecidos_prontos(std::vector<std::string>& nomes, std::string& erro) {
  std::lock_guard g(mu_);
  if (!parecidos_ok_) return false;
  nomes = parecidos_, erro = parecidos_erro_;
  return true;
}

bool Capas::esperar(double s) {
  std::unique_lock g(mu_);
  return cv_.wait_for(g, std::chrono::duration<double>(s), [this] { return fila_.empty() && !ocupada_; });
}

const Imagem* Capas::fundo(const std::string& sis, const std::string& cam, int l, int a, Situacao* sit) {
  const std::string chave = sis + "/" + arquivo_de(cam);
  std::lock_guard g(mu_);
  auto it = capas_.find(chave);
  if (it == capas_.end() || it->second.l != l || it->second.a != a ||
      (it->second.estado == Estado::Nenhuma && it->second.sem_rede && agora() >= sem_internet_ate_)) {
    pedir_capa(sis, cam, false, true, l, a);
    cv_.notify_all();
    if (sit) *sit = Situacao::Vindo;
    return nullptr;
  }
  Entrada& e = it->second;
  e.uso = ++relogio_;
  if (sit) *sit = e.estado == Estado::Pronta ? Situacao::Pronto : e.estado == Estado::Nenhuma ? Situacao::Nenhum : Situacao::Vindo;
  return e.estado == Estado::Pronta && !e.base.vazia() ? &e.base : nullptr;
}

void Capas::perto(const std::vector<std::pair<std::string, std::string>>& jogos, int l, int a) {
  std::set<std::string> ficam;
  {
    std::lock_guard g(mu_);
    // Os que faltam vão para a frente, na ordem pedida (o escolhido é o primeiro a sair).
    for (auto j = jogos.rbegin(); j != jogos.rend(); ++j) {
      const std::string chave = j->first + "/" + arquivo_de(j->second);
      ficam.insert(chave);
      auto it = capas_.find(chave);
      if (it != capas_.end() && it->second.l == l && it->second.a == a) {
        Entrada& e = it->second;
        if (e.estado == Estado::Pronta) continue;
        if (e.estado == Estado::Nenhuma && !(e.sem_rede && agora() >= sem_internet_ate_)) continue;
        if (e.estado == Estado::Pedida) {   // vindo: a tarefa dele passa para a frente (a que a thread faz agora fica)
          const auto t = std::find_if(fila_.begin(), fila_.end(), [&](const Tarefa& x) { return !x.lista && x.ger == e.ger; });
          if (t != fila_.end()) {
            Tarefa x = std::move(*t);
            fila_.erase(t);
            fila_.push_front(std::move(x));
          }
          continue;
        }
      }
      pedir_capa(j->first, j->second, false, true, l, a);
    }
    for (auto it = capas_.begin(); it != capas_.end();) {
      // Os que não acharam ficam (são pequenos e evitam procurar de novo); os outros, só os pedidos agora. Um que estava
      // vindo e saiu daqui tem a tarefa pulada pela thread.
      if (!ficam.count(it->first) && (it->second.estado != Estado::Nenhuma || it->second.l != l || it->second.a != a)) it = capas_.erase(it);
      else ++it;
    }
  }
  cv_.notify_all();
}

void Capas::soltar() {
  std::lock_guard g(mu_);
  for (auto it = capas_.begin(); it != capas_.end();)
    if (it->second.estado != Estado::Nenhuma) it = capas_.erase(it);
    else ++it;
}

size_t Capas::na_memoria() {
  std::lock_guard g(mu_);
  size_t n = 0;
  for (const auto& [k, e] : capas_) n += e.estado == Estado::Pronta && !e.base.vazia();
  return n;
}

void Capas::trabalhar() {
  std::unique_lock g(mu_);
  while (true) {
    cv_.wait(g, [this] { return parar_ || (!pausa_ && !fila_.empty()); });
    if (parar_) return;
    Tarefa t = std::move(fila_.front());
    fila_.pop_front();
    if (!t.lista && !t.so_baixar) {   // a capa pode ter saído da memória ou já estar pronta (pedida duas vezes)
      auto it = capas_.find(t.sistema + "/" + arquivo_de(t.caminho));
      if (it == capas_.end() || it->second.estado != Estado::Pedida || it->second.ger != t.ger) continue;
    }
    ocupada_ = true;
    if (t.lista) fazendo_ = "Procurando os nomes das capas";
    g.unlock();
    try {
      if (t.lista) fazer_parecidos(t);
      else fazer(t);
    } catch (const std::exception& e) {   // nada daqui pode derrubar o app
      anotar("capas: %s", e.what());
    }
    g.lock();
    ocupada_ = false;
    if (fila_.empty()) fazendo_.clear();
    cv_.notify_all();
  }
}

std::map<std::string, std::string> Capas::ler_tabela(const std::string& arq) {
  std::map<std::string, std::string> t;
  std::vector<uint8_t> d;
  std::string erro;
  if (!ler_arquivo(arq, d, erro)) return t;
  const std::string s(d.begin(), d.end());
  for (size_t i = 0; i < s.size();) {
    size_t f = s.find('\n', i);
    if (f == std::string::npos) f = s.size();
    const std::string l = s.substr(i, f - i);
    i = f + 1;
    const size_t tab = l.find('\t');
    if (tab != std::string::npos) t[l.substr(0, tab)] = l.substr(tab + 1);
  }
  return t;
}

void Capas::gravar_tabela(const std::string& arq, const std::map<std::string, std::string>& t) {
  std::string s;
  for (const auto& [k, v] : t) s += k + "\t" + v + "\n";
  criar_pastas(texto(caminho(arq).parent_path()));
  std::string erro;
  if (!gravar_atomico(arq, std::span(reinterpret_cast<const uint8_t*>(s.data()), s.size()), erro)) anotar("capas: %s", erro.c_str());
}

rede::Resposta Capas::pedir(const std::string& url) {
  if (!http_ && criar_http_) http_ = criar_http_();
  if (!http_) return {0, "", "sem internet neste aparelho", {}};
  rede::Pedido p;
  p.url = url;
  p.limite_s = 40;
  p.cancelar = &cancelar_;
  if (url.rfind("https://api.github.com/", 0) == 0) p.cabecalhos.push_back("Accept: application/vnd.github+json");
  return http_->pedir(p);
}

bool Capas::achar_no_cartao(const std::string& sis, const std::string& arq, Imagem& img, std::vector<uint8_t>* bytes) {
  const std::string nome = nome_sem_extensao(arq);
  std::vector<uint8_t> d;
  std::string erro;
  for (const std::string& b : {nome, arq})
    for (const char* e : {".png", ".jpg", ".jpeg", ".PNG", ".JPG"}) {
      const std::string c = juntar(pasta_img(sis), b + e);
      if (!existe(c)) continue;
      Imagem i;
      if (ler_arquivo(c, d, erro) && ler_imagem(d, i)) {
        // A capa vai para o tamanho da lista; o fundo fica inteiro (ele é desfocado no tamanho da tela).
        img = op_.fundo ? std::move(i) : caber(i, op_.max_l, op_.max_a, true);
        if (bytes) *bytes = std::move(d);
        return true;
      }
      anotar("capas: %s não é PNG nem JPG", c.c_str());
    }
  return false;
}

std::string Capas::nome_pelo_hash(const std::string& sis, const std::string& cam) {
  static thread_local std::map<std::string, std::map<std::string, std::string>> indices;
  auto& ind = indices[sis];
  if (ind.empty()) ind = ler_tabela(juntar(pasta(sis), "libretro-indice.txt"));
  if (ind.empty()) return {};
  const Sistema* sx = sistema_por_id(sis);
  if (sx && sx->disco) {   // o código do disco
    leitor::InfoJogo info;
    std::string erro;
    if (!leitor::ler_jogo(cam, info, erro) || info.serial.empty()) return {};
    auto it = ind.find("serial:" + normal_serial(info.serial));
    return it == ind.end() ? std::string() : it->second;
  }
  // O CRC do cartucho inteiro, lido aos poucos (um jogo de DS tem até 512 MB). Com o cabeçalho de 512 bytes das cópias
  // antigas do SNES (.smc), também sem ele.
  std::ifstream f(caminho(cam), std::ios::binary);
  if (!f) return {};
  std::vector<uint8_t> b(1 << 16);
  uint32_t todo = 0, sem = 0;
  uint64_t n = 0;
  while (f) {
    f.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()));
    const size_t lidos = static_cast<size_t>(f.gcount());
    if (!lidos) break;
    todo = crc32(b.data(), lidos, todo);
    const size_t pula = n >= 512 ? 0 : std::min<size_t>(lidos, static_cast<size_t>(512 - n));
    sem = crc32(b.data() + pula, lidos - pula, sem);
    n += lidos;
    if (cancelar_) return {};
  }
  char x[16];
  std::snprintf(x, sizeof x, "%08X", todo);
  if (auto it = ind.find(std::string("crc:") + x); it != ind.end()) return it->second;
  if (n % 1024 == 512) {
    std::snprintf(x, sizeof x, "%08X", sem);
    if (auto it = ind.find(std::string("crc:") + x); it != ind.end()) return it->second;
  }
  return {};
}

bool Capas::preparar_indice(const std::string& sis) {
  const std::string arq = juntar(pasta(sis), "libretro-indice.txt");
  if (existe(arq)) return true;
  const rede::Resposta r = pedir(url_dat(sis));
  if (r.codigo == 0) return false;
  // Sem o .dat (404, ou o GitHub fora do ar) grava o índice vazio só se a resposta foi "não existe": tenta de novo depois.
  if (!r.ok() && r.codigo != 404) return false;
  const std::string ind = r.ok() ? indice_do_dat(r.corpo) : std::string();
  criar_pastas(pasta(sis));
  std::string erro;
  gravar_atomico(arq, std::span(reinterpret_cast<const uint8_t*>(ind.data()), ind.size()), erro);
  anotar("capas: índice do %s com %lu nomes", sis.c_str(), static_cast<unsigned long>(std::count(ind.begin(), ind.end(), '\n')));
  return true;
}

bool Capas::preparar_lista(const std::string& sis, const std::string& tipo_, std::vector<std::string>& lista, std::string& erro) {
  const std::string arq = juntar(pasta(sis), "libretro-" + tipo_ + ".txt");
  std::vector<uint8_t> d;
  if (!existe(arq)) {
    std::string repo = repositorio(sis);
    std::replace(repo.begin(), repo.end(), ' ', '_');
    const std::string base = "https://api.github.com/repos/libretro-thumbnails/" + repo + "/git/trees/";
    rede::Resposta r = pedir(base + "master");
    if (r.codigo == 0) return erro = "Sem internet: não deu para baixar a lista de capas.", false;
    rede::Json j;
    if (!r.ok() || !rede::Json::ler(r.corpo, j)) return erro = "O GitHub não mandou a lista de capas (código " + std::to_string(r.codigo) + ").", false;
    std::string sha;
    for (const auto& e : j["tree"].lista())
      if (e["path"].texto() == pasta_tipo(tipo_)) sha = e["sha"].texto();
    if (sha.empty()) return erro = "A Libretro não tem " + pasta_tipo(tipo_) + " deste console.", false;
    r = pedir(base + sha);
    if (r.codigo == 0) return erro = "Sem internet: não deu para baixar a lista de capas.", false;
    if (!r.ok() || !rede::Json::ler(r.corpo, j)) return erro = "O GitHub não mandou a lista de capas (código " + std::to_string(r.codigo) + ").", false;
    std::string s;
    for (const auto& e : j["tree"].lista()) {
      std::string p = e["path"].texto();
      if (p.size() > 4 && p.compare(p.size() - 4, 4, ".png") == 0) s += p.substr(0, p.size() - 4) + "\n";
    }
    criar_pastas(pasta(sis));
    std::string e2;
    gravar_atomico(arq, std::span(reinterpret_cast<const uint8_t*>(s.data()), s.size()), e2);
  }
  if (!ler_arquivo(arq, d, erro)) return false;
  const std::string s(d.begin(), d.end());
  lista.clear();
  for (size_t i = 0; i < s.size();) {
    size_t f = s.find('\n', i);
    if (f == std::string::npos) f = s.size();
    if (f > i) lista.push_back(s.substr(i, f - i));
    i = f + 1;
  }
  return true;
}

bool Capas::baixar_nome(const std::string& sis, const std::string& tipo, const std::string& nome, Imagem& img, bool& sem_internet) {
  const rede::Resposta r = pedir(url_imagem(sis, tipo, nome));
  if (r.codigo == 0) return sem_internet = true, false;
  if (!r.ok()) {
    if (r.codigo != 404) sem_internet = true;   // 403, 429, 5xx: tenta de novo mais tarde, não marca "não achou"
    return false;
  }
  Imagem i;
  if (!ler_imagem(std::vector<uint8_t>(r.corpo.begin(), r.corpo.end()), i)) return false;
  img = caber(i, op_.max_l, op_.max_a, op_.fundo);   // o fundo não aumenta (é desfocado depois)
  return true;
}

bool Capas::baixar(const std::string& sis, const std::string& arq, const std::string& cam, bool forcar, const std::string& tipo, Imagem& img,
                   bool& sem) {
  {
    std::lock_guard g(mu_);
    if (agora() < sem_internet_ate_) return sem = true, false;
    fazendo_ = op_.rotulo + nome_sem_extensao(arq);
  }
  const std::string na_arq = juntar(pasta_img(sis), "nao-achou-" + tipo + ".txt");
  std::map<std::string, std::string> esc, nao;
  {
    std::lock_guard g(mu_);
    esc = ler_tabela(juntar(pasta_img(sis), "escolhas.txt"));
    nao = ler_tabela(na_arq);
  }
  if (!forcar && nao.count(arq)) return false;
  sem = false;
  std::vector<std::string> tentar;
  if (auto it = esc.find(arq); it != esc.end()) {
    tentar.push_back(it->second);
  } else {
    if (preparar_indice(sis)) {
      if (const std::string n = nome_pelo_hash(sis, cam); !n.empty()) tentar.push_back(n);
    }
    const std::string n = nome_sem_extensao(arq);
    if (std::find(tentar.begin(), tentar.end(), n) == tentar.end()) tentar.push_back(n);
  }
  bool achou = false;
  for (const auto& n : tentar)
    if ((achou = baixar_nome(sis, tipo, n, img, sem)) || sem) break;
  // Sem etiquetas: o nome da lista da Libretro que é o mesmo jogo, com a região mais parecida com a do arquivo.
  if (!achou && !sem && !esc.count(arq)) {
    std::vector<std::string> lista;
    std::string erro;
    if (preparar_lista(sis, tipo, lista, erro)) {
      const std::string base = normalizar(sem_etiquetas(nome_sem_extensao(arq)));
      std::vector<std::string> iguais;
      for (const auto& l : lista)
        if (normalizar(sem_etiquetas(l)) == base) iguais.push_back(l);
      const auto melhor = parecidos(nome_sem_extensao(arq), iguais, 1);
      if (!melhor.empty() && std::find(tentar.begin(), tentar.end(), melhor[0]) == tentar.end()) achou = baixar_nome(sis, tipo, melhor[0], img, sem);
    } else if (erro.rfind("Sem internet", 0) == 0) {
      sem = true;
    }
  }
  std::lock_guard g(mu_);
  if (sem) {
    sem_internet_ate_ = agora() + 120;   // sem internet: a lista segue com o quadro do console e tenta daqui a 2 min
    anotar("capas: sem internet (ou o GitHub não respondeu): tenta de novo depois");
    return false;
  }
  nao = ler_tabela(na_arq);
  if (achou) {
    const std::vector<uint8_t> p = png(img);
    criar_pastas(baixadas(sis, tipo));
    std::string erro;
    if (p.empty() || !gravar_atomico(juntar(baixadas(sis, tipo), arq + ".png"), p, erro)) anotar("capas: não gravou a imagem de %s", arq.c_str());
    if (nao.erase(arq)) gravar_tabela(na_arq, nao);
  } else {
    nao[arq] = tentar.empty() ? "-" : tentar[0];
    gravar_tabela(na_arq, nao);
  }
  return achou;
}

void Capas::fazer(const Tarefa& t) {
  const std::string arq = arquivo_de(t.caminho), chave = t.sistema + "/" + arq;
  Imagem img;
  std::vector<uint8_t> bytes;   // o arquivo de onde veio (o fundo pronto é refeito quando ele muda)
  bool achou = achar_no_cartao(t.sistema, arq, img, &bytes);
  if (achou && t.so_baixar) return;
  if (!achou) {
    std::map<std::string, std::string> esc;
    {
      std::lock_guard g(mu_);
      esc = ler_tabela(juntar(pasta_img(t.sistema), "escolhas.txt"));
    }
    const auto it = esc.find(arq);
    if (it == esc.end() || it->second != "-") {   // "-" = a pessoa apagou: fica sem capa
      std::string erro;
      // A já baixada, na ordem dos tipos (a cena antes da tela de título).
      for (const auto& tp : op_.tipos) {
        const std::string b = juntar(baixadas(t.sistema, tp), arq + ".png");
        if (existe(b) && ler_arquivo(b, bytes, erro) && ler_imagem(bytes, img)) {
          achou = true;
          break;
        }
      }
      if (achou && t.so_baixar) return;
      if (!achou && (sozinho_ || t.forcar) && !repositorio(t.sistema).empty()) {
        for (const auto& tp : op_.tipos) {
          bool sem = false;
          if (baixar(t.sistema, arq, t.caminho, t.forcar, tp, img, sem)) {
            achou = true;
            bytes = png(img);   // o mesmo que foi para o cartão
            break;
          }
          if (sem) break;   // sem internet: o próximo tipo também não vem
        }
      }
    }
  }
  if (t.so_baixar) return;
  const auto ainda = [&] {   // a lista ainda quer este (rolando rápido, o escolhido mudou: não perde tempo com o velho)
    std::lock_guard g(mu_);
    auto e = capas_.find(chave);
    return e != capas_.end() && e->second.estado == Estado::Pedida && e->second.ger == t.ger;
  };
  Imagem pronta;
  std::vector<uint8_t> gravar;   // o pronto novo vai para o cartão depois de aparecer na tela
  if (achou && op_.fundo) {
    if (!ainda()) return;
    achou = this->pronto(t.sistema, arq, img, bytes, t.l, t.a, pronta, gravar);
  }
  {
    std::lock_guard g(mu_);
    auto e = capas_.find(chave);
    if (e == capas_.end() || e->second.estado != Estado::Pedida || e->second.ger != t.ger) {
      if (gravar.empty()) return;
    } else {
      e->second.estado = achou ? Estado::Pronta : Estado::Nenhuma;
      if (achou) e->second.base = op_.fundo ? pronta : std::move(img);
      e->second.sem_rede = !achou && agora() < sem_internet_ate_;   // a lista pede de novo quando a internet voltar
    }
  }
  if (!gravar.empty()) gravar_pronto(t.sistema, arq, t.l, t.a, pronta, gravar);
}

// Prompt L (D-591, D-592): o fundo pronto no tamanho da tela. Fica em cenas/prontas-<l>x<a>/<arquivo>.png, com a marca da
// imagem de onde veio em prontas.txt; se a imagem mudou (o dono trocou, outra escolha), é feito de novo. Ler o pronto do cartão
// é mais rápido que fazer de novo (um PNG liso de 1080p tem uns 150 KB a 700 KB). `marca` volta preenchida quando é para gravar.
bool Capas::pronto(const std::string& sis, const std::string& arq, const Imagem& img, const std::vector<uint8_t>& bytes, int l, int a, Imagem& saida,
                   std::vector<uint8_t>& marca) {
  marca.clear();
  if (l <= 0 || a <= 0) return false;
  const std::string dir = juntar(pasta_img(sis), "prontas-" + std::to_string(l) + "x" + std::to_string(a));
  const std::string tab = juntar(dir, "prontas.txt"), arq_p = juntar(dir, arq + ".png");
  char m[24];
  std::snprintf(m, sizeof m, "%016llx", static_cast<unsigned long long>(xxh3(bytes.data(), bytes.size())));
  std::map<std::string, std::string> t;
  {
    std::lock_guard g(mu_);
    t = ler_tabela(tab);
  }
  if (auto it = t.find(arq); it != t.end() && it->second == m && existe(arq_p)) {
    std::vector<uint8_t> d;
    std::string erro;
    if (ler_arquivo(arq_p, d, erro) && ler_imagem(d, saida) && saida.l == l && saida.a == a) return true;
  }
  // DS: a cena da Libretro tem as duas telas, uma em cima da outra; o fundo usa a de cima.
  saida = preparar_fundo(img, l, a, visual::tema(sis).onda & 0xFFFFFF, sis == "nds");
  if (saida.vazia()) return false;
  marca.assign(m, m + 16);
  return true;
}

void Capas::gravar_pronto(const std::string& sis, const std::string& arq, int l, int a, const Imagem& pronta, const std::vector<uint8_t>& marca) {
  const std::string dir = juntar(pasta_img(sis), "prontas-" + std::to_string(l) + "x" + std::to_string(a));
  const std::vector<uint8_t> p = png(pronta);
  criar_pastas(dir);
  std::string erro;
  if (p.empty() || !gravar_atomico(juntar(dir, arq + ".png"), p, erro)) {
    anotar("capas: não gravou o fundo pronto de %s", arq.c_str());
    return;   // fica só na memória
  }
  std::lock_guard g(mu_);
  auto t = ler_tabela(juntar(dir, "prontas.txt"));
  t[arq] = std::string(marca.begin(), marca.end());
  gravar_tabela(juntar(dir, "prontas.txt"), t);
}

void Capas::fazer_parecidos(const Tarefa& t) {
  std::vector<std::string> lista, r;
  std::string erro;
  if (repositorio(t.sistema).empty()) {
    erro = "Este console ainda não tem capas na Libretro.";
  } else if (preparar_lista(t.sistema, tipo_, lista, erro)) {
    r = parecidos(t.busca.empty() ? nome_sem_extensao(t.caminho) : t.busca, lista, 10);
    if (r.empty()) erro = "Nenhum nome parecido na lista da Libretro.";
  } else if (!t.busca.empty()) {
    r.push_back(t.busca);   // sem a lista: tenta o nome como foi digitado
  }
  std::lock_guard g(mu_);
  parecidos_ = std::move(r), parecidos_erro_ = std::move(erro);
  parecidos_ok_ = true;
}

}  // namespace rhemu::app::capas
