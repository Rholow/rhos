#include "fila.hpp"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <filesystem>
#include <span>

#include "../rede/json.hpp"
#include "rhemu/util.hpp"

namespace rhemu::conquistas {

namespace fs = std::filesystem;

namespace {
fs::path p8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string nome(const std::string& s) {
  const auto u = p8(s).filename().u8string();
  return std::string(u.begin(), u.end());
}
}  // namespace

bool mesmo_usuario(const std::string& a, const std::string& b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}

Fila::Fila(std::string pasta) : pasta_(std::move(pasta)), arq_(juntar(pasta_, "fila.json")) {}

size_t Fila::de(const std::string& u) const {
  return static_cast<size_t>(std::count_if(v_.begin(), v_.end(), [&](const Desbloqueio& d) { return mesmo_usuario(d.usuario, u); }));
}

std::string Fila::texto(const std::vector<Desbloqueio>& v) {
  std::string t = "{\"versao\":1,\"fila\":[\n";
  for (size_t i = 0; i < v.size(); i++) {
    const Desbloqueio& d = v[i];
    t += "{\"usuario\":" + rede::aspas(d.usuario) + ",\"jogo\":" + std::to_string(d.jogo) + ",\"hash\":" + rede::aspas(d.hash) +
         ",\"conquista\":" + std::to_string(d.conquista) + ",\"modo\":" + rede::aspas(d.modo) + ",\"quando\":" + std::to_string(d.quando) + "}" +
         (i + 1 < v.size() ? ",\n" : "\n");
  }
  return t + "]}\n";
}

bool Fila::ler(const std::string& t, std::vector<Desbloqueio>& v) {
  v.clear();
  rede::Json j;
  if (!rede::Json::ler(t, j) || j.tipo() != rede::Json::Objeto || j["versao"].numero() != 1 || j["fila"].tipo() != rede::Json::Lista) return false;
  const auto inteiro = [](const rede::Json& x, double max) {
    const double n = x.numero(-1);
    return x.tipo() == rede::Json::Numero && n >= 1 && n <= max && n == static_cast<double>(static_cast<int64_t>(n));
  };
  for (const rede::Json& i : j["fila"].lista()) {
    const std::string& h = i["hash"].texto();
    const bool hex = h.size() == 32 && std::all_of(h.begin(), h.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
    if (i["usuario"].texto().empty() || !hex || !inteiro(i["jogo"], 4294967295.0) || !inteiro(i["conquista"], 4294967295.0) ||
        i["modo"].texto() != "normal" || !inteiro(i["quando"], 253402300799.0))
      return false;
    Desbloqueio d;
    d.usuario = i["usuario"].texto(), d.hash = h, d.modo = "normal";
    d.jogo = static_cast<uint32_t>(i["jogo"].numero()), d.conquista = static_cast<uint32_t>(i["conquista"].numero());
    d.quando = static_cast<int64_t>(i["quando"].numero());
    d.esperou = true;
    v.push_back(std::move(d));
  }
  return true;
}

void Fila::carregar(std::vector<std::string>& log) {
  v_.clear();
  const auto tentar = [&](const std::string& c, std::vector<Desbloqueio>& v) {
    std::vector<uint8_t> d;
    std::string erro;
    return existe(c) && ler_arquivo(c, d, erro) && ler(std::string(d.begin(), d.end()), v);
  };
  if (!existe(arq_)) {
    // No Switch a troca é em dois passos (util.cpp): se o console desligou entre eles, o ".tmp" já está inteiro e é o mais novo.
    std::vector<Desbloqueio> v;
    for (const char* e : {".tmp", ".old"})
      if (tentar(arq_ + e, v)) {
        v_ = std::move(v);
        log.push_back(std::string("Conquistas: a fila foi lida do ") + e + " (o console desligou no meio de uma gravação).");
        std::string erro;
        if (!gravar(erro)) log.push_back("Conquistas: " + erro);
        return;
      }
    return;
  }
  if (tentar(arq_, v_)) {
    if (!v_.empty()) log.push_back("Conquistas: " + std::to_string(v_.size()) + " guardada(s) no cartão esperando envio.");
    return;
  }
  // Estragado: fica de lado, com a hora no nome, e a fila começa vazia.
  v_.clear();
  char b[32];
  const std::time_t t = std::time(nullptr);
  std::tm u{};
#if defined(_WIN32)
  gmtime_s(&u, &t);
#else
  gmtime_r(&t, &u);
#endif
  std::strftime(b, sizeof b, "%Y%m%d-%H%M%S", &u);
  std::string lado = juntar(pasta_, std::string("fila-estragada-") + b + ".json");
  for (int n = 2; existe(lado); n++) lado = juntar(pasta_, std::string("fila-estragada-") + b + "-" + std::to_string(n) + ".json");
  std::error_code ec;
  fs::rename(p8(arq_), p8(lado), ec);
  log.push_back("Conquistas: a fila do cartão estava estragada; ficou de lado em conquistas/" + nome(lado) +
                (ec ? " (não deu para trocar o nome: " + ec.message() + ")" : "") + " e começa vazia.");
  if (ec) fs::remove(p8(arq_), ec);
}

bool Fila::adicionar(const Desbloqueio& d) {
  for (Desbloqueio& x : v_)
    if (x.conquista == d.conquista && mesmo_usuario(x.usuario, d.usuario)) {
      x.quando = std::min(x.quando, d.quando);
      return false;
    }
  v_.push_back(d);
  return true;
}

void Fila::tirar(const std::string& u, uint32_t c) {
  std::erase_if(v_, [&](const Desbloqueio& d) { return d.conquista == c && mesmo_usuario(d.usuario, u); });
}

bool Fila::gravar(std::string& erro) {
  if (v_.empty() && !existe(arq_)) return true;
  const std::string t = texto(v_);
  return gravar_atomico(arq_, std::span(reinterpret_cast<const uint8_t*>(t.data()), t.size()), erro);
}

}  // namespace rhemu::conquistas
