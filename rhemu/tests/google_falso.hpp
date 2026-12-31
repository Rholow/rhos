// RH-Emu — um Google de mentira para os testes: o login por código e o pedaço do Drive v3 que o RH-Emu usa, com as mesmas
// respostas que a documentação do Google descreve. Nenhuma conta de verdade, nenhum pedido sai da máquina.
#pragma once
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "../src/rede/http.hpp"
#include "../src/rede/json.hpp"
#include "../src/rede/md5.hpp"

namespace falso {
using rhemu::rede::Json;
using rhemu::rede::Pedido;
using rhemu::rede::Resposta;

inline std::string decodificar(const std::string& t) {
  std::string r;
  for (size_t i = 0; i < t.size(); i++)
    if (t[i] == '%' && i + 2 < t.size()) r += static_cast<char>(std::stoi(t.substr(i + 1, 2), nullptr, 16)), i += 2;
    else r += t[i] == '+' ? ' ' : t[i];
  return r;
}
inline std::map<std::string, std::string> campos(const std::string& t) {
  std::map<std::string, std::string> r;
  for (size_t i = 0; i < t.size();) {
    const size_t f = std::min(t.find('&', i), t.size()), p = t.find('=', i);
    if (p < f) r[decodificar(t.substr(i, p - i))] = decodificar(t.substr(p + 1, f - p - 1));
    i = f + 1;
  }
  return r;
}

class Google {
 public:
  struct Arquivo { std::string nome, tipo_mime, dados; std::map<std::string, std::string> props; std::vector<std::string> pais; std::string quando; bool lixo = false; };

  // O que os testes ligam e conferem.
  std::string id = "123-abc.apps.googleusercontent.com", segredo = "segredo-de-teste";
  int pendentes = 1, pedir_calma = 0;                  // respostas "ainda não" antes de liberar
  bool recusar = false, sem_internet = false, revogado = false, cheio = false, cair_no_meio = false, sem_permissao = false;
  int por_pagina = 1000;
  std::function<void(const std::string&)> antes_de_responder;   // chamado sem trava, com "GET /caminho"
  std::map<std::string, Arquivo> arquivos;             // por id
  std::vector<std::string> pedidos;                    // "GET /drive/v3/files"
  std::vector<std::string> problemas;                  // o que o Google de verdade recusaria
  int trocas_de_token = 0;
  void vencer_acesso() { const std::lock_guard l(mu_); acesso_ = "-"; }
  std::string achar(const std::string& nome) {
    const std::lock_guard l(mu_);
    for (const auto& [i, a] : arquivos) if (a.nome == nome && !a.lixo) return i;
    return "";
  }
  size_t contar(const std::string& pedido) {
    const std::lock_guard l(mu_);
    size_t n = 0;
    for (const auto& p : pedidos) n += p == pedido;
    return n;
  }

  Resposta responder(const Pedido& p) {
    const size_t h = p.url.find('/', 8), q = p.url.find('?');
    if (antes_de_responder) antes_de_responder(p.metodo + " " + p.url.substr(h, q == std::string::npos ? q : q - h));
    const std::lock_guard l(mu_);
    const std::string casa = p.url.substr(0, h), cam = p.url.substr(h, q == std::string::npos ? q : q - h);
    const auto consulta = q == std::string::npos ? std::map<std::string, std::string>{} : campos(p.url.substr(q + 1));
    pedidos.push_back(p.metodo + " " + cam);
    if (p.cancelar && p.cancelar->load()) return falha("cancelado");
    if (sem_internet) return falha("sem internet");
    if (p.url.rfind("https://", 0) != 0) problemas.push_back("sem TLS: " + p.url);
    return casa == "https://oauth2.googleapis.com" ? conta(p, cam) : drive(p, cam, consulta);
  }

 private:
  static Resposta falha(const std::string& e) { Resposta r; r.erro = e; return r; }
  static Resposta r_(int c, const std::string& t) { Resposta r; r.codigo = c, r.corpo = t; return r; }
  static Resposta erro(int c, const std::string& motivo) {
    return r_(c, "{\"error\":{\"code\":" + std::to_string(c) + ",\"message\":\"x\",\"errors\":[{\"domain\":\"usageLimits\",\"reason\":\"" + motivo + "\"}]}}");
  }

