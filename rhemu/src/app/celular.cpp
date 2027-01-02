#include "celular.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <random>

#if !defined(_WIN32)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#if defined(__SWITCH__)
extern "C" void randomGet(void* buf, size_t len);   // libnx (switch/kernel/random.h)
#endif

namespace rhemu::app::celular {

namespace {
constexpr size_t kMaxPedido = 8 * 1024;
constexpr auto kPrazo = std::chrono::seconds(10);

std::string html_escapar(const std::string& t) {
  std::string s;
  for (char c : t) {
    if (c == '<') s += "&lt;";
    else if (c == '>') s += "&gt;";
    else if (c == '&') s += "&amp;";
    else if (c == '"') s += "&quot;";
    else s += c;
  }
  return s;
}

const char* const kEstilo =
    "<meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<style>body{font-family:sans-serif;background:#141922;color:#e8ecf2;margin:0;padding:20px;max-width:480px}"
    "h1{font-size:22px}label{display:block;margin:16px 0 4px}input{width:100%;box-sizing:border-box;font-size:18px;padding:10px;"
    "border-radius:8px;border:1px solid #3d8bfd;background:#1d2430;color:#fff}button{margin-top:22px;width:100%;font-size:20px;"
    "padding:12px;border:0;border-radius:8px;background:#3d8bfd;color:#fff}p{color:#aab3c0;line-height:1.4}</style>";
}  // namespace

void apagar_texto(std::string& t) {
  volatile char* p = t.data();
  for (size_t i = 0; i < t.size(); i++) p[i] = 0;
  t.clear();
}

bool endereco_local(uint32_t ip, bool aceitar_127) {
  if (aceitar_127 && (ip >> 24) == 127) return true;
  return (ip >> 24) == 10 || (ip >> 20) == ((172u << 4) | 1u) || (ip >> 16) == ((192u << 8) | 168u);
}

std::string sortear_codigo() {
  uint32_t v = 0;
#if defined(__SWITCH__)
  randomGet(&v, sizeof v);
#else
  std::random_device d;
  v = d();
#endif
  std::string c = std::to_string(v % 1000000);
  return std::string(6 - c.size(), '0') + c;
}

std::string pagina_formulario() {
  return std::string("<!doctype html><html lang=\"pt-BR\"><head><title>RH-Emu: entrar no RetroAchievements</title>") + kEstilo +
         "</head><body><h1>Entrar no RetroAchievements</h1>"
         "<p>Para as conquistas do RH-Emu. Use o nome de usuário e a senha da sua conta do retroachievements.org. "
         "O RH-Emu guarda só a autorização do site, nunca a senha.</p>"
         "<form method=\"post\" action=\"/entrar\">"
         "<label for=\"u\">Usuário (o nome da conta, não o e-mail)</label>"
         "<input id=\"u\" name=\"usuario\" autocomplete=\"username\" autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\" maxlength=\"40\" required>"
         "<label for=\"s\">Senha</label>"
         "<input id=\"s\" name=\"senha\" type=\"password\" autocomplete=\"current-password\" maxlength=\"200\" required>"
         "<label for=\"c\">Código (os 6 números da tela do console)</label>"
         "<input id=\"c\" name=\"codigo\" inputmode=\"numeric\" pattern=\"[0-9]*\" maxlength=\"6\" autocomplete=\"off\" required>"
         "<button type=\"submit\">Entrar</button></form>"
         "<p>Só funciona com o celular na mesma rede Wi-Fi do console. A página é do próprio console: nada passa pela internet "
         "até o console falar com o site.</p></body></html>";
}

std::string pagina_resposta(const std::string& titulo, const std::string& texto) {
  return std::string("<!doctype html><html lang=\"pt-BR\"><head><title>RH-Emu</title>") + kEstilo + "</head><body><h1>" + html_escapar(titulo) +
         "</h1><p>" + html_escapar(texto) + "</p></body></html>";
}

std::string campo_do_formulario(const std::string& corpo, const std::string& nome) {
  for (size_t i = 0; i < corpo.size();) {
    size_t f = corpo.find('&', i);
    if (f == std::string::npos) f = corpo.size();
    const size_t g = corpo.find('=', i);
    if (g != std::string::npos && g < f && corpo.compare(i, g - i, nome) == 0) {
      std::string v;
      for (size_t k = g + 1; k < f; k++) {
        const char c = corpo[k];
        if (c == '+') {
          v += ' ';
        } else if (c == '%' && k + 2 < f && std::isxdigit(static_cast<unsigned char>(corpo[k + 1])) &&
                   std::isxdigit(static_cast<unsigned char>(corpo[k + 2]))) {
          const char h[3] = {corpo[k + 1], corpo[k + 2], 0};
          v += static_cast<char>(std::strtol(h, nullptr, 16));
          k += 2;
        } else {
          v += c;
        }
      }
      return v;
    }
    i = f + 1;
  }
  return {};
}

#if defined(_WIN32)

bool Servidor::abrir(uint16_t, int, bool, std::string& erro) {
  erro = "sem servidor nesta plataforma";
  return false;
}
void Servidor::fechar() {}
void Servidor::largar_cliente() {}
void Servidor::responder(int, const std::string&) {}
Servidor::Evento Servidor::atender(Recebido&) { return Evento::Nada; }
Servidor::Evento Servidor::passo(Recebido&) { return Evento::Nada; }

#else

bool Servidor::abrir(uint16_t porta, int reserva, bool aceitar_127, std::string& erro) {
  fechar();
  aceitar_127_ = aceitar_127;
  erros_ = 0;
  for (int i = 0; i <= reserva; i++) {
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) {
      erro = "socket() falhou";
      return false;
    }
    int um = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &um, sizeof um);
    sockaddr_in e{};
    e.sin_family = AF_INET;
    e.sin_port = htons(static_cast<uint16_t>(porta + i));
    e.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, reinterpret_cast<sockaddr*>(&e), sizeof e) == 0 && listen(s, 2) == 0) {
      escuta_ = s;
      porta_ = static_cast<uint16_t>(porta + i);
      return true;
    }
    close(s);
  }
  erro = "a porta " + std::to_string(porta) + " (e as seguintes) está ocupada";
  return false;
}

