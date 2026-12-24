// RH-Emu — HTTP(S) para a nuvem e o RetroAchievements (S7). Só uma interface: no Switch e no PC com libcurl quem responde é
// http_curl.cpp; nos testes, um servidor falso dentro do próprio teste. Cada thread usa o seu objeto.
#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace rhemu::rede {

struct Pedido {
  std::string metodo = "GET";
  std::string url;
  std::vector<std::string> cabecalhos;             // "Nome: valor"
  std::string corpo;
  int limite_s = 60;                               // do pedido inteiro
  const std::atomic<bool>* cancelar = nullptr;     // true no meio = desiste
};

struct Resposta {
  int codigo = 0;                                  // 0 = não houve resposta (sem internet, cancelado...)
  std::string corpo;
  std::string erro;                                // só com codigo 0
  std::vector<std::pair<std::string, std::string>> cabecalhos;   // nomes em minúsculas
  bool ok() const { return codigo >= 200 && codigo < 300; }
  std::string cabecalho(const std::string& nome) const {
    for (const auto& [n, v] : cabecalhos) if (n == nome) return v;
    return {};
  }
};

class Http {
 public:
  virtual ~Http() = default;
  virtual Resposta pedir(const Pedido& p) = 0;
};

// Nulo quando o RH-Emu foi compilado sem libcurl. `agente` = o User-Agent de todos os pedidos. `sem_tls` aceita http://, só
// para o teste com um servidor local.
std::unique_ptr<Http> criar_http(const std::string& agente, bool sem_tls = false);

std::string codificar_url(const std::string& t);                                            // %XX
std::string formulario(const std::vector<std::pair<std::string, std::string>>& campos);     // a=b&c=d

}  // namespace rhemu::rede
