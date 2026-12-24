// RH-Emu — um RetroAchievements de mentira para os testes: fala só o que o rcheevos usa (dorequest.php), sem rede.
#pragma once
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "../src/rede/http.hpp"

namespace falso {
using rhemu::rede::Pedido;
using rhemu::rede::Resposta;

struct Site {
  // Uma conta e um jogo. `hash` é o arquivo que o site conhece.
  std::string usuario = "Fulano", senha = "segredo&1", token = "TOKEN-DO-SITE", hash, nome = "Jogo de Teste";
  std::string conquistas;                 // o JSON da lista "Achievements"
  bool fora = false, vencido = false;     // sem internet; token que não vale mais
  std::set<int> ganhas;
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
    if (c.count("h") && c["h"] != "0") problemas.push_back("pediu hardcore em " + c["r"]);
    const std::string r = c["r"];
    if (r == "login2") {
      const bool certo = c["u"] == usuario && (c.count("p") ? c["p"] == senha : c["t"] == token && !vencido);
      if (!certo) return ok(401, c.count("p") ? "{\"Success\":false,\"Status\":401,\"Code\":\"invalid_credentials\",\"Error\":\"Invalid user/password combination. Please try again.\"}"
                                              : "{\"Success\":false,\"Status\":401,\"Code\":\"expired_token\",\"Error\":\"The access token has expired. Please log in again.\"}");
      return ok(200, "{\"Success\":true,\"User\":\"" + usuario + "\",\"Token\":\"" + token + "\",\"Score\":0,\"SoftcoreScore\":10,\"Messages\":0,\"Permissions\":1,\"AccountType\":\"Registered\"}");
    }
    if (r == "systemgames")
      return ok(200, "{\"Success\":true,\"Response\":[" + jogo(1, "Zebra", "00000000000000000000000000000001") + "," + jogo(1234, nome, hash) + "," + jogo(3, "Abelha", "00000000000000000000000000000003") + "]}");
    if (c["t"] != token) return ok(401, "{\"Success\":false,\"Status\":401,\"Code\":\"invalid_credentials\",\"Error\":\"Invalid token\"}");
    if (r == "achievementsets") {
      if (c["m"] != hash) return ok(404, "{\"Success\":false,\"Status\":404,\"Code\":\"not_found\",\"Error\":\"Unknown game\"}");
      return ok(200, "{\"Success\":true,\"GameId\":1234,\"Title\":\"" + nome + "\",\"ConsoleId\":3,\"ImageIconUrl\":\"https://x/1.png\",\"RichPresenceGameId\":1234,"
                     "\"RichPresencePatch\":\"Display:\\r\\nJogando\",\"Sets\":[{\"AchievementSetId\":1,\"GameId\":1234,\"Title\":null,\"Type\":\"core\","
                     "\"ImageIconUrl\":\"https://x/1.png\",\"Achievements\":[" + conquistas + "],\"Leaderboards\":[]}]}");
    }
    if (r == "startsession") {
      std::string l;
      for (const int i : ganhas) l += (l.empty() ? "" : ",") + ("{\"ID\":" + std::to_string(i)) + ",\"When\":1700000000}";
      return ok(200, "{\"Success\":true,\"Unlocks\":[" + l + "],\"HardcoreUnlocks\":[],\"ServerNow\":1700000001}");
    }
    if (r == "awardachievement") {
      ganhas.insert(std::stoi(c["a"]));
      return ok(200, "{\"Success\":true,\"Score\":0,\"SoftcoreScore\":20,\"AchievementID\":" + c["a"] + ",\"AchievementsRemaining\":1}");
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

}  // namespace falso
