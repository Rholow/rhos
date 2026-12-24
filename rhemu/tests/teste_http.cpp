// RH-Emu — S7: a camada da libcurl (http_curl.cpp) contra um servidor HTTP mínimo nesta máquina. Pulado (77) sem libcurl.
#include <cstdio>

#include "../src/rede/http.hpp"
#if defined(_WIN32)
int main() { std::printf("pulado no Windows\n"); return 77; }
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <string>
#include <thread>

using namespace rhemu::rede;
static int falhas = 0;
#define CONFERE(c) do { if (!(c)) std::printf("FALHOU: linha %d: %s\n", __LINE__, #c), falhas++; } while (0)

int main() {
  auto h = criar_http("RH-Emu/teste", true);
  if (!h) return std::printf("compilado sem libcurl: pulado\n"), 77;
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET, a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t n = sizeof a;
  if (bind(s, reinterpret_cast<sockaddr*>(&a), n) || listen(s, 8) || getsockname(s, reinterpret_cast<sockaddr*>(&a), &n)) return 77;
  const std::string casa = "http://127.0.0.1:" + std::to_string(ntohs(a.sin_port));
  std::string pedido;   // o último, inteiro
  std::thread t([&] {
    for (int c; (c = accept(s, nullptr, nullptr)) >= 0; close(c)) {
      pedido.clear();
      char b[4096];
      size_t falta = std::string::npos;
      while (falta) {
        const ssize_t k = recv(c, b, sizeof b, 0);
        if (k <= 0) break;
        pedido.append(b, static_cast<size_t>(k));
        const size_t f = pedido.find("\r\n\r\n"), p = pedido.find("Content-Length: ");
        if (f != std::string::npos) falta = f + 4 + (p == std::string::npos || p > f ? 0 : std::stoul(pedido.substr(p + 16))) - pedido.size();
      }
      const auto dar = [&](const std::string& x) { (void)!send(c, x.data(), x.size(), MSG_NOSIGNAL); };
      if (pedido.find(" /fim ") != std::string::npos) { close(c); return; }
      if (pedido.find(" /lento ") != std::string::npos) { dar("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\nabc"); std::this_thread::sleep_for(std::chrono::seconds(3)); }
      else if (pedido.find(" /vai ") != std::string::npos) dar("HTTP/1.1 302 X\r\nX-Um: velho\r\nLocation: /oi\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
      else if (pedido.find(" /nao ") != std::string::npos) dar("HTTP/1.1 404 X\r\nContent-Length: 4\r\nConnection: close\r\n\r\nerro");
      else dar(std::string("HTTP/1.1 200 OK\r\nX-Coisa:  valor \r\nContent-Length: 5\r\nConnection: close\r\n\r\n") + std::string("a\0b\nc", 5));
    }
  });
  Resposta r = h->pedir({"GET", casa + "/oi?x=1", {"X-Meu: sim"}, "", 10, nullptr});
  CONFERE(r.ok() && r.corpo == std::string("a\0b\nc", 5) && r.cabecalho("x-coisa") == "valor");
  CONFERE(pedido.find("GET /oi?x=1 ") == 0 && pedido.find("User-Agent: RH-Emu/teste\r\n") != std::string::npos && pedido.find("X-Meu: sim\r\n") != std::string::npos);
  for (const char* m : {"POST", "PATCH", "PUT"}) {
    const std::string corpo(m[1] == 'U' ? 300000 : 5, 'z');
    r = h->pedir({m, casa + "/oi", {"Content-Type: application/json"}, corpo, 10, nullptr});
    CONFERE(r.ok() && pedido.rfind(std::string(m) + " /oi", 0) == 0 && pedido.ends_with(corpo) && pedido.find("Expect") == std::string::npos);
  }
  r = h->pedir({"POST", casa + "/oi", {}, "", 10, nullptr});
  CONFERE(r.ok() && pedido.find("Content-Length: 0") != std::string::npos);
  r = h->pedir({"GET", casa + "/vai", {}, "", 10, nullptr});
  CONFERE(r.codigo == 200 && r.cabecalho("x-um").empty());
  r = h->pedir({"GET", casa + "/nao", {}, "", 10, nullptr});
  CONFERE(r.codigo == 404 && r.corpo == "erro");
  std::atomic<bool> parar{false};
  std::thread corta([&] { std::this_thread::sleep_for(std::chrono::milliseconds(300)); parar = true; });
  const auto t0 = std::chrono::steady_clock::now();
  r = h->pedir({"GET", casa + "/lento", {}, "", 20, &parar});
  corta.join();
  CONFERE(r.codigo == 0 && r.erro == "cancelado" && r.corpo.empty() && std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(2500));
  CONFERE(criar_http("x")->pedir({"GET", casa + "/oi", {}, "", 10, nullptr}).codigo == 0);   // sem TLS não passa
  h->pedir({"GET", casa + "/fim", {}, "", 10, nullptr});
  t.join();
  close(s);
  r = h->pedir({"GET", casa + "/oi", {}, "", 10, nullptr});
  CONFERE(r.codigo == 0 && r.erro == "sem internet");
  CONFERE(codificar_url("a b/ç&") == "a%20b%2F%C3%A7%26" && formulario({{"a", "1 2"}, {"b", "="}}) == "a=1%202&b=%3D");
  std::printf("http: %s\n", falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
#endif
