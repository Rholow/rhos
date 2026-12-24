// RH-Emu — HTTP com a libcurl: no Switch, a do devkitPro, com o TLS do próprio console (que confere os certificados).
#include "http.hpp"

#include <mutex>

#ifdef RHEMU_COM_CURL
#include <curl/curl.h>
#endif

namespace rhemu::rede {

std::string codificar_url(const std::string& t) {
  static const char h[] = "0123456789ABCDEF";
  std::string r;
  for (const char c : t) {
    const auto b = static_cast<unsigned char>(c);
    if ((b >= '0' && b <= '9') || (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || b == '-' || b == '_' || b == '.' || b == '~') r += c;
    else r += '%', r += h[b >> 4], r += h[b & 15];
  }
  return r;
}

std::string formulario(const std::vector<std::pair<std::string, std::string>>& campos) {
  std::string r;
  for (const auto& [n, v] : campos) r += (r.empty() ? "" : "&") + codificar_url(n) + "=" + codificar_url(v);
  return r;
}

#ifdef RHEMU_COM_CURL
namespace {
constexpr size_t kMaximo = 64u << 20;   // nenhuma resposta nossa chega perto disso

class HttpCurl final : public Http {
 public:
  HttpCurl(std::string agente, bool sem_tls) : agente_(std::move(agente)), sem_tls_(sem_tls) {
    static std::once_flag uma;
    std::call_once(uma, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
    c_ = curl_easy_init();
  }
  ~HttpCurl() override { if (c_) curl_easy_cleanup(c_); }
  HttpCurl(const HttpCurl&) = delete;
  HttpCurl& operator=(const HttpCurl&) = delete;

  Resposta pedir(const Pedido& p) override {
    Resposta r;
    if (!c_) { r.erro = "a rede não abriu"; return r; }
    curl_easy_reset(c_);   // guarda as conexões abertas: o próximo pedido ao mesmo servidor não refaz o TLS
    const auto por = [&](auto o, auto v) { curl_easy_setopt(c_, o, v); };
    por(CURLOPT_URL, p.url.c_str());
    por(CURLOPT_USERAGENT, agente_.c_str());
    por(CURLOPT_NOSIGNAL, 1L);
    por(CURLOPT_CONNECTTIMEOUT, 10L);
    por(CURLOPT_TIMEOUT, static_cast<long>(p.limite_s));
    por(CURLOPT_LOW_SPEED_LIMIT, 1L), por(CURLOPT_LOW_SPEED_TIME, 20L);
    por(CURLOPT_FOLLOWLOCATION, 1L), por(CURLOPT_MAXREDIRS, 4L);
#if LIBCURL_VERSION_NUM >= 0x075500
    por(CURLOPT_PROTOCOLS_STR, sem_tls_ ? "http,https" : "https"), por(CURLOPT_REDIR_PROTOCOLS_STR, sem_tls_ ? "http,https" : "https");
#else
    const long protocolos = CURLPROTO_HTTPS | (sem_tls_ ? CURLPROTO_HTTP : 0);
    por(CURLOPT_PROTOCOLS, protocolos), por(CURLOPT_REDIR_PROTOCOLS, protocolos);
#endif
    curl_slist* cab = nullptr;
    for (const std::string& h : p.cabecalhos) cab = curl_slist_append(cab, h.c_str());
    cab = curl_slist_append(cab, "Expect:");   // sem esperar o "100 Continue"
    por(CURLOPT_HTTPHEADER, cab);
    if (p.metodo == "POST") por(CURLOPT_POST, 1L);
    if (p.metodo != "GET") {
      por(CURLOPT_CUSTOMREQUEST, p.metodo.c_str());
      por(CURLOPT_POSTFIELDS, p.corpo.data());
      por(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(p.corpo.size()));
    }
    por(CURLOPT_WRITEFUNCTION, +[](char* d, size_t t, size_t n, void* q) -> size_t {
      auto& s = static_cast<Resposta*>(q)->corpo;
      if (s.size() + t * n > kMaximo) return 0;
      s.append(d, t * n);
      return t * n;
    });
    por(CURLOPT_WRITEDATA, &r);
    por(CURLOPT_HEADERFUNCTION, +[](char* d, size_t t, size_t n, void* q) -> size_t {
      std::string l(d, t * n), nome;
      auto& v = static_cast<Resposta*>(q)->cabecalhos;
      if (l.rfind("HTTP/", 0) == 0) v.clear();   // depois de um redirecionamento valem os da última resposta
      const size_t p2 = l.find(':');
      if (p2 == std::string::npos) return t * n;
      for (size_t k = 0; k < p2; k++) nome += static_cast<char>(l[k] >= 'A' && l[k] <= 'Z' ? l[k] + 32 : l[k]);
      size_t a = p2 + 1, b = l.size();
      while (a < b && l[a] == ' ') a++;
      while (b > a && (l[b - 1] == '\r' || l[b - 1] == '\n' || l[b - 1] == ' ')) b--;
      v.emplace_back(nome, l.substr(a, b - a));
      return t * n;
    });
    por(CURLOPT_HEADERDATA, &r);
    if (p.cancelar) {
      por(CURLOPT_NOPROGRESS, 0L);
      por(CURLOPT_XFERINFOFUNCTION, +[](void* q, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
        return static_cast<const std::atomic<bool>*>(q)->load() ? 1 : 0;
      });
      por(CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(p.cancelar));
    }
    const CURLcode e = curl_easy_perform(c_);
    curl_slist_free_all(cab);
    if (e != CURLE_OK) {
      r = Resposta();
      r.erro = e == CURLE_ABORTED_BY_CALLBACK ? "cancelado"
               : e == CURLE_PEER_FAILED_VERIFICATION || e == CURLE_SSL_CONNECT_ERROR ? "a conexão segura falhou: confira a data e a hora do console"
               : e == CURLE_OPERATION_TIMEDOUT ? "a internet demorou demais para responder"
                                               : "sem internet";
      return r;
    }
    long codigo = 0;
    curl_easy_getinfo(c_, CURLINFO_RESPONSE_CODE, &codigo);
    r.codigo = static_cast<int>(codigo);
    return r;
  }

 private:
  std::string agente_;
  bool sem_tls_;
  CURL* c_ = nullptr;
};
}  // namespace

std::unique_ptr<Http> criar_http(const std::string& agente, bool sem_tls) { return std::make_unique<HttpCurl>(agente, sem_tls); }
#else
std::unique_ptr<Http> criar_http(const std::string&, bool) { return nullptr; }
#endif

}  // namespace rhemu::rede