void Servidor::largar_cliente() {
  if (cliente_ >= 0) shutdown(cliente_, SHUT_RDWR), close(cliente_);
  cliente_ = -1;
  apagar_texto(pedido_);
}

void Servidor::fechar() {
  largar_cliente();
  if (escuta_ >= 0) close(escuta_);
  escuta_ = -1;
  porta_ = 0;
}

void Servidor::responder(int codigo, const std::string& html) {
  const char* nome = codigo == 200 ? "OK" : codigo == 404 ? "Not Found" : codigo == 413 ? "Payload Too Large" : "Bad Request";
  std::string r = "HTTP/1.1 " + std::to_string(codigo) + " " + nome + "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " +
                  std::to_string(html.size()) + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + html;
  // A resposta é pequena (uns 2 KB): cabe no buffer do sistema. Espera no máximo 1 s por cada pedaço.
  for (size_t f = 0; f < r.size();) {
    pollfd p{cliente_, POLLOUT, 0};
    if (poll(&p, 1, 1000) <= 0) break;
#ifdef MSG_NOSIGNAL
    const ssize_t n = send(cliente_, r.data() + f, r.size() - f, MSG_NOSIGNAL);   // o celular fechou antes: sem SIGPIPE
#else
    const ssize_t n = send(cliente_, r.data() + f, r.size() - f, 0);
#endif
    if (n <= 0) break;
    f += static_cast<size_t>(n);
  }
}

