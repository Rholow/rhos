// RH-Emu — um RetroAchievements de mentira para os testes: fala só o que o rcheevos usa (dorequest.php), sem rede.
#pragma once
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "../src/rede/http.hpp"
#include "../src/rede/md5.hpp"
#include <ctime>

namespace falso {
using rhemu::rede::Pedido;
using rhemu::rede::Resposta;

struct Site {
  // Uma conta e um jogo. `hash` é o arquivo que o site conhece.
  std::string usuario = "Fulano", senha = "segredo&1", token = "TOKEN-DO-SITE", hash, nome = "Jogo de Teste";
  std::string conquistas;                 // o JSON da lista "Achievements"
  bool fora = false, vencido = false;     // sem internet; token que não vale mais
  bool ocupado = false;                   // 503 sem corpo, como o site em manutenção
  bool nao_confirmada = false;            // Prompt R: a conta sem o e-mail confirmado (o login2 responde 403 access_denied)
  std::string usuario2 = "Beltrano", senha2 = "outra", token2 = "TOKEN-DA-OUTRA";   // uma segunda conta
  std::set<int> ganhas;                   // as da primeira conta
  std::set<int> ganhas2;                  // as da segunda
  std::set<int> sumidas;                  // conquistas que não existem mais no site (404)
  std::map<int, int> envios;              // quantos awardachievement cada conquista recebeu (as duas contas)
  std::map<int, long long> horas;         // a hora que o site gravou para cada uma (agora - o)
  std::vector<std::map<std::string, std::string>> pedidos;
  std::vector<std::string> problemas;
  std::mutex mu;

  int quantos(const std::string& r) {
    std::lock_guard t(mu);
    int n = 0;
    for (const auto& p : pedidos) n += p.at("r") == r;
    return n;
  }
  static std::string conquista(int id, const std::string& titulo, const std::string& quando, int pontos) {
    return "{\"ID\":" + std::to_string(id) + ",\"Title\":\"" + titulo + "\",\"Description\":\"Descri\u00e7\u00e3o de " + titulo + "\",\"Flags\":3,\"Points\":" +
           std::to_string(pontos) + ",\"MemAddr\":\"" + quando + "\",\"Author\":\"A\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":1}";
  }

  Resposta responder(const Pedido& p) {
    std::lock_guard t(mu);
    if (fora) return {0, "", "sem internet", {}};
    if (p.url.rfind("https://retroachievements.org/dorequest.php", 0) != 0) problemas.push_back("endereço: " + p.url);
    if (p.metodo != "POST" || p.url.find('?') != std::string::npos) problemas.push_back("dados fora do corpo");
    std::map<std::string, std::string> c;
    for (size_t i = 0; i < p.corpo.size();) {
      const size_t f = std::min(p.corpo.find('&', i), p.corpo.size()), g = p.corpo.find('=', i);
      std::string v;
      for (size_t k = g + 1; k < f; k++)
        if (p.corpo[k] == '%') v += static_cast<char>(std::stoi(p.corpo.substr(k + 1, 2), nullptr, 16)), k += 2;
        else v += p.corpo[k] == '+' ? ' ' : p.corpo[k];
      c[p.corpo.substr(i, g - i)] = v;
      i = f + 1;
    }
    pedidos.push_back(c);
    if (ocupado) return ok(503, "");
    if (c.count("h") && c["h"] != "0") problemas.push_back("pediu hardcore em " + c["r"]);
    const std::string r = c["r"];
    const bool dois = c["u"] == usuario2;
    const std::string& tk = dois ? token2 : token;
    if (r == "login2") {
      const bool certo = (c["u"] == usuario && (c.count("p") ? c["p"] == senha : c["t"] == token && !vencido)) ||
                         (dois && (c.count("p") ? c["p"] == senha2 : c["t"] == token2));
      if (!certo) return ok(401, c.count("p") ? "{\"Success\":false,\"Status\":401,\"Code\":\"invalid_credentials\",\"Error\":\"Invalid user/password combination. Please try again.\"}"
                                              : "{\"Success\":false,\"Status\":401,\"Code\":\"expired_token\",\"Error\":\"The access token has expired. Please log in again.\"}");
      // Como o RAWeb (LoginAction): a senha certa de uma conta que ainda não confirmou o e-mail.
      if (nao_confirmada)
        return ok(403, "{\"Success\":false,\"Status\":403,\"Code\":\"access_denied\",\"Error\":\"Access denied. Please verify your email address.\"}");
      return ok(200, "{\"Success\":true,\"User\":\"" + c["u"] + "\",\"Token\":\"" + tk + "\",\"Score\":0,\"SoftcoreScore\":10,\"Messages\":0,\"Permissions\":1,\"AccountType\":\"Registered\"}");
    }
    if (r == "systemgames")
      return ok(200, "{\"Success\":true,\"Response\":[" + jogo(1, "Zebra", "00000000000000000000000000000001") + "," + jogo(1234, nome, hash) + "," + jogo(3, "Abelha", "00000000000000000000000000000003") + "]}");
    if (c["t"] != tk || (vencido && !dois)) return ok(401, "{\"Success\":false,\"Status\":401,\"Code\":\"invalid_credentials\",\"Error\":\"Invalid token\"}");
    if (r == "achievementsets") {
      if (c["m"] != hash) return ok(404, "{\"Success\":false,\"Status\":404,\"Code\":\"not_found\",\"Error\":\"Unknown game\"}");
      return ok(200, "{\"Success\":true,\"GameId\":1234,\"Title\":\"" + nome + "\",\"ConsoleId\":3,\"ImageIconUrl\":\"https://x/1.png\",\"RichPresenceGameId\":1234,"
                     "\"RichPresencePatch\":\"Display:\\r\\nJogando\",\"Sets\":[{\"AchievementSetId\":1,\"GameId\":1234,\"Title\":null,\"Type\":\"core\","
                     "\"ImageIconUrl\":\"https://x/1.png\",\"Achievements\":[" + conquistas + "],\"Leaderboards\":[]}]}");
    }
    if (r == "startsession") {
      std::string l;
      for (const int i : dois ? ganhas2 : ganhas) l += (l.empty() ? "" : ",") + ("{\"ID\":" + std::to_string(i)) + ",\"When\":1700000000}";
      return ok(200, "{\"Success\":true,\"Unlocks\":[" + l + "],\"HardcoreUnlocks\":[],\"ServerNow\":1700000001}");
    }
    if (r == "awardachievement") {
      // A assinatura do site (RAWeb, AwardAchievementAction): md5(a + u + h), ou md5(a + u + h + a + o) com "o".
      const std::string a = c["a"], o = c.count("o") ? c["o"] : "", base = a + c["u"] + c["h"] + (o.empty() ? "" : a + o);
      if (c["v"] != rhemu::rede::md5(std::span(reinterpret_cast<const uint8_t*>(base.data()), base.size()))) problemas.push_back("assinatura errada da conquista " + a);
      if (!o.empty() && std::stoll(o) > 14 * 24 * 3600) problemas.push_back("o maior que 14 dias");
      const int id = std::stoi(a);
      envios[id]++;
      if (sumidas.count(id)) return ok(404, "{\"Success\":false,\"Status\":404,\"Code\":\"not_found\",\"Error\":\"Unknown achievement.\"}");
      auto& g = dois ? ganhas2 : ganhas;
      if (g.count(id))
        return ok(200, "{\"Success\":false,\"AchievementID\":" + a + ",\"AchievementsRemaining\":1,\"Score\":0,\"SoftcoreScore\":20,\"Error\":\"User already has this achievement unlocked.\"}");
      g.insert(id);
      horas[id] = static_cast<long long>(std::time(nullptr)) - (o.empty() ? 0 : std::stoll(o));
      return ok(200, "{\"Success\":true,\"Score\":0,\"SoftcoreScore\":20,\"AchievementID\":" + a + ",\"AchievementsRemaining\":1}");
    }
    if (r == "ping") return ok(200, "{\"Success\":true}");
    problemas.push_back("pedido desconhecido: " + r);
    return ok(404, "{\"Success\":false,\"Error\":\"?\"}");
  }