  Resposta conta(const Pedido& p, const std::string& cam) {
    auto f = campos(p.corpo);
    if (p.metodo != "POST") problemas.push_back("conta sem POST");
    if (cam == "/revoke") { revogado = f["token"] == "renovar-1"; return r_(200, "{}"); }
    if (f["client_id"] != id) return r_(401, R"({"error":"invalid_client"})");
    if (cam == "/device/code") {
      if (f["scope"] != "https://www.googleapis.com/auth/drive.file") problemas.push_back("escopo: " + f["scope"]);
      return r_(200, R"({"device_code":"aparelho-1","user_code":"GQVQ-JKEC","verification_url":"https://www.google.com/device","expires_in":1800,"interval":1})");
    }
    if (f["client_secret"] != segredo) return r_(401, R"({"error":"invalid_client"})");
    if (f["grant_type"] == "refresh_token") {
      if (revogado || f["refresh_token"] != "renovar-1") return r_(400, R"({"error":"invalid_grant","error_description":"Token has been expired or revoked."})");
      acesso_ = "acesso-" + std::to_string(++trocas_de_token);
      return r_(200, "{\"access_token\":\"" + acesso_ + "\",\"expires_in\":3599,\"token_type\":\"Bearer\"}");
    }
    if (f["grant_type"] != "urn:ietf:params:oauth:grant-type:device_code" || f["device_code"] != "aparelho-1") return r_(400, R"({"error":"invalid_grant"})");
    if (recusar) return r_(403, R"({"error":"access_denied"})");
    if (pedir_calma-- > 0) return r_(403, R"({"error":"slow_down"})");
    if (pendentes-- > 0) return r_(428, R"({"error":"authorization_pending"})");
    revogado = false;
    acesso_ = "acesso-0";
    return r_(200, std::string(R"({"access_token":"acesso-0","expires_in":3599,"refresh_token":"renovar-1","token_type":"Bearer","scope":")") + (sem_permissao ? "openid" : "https://www.googleapis.com/auth/drive.file") + "\"}");
  }

  std::string json_de(const std::string& i) const {
    const Arquivo& a = arquivos.at(i);
    using rhemu::rede::aspas;
    std::string p;
    for (const auto& [n, v] : a.props) p += (p.empty() ? "" : ",") + aspas(n) + ":" + aspas(v);
    std::string t = "{\"id\":" + aspas(i) + ",\"name\":" + aspas(a.nome) + ",\"mimeType\":" + aspas(a.tipo_mime) + ",\"modifiedTime\":\"" + a.quando + "\",\"appProperties\":{" + p + "}";
    if (a.tipo_mime.find("folder") == std::string::npos)
      t += ",\"size\":\"" + std::to_string(a.dados.size()) + "\",\"md5Checksum\":\"" + md5(a.dados) + "\"";
    return t + "}";
  }
  static std::string md5(const std::string& d) { return rhemu::rede::md5({reinterpret_cast<const uint8_t*>(d.data()), d.size()}); }
  std::string agora() {
    char b[40];
    std::snprintf(b, sizeof b, "2026-12-24T%02d:%02d:%02d.000Z", relogio_ / 3600 % 24, relogio_ / 60 % 60, relogio_ % 60);
    relogio_ += 60;
    return b;
  }
  void meta(Arquivo& a, const std::string& t) {
    Json j;
    if (!Json::ler(t, j)) return problemas.push_back("JSON ruim: " + t);
    if (!j["name"].texto().empty()) a.nome = j["name"].texto();
    if (!j["mimeType"].texto().empty()) a.tipo_mime = j["mimeType"].texto();
    for (const Json& x : j["parents"].lista()) a.pais.push_back(x.texto());
    for (const auto& [n, v] : j["appProperties"].campos()) {
      a.props[n] = v.texto();
      if (n.size() + v.texto().size() > 124) problemas.push_back("propriedade longa: " + n);
    }
    for (const auto& x : a.pais) if (!arquivos.count(x)) problemas.push_back("pasta que não existe: " + x);
  }

  Resposta drive(const Pedido& p, const std::string& cam, std::map<std::string, std::string> q) {
    std::string aut, tipo;
    for (const auto& h : p.cabecalhos) {
      if (h.rfind("Authorization: Bearer ", 0) == 0) aut = h.substr(22);
      if (h.rfind("Content-Type: ", 0) == 0) tipo = h.substr(14);
    }
    if (aut.empty() || aut != acesso_) return erro(401, "authError");
    if (cam == "/drive/v3/files" && p.metodo == "GET") {
      if (q["q"].find("trashed=false") == std::string::npos || q["q"].find("key='rhemu'") == std::string::npos) problemas.push_back("consulta: " + q["q"]);
      std::string t;
      int n = 0, de = q["pageToken"].empty() ? 0 : std::stoi(q["pageToken"]), k = 0;
      for (const auto& [i, a] : arquivos) {
        if (a.lixo || a.props.count("rhemu") == 0 || k++ < de) continue;
        if (n == por_pagina) return r_(200, "{\"nextPageToken\":\"" + std::to_string(de + n) + "\",\"files\":[" + t + "]}");
        t += (n++ ? "," : "") + json_de(i);
      }
      return r_(200, "{\"files\":[" + t + "]}");
    }
    if (cam == "/drive/v3/files" && p.metodo == "POST") {
      Arquivo a;
      a.quando = agora();
      meta(a, p.corpo);
      const std::string i = "id" + std::to_string(++conta_);
      arquivos[i] = a;
      return r_(200, json_de(i));
    }
    if (cam.rfind("/drive/v3/files/", 0) == 0 && p.metodo == "GET" && q["alt"] == "media") {
      const auto i = arquivos.find(cam.substr(16));
      if (i == arquivos.end()) return erro(404, "notFound");
      return r_(200, cair_no_meio ? i->second.dados.substr(0, i->second.dados.size() / 2) : i->second.dados);
    }
    if (cam.rfind("/drive/v3/files/", 0) == 0 && p.metodo == "PATCH") {   // Prompt N: para a lixeira
      const auto i = arquivos.find(cam.substr(16));
      if (i == arquivos.end() || i->second.lixo) return erro(404, "notFound");
      Json j;
      if (!Json::ler(p.corpo, j) || j["trashed"].tipo() != Json::Logico) problemas.push_back("PATCH sem trashed: " + p.corpo);
      else i->second.lixo = j["trashed"].logico();
      return r_(200, "{\"id\":\"" + i->first + "\"}");
    }
    if (cam.rfind("/upload/drive/v3/files", 0) == 0) {
      if (cheio) return erro(403, "storageQuotaExceeded");
      const std::string i = cam.size() > 23 ? cam.substr(23) : "";
      if (p.metodo != (i.empty() ? "POST" : "PATCH") && p.metodo != "PUT") problemas.push_back("envio com " + p.metodo);
      if (!i.empty() && p.metodo != "PUT" && (!arquivos.count(i) || arquivos[i].lixo)) return erro(404, "notFound");
      if (q["uploadType"] == "resumable") {
        meio_ = i, meio_meta_ = p.corpo;
        Resposta r = r_(200, "");
        r.cabecalhos.emplace_back("location", "https://www.googleapis.com/upload/drive/v3/files?upload_id=xa1&uploadType=continua");
        return r;
      }
      if (q["uploadType"] == "continua") return guardar(meio_, meio_meta_, p.corpo);
      const size_t b = tipo.find("boundary=");
      if (tipo.rfind("multipart/related", 0) != 0 || b == std::string::npos || p.corpo.size() > (5u << 20) + 2000) return erro(400, "badRequest");
      const std::string risca = "--" + tipo.substr(b + 9);
      const size_t m = p.corpo.find("\r\n\r\n") + 4, fm = p.corpo.find("\r\n" + risca, m), d = p.corpo.find("\r\n\r\n", fm) + 4;
      return guardar(i, p.corpo.substr(m, fm - m), p.corpo.substr(d, p.corpo.size() - d - risca.size() - 6));
    }
    return erro(404, "notFound");
  }
  Resposta guardar(std::string i, const std::string& m, const std::string& d) {
    if (i.empty()) i = "id" + std::to_string(++conta_);
    Arquivo& a = arquivos[i];
    meta(a, m);
    a.dados = d, a.quando = agora();
    return r_(200, json_de(i));
  }

  std::mutex mu_;
  std::string acesso_ = "-", meio_, meio_meta_;
  int conta_ = 0, relogio_ = 36000;
};

class HttpFalso final : public rhemu::rede::Http {
 public:
  explicit HttpFalso(Google& g) : g_(g) {}
  Resposta pedir(const Pedido& p) override { return g_.responder(p); }
 private:
  Google& g_;
};

}  // namespace falso