Servidor::Evento Servidor::passo(Recebido& r) {
  if (escuta_ < 0) return Evento::Nada;
  // O navegador do celular costuma abrir uma conexão de reserva que não manda nada (D-650). Com um pedido por vez, ela
  // seguraria o pedido de verdade até o prazo: se a de agora está parada há mais de 1 s e outra espera, a parada sai.
  if (cliente_ >= 0 && pedido_.empty() && std::chrono::steady_clock::now() - aceito_ > std::chrono::seconds(1)) {
    pollfd p{escuta_, POLLIN, 0};
    if (poll(&p, 1, 0) > 0) largar_cliente();
  }
  if (cliente_ < 0) {   // um pedido por vez: só aceita outro depois de responder este
    pollfd p{escuta_, POLLIN, 0};
    if (poll(&p, 1, 0) <= 0) return Evento::Nada;
    sockaddr_in de{};
    socklen_t t = sizeof de;
    const int s = accept(escuta_, reinterpret_cast<sockaddr*>(&de), &t);
    if (s < 0) return Evento::Nada;
    if (!endereco_local(ntohl(de.sin_addr.s_addr), aceitar_127_)) {
      shutdown(s, SHUT_RDWR), close(s);
      return Evento::Recusado;
    }
    cliente_ = s;
    aceito_ = std::chrono::steady_clock::now();
    prazo_ = aceito_ + kPrazo;
  }
  // Lê o que já chegou, sem esperar.
  for (;;) {
    pollfd p{cliente_, POLLIN, 0};
    if (poll(&p, 1, 0) <= 0) break;
    char b[2048];
    const ssize_t n = recv(cliente_, b, sizeof b, 0);
    if (n <= 0) {
      if (n < 0 || pedido_.empty()) return largar_cliente(), Evento::Nada;
      break;   // fechou depois de mandar: atende o que veio
    }
    pedido_.append(b, static_cast<size_t>(n));
    std::memset(b, 0, sizeof b);
    if (pedido_.size() > kMaxPedido) {
      responder(413, pagina_resposta("Pedido grande demais", "Abra a página de novo."));
      largar_cliente();
      return Evento::Nada;
    }
  }
  const size_t fim = pedido_.find("\r\n\r\n");
  if (fim != std::string::npos) {
    size_t tam = 0;
    const size_t cl = [&] {
      std::string cab = pedido_.substr(0, fim);
      std::transform(cab.begin(), cab.end(), cab.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      return cab.find("\r\ncontent-length:");
    }();
    if (cl != std::string::npos) tam = static_cast<size_t>(std::strtoul(pedido_.c_str() + cl + 17, nullptr, 10));
    if (pedido_.size() >= fim + 4 + tam) {
      const Evento e = atender(r);
      largar_cliente();
      return e;
    }
  }
  if (std::chrono::steady_clock::now() > prazo_) largar_cliente();   // pedido pela metade: desiste dele
  return Evento::Nada;
}

Servidor::Evento Servidor::atender(Recebido& r) {
  const size_t fim = pedido_.find("\r\n\r\n");
  const std::string linha = pedido_.substr(0, pedido_.find("\r\n"));
  const bool get = linha.rfind("GET / ", 0) == 0 || linha.rfind("GET /?", 0) == 0;
  const bool post = linha.rfind("POST /entrar ", 0) == 0;
  if (get) {
    responder(200, pagina_formulario());
    return Evento::Pagina;
  }
  if (!post) {
    responder(404, pagina_resposta("Nada aqui", "Abra o endereço que aparece na tela do console."));
    return Evento::Nada;
  }
  std::string corpo = pedido_.substr(fim + 4);
  const std::string codigo = campo_do_formulario(corpo, "codigo");
  if (codigo_.empty() || codigo != codigo_) {
    apagar_texto(corpo);
    erros_++;
    responder(200, erros_ >= 3 ? pagina_resposta("Código errado 3 vezes", "A tela do console fechou. No console, escolha \"Digitar pelo celular\" de novo para ver um código novo.")
                               : pagina_resposta("Código errado", "Confira os 6 números na tela do console e tente de novo (tentativa " + std::to_string(erros_) +
                                                                      " de 3)."));
    return Evento::CodigoErrado;
  }
  r.usuario = campo_do_formulario(corpo, "usuario");
  r.senha = campo_do_formulario(corpo, "senha");
  apagar_texto(corpo);
  responder(200, pagina_resposta("Recebido", "O console está entrando no RetroAchievements. Olhe a tela dele: ela diz se deu certo."));
  return Evento::Recebido;
}

#endif

}  // namespace rhemu::app::celular