 private:
  static Resposta ok(int n, const std::string& t) { return {n, t, "", {}}; }
  static std::string jogo(int id, const std::string& n, const std::string& h) {
    return "{\"ID\":" + std::to_string(id) + ",\"Title\":\"" + n + "\",\"ImageIcon\":\"/Images/1.png\",\"ImageUrl\":\"https://x/1.png\",\"NumAchievements\":3,"
           "\"NumLeaderboards\":0,\"Points\":5,\"SupportedHashes\":[\"" + h + "\"],\"UnsupportedHashes\":[]}";
  }
};

class HttpSite final : public rhemu::rede::Http {
 public:
  explicit HttpSite(Site& s) : s_(s) {}
  Resposta pedir(const Pedido& p) override { return s_.responder(p); }
 private:
  Site& s_;
};

// Prompt V (D-463): o GitHub da Libretro de mentira, para as capas: os arquivos do raw.githubusercontent.com (as imagens e os
// .dat) e as árvores do api.github.com, cada um pelo endereço inteiro. O resto é 404, como no GitHub.
struct Libretro {
  std::map<std::string, std::string> arquivos;   // endereço -> corpo
  bool fora = false;                              // sem internet
  std::vector<std::string> pedidos;
  std::vector<std::string> problemas;
  std::mutex mu;

  Resposta responder(const Pedido& p) {
    std::lock_guard t(mu);
    if (fora) return {0, "", "sem internet", {}};   // nem chegou ao site: não conta como pedido
    pedidos.push_back(p.url);
    if (p.metodo != "GET") problemas.push_back("método " + p.metodo + ": " + p.url);
    if (p.url.rfind("https://raw.githubusercontent.com/libretro", 0) != 0 && p.url.rfind("https://api.github.com/repos/libretro-thumbnails/", 0) != 0)
      problemas.push_back("endereço de fora da Libretro: " + p.url);
    auto it = arquivos.find(p.url);
    if (it == arquivos.end()) return {404, "404: Not Found", "", {}};
    return {200, it->second, "", {}};
  }
  int quantos(const std::string& comeco) {
    std::lock_guard t(mu);
    int n = 0;
    for (const auto& u : pedidos) n += u.rfind(comeco, 0) == 0;
    return n;
  }
};

class HttpLibretro final : public rhemu::rede::Http {
 public:
  explicit HttpLibretro(Libretro& s) : s_(s) {}
  Resposta pedir(const Pedido& p) override { return s_.responder(p); }
 private:
  Libretro& s_;
};

}  // namespace falso
