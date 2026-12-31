#include "registro.hpp"
#include "rhemu/util.hpp"

#include <chrono>
#include <ctime>
#include <thread>
#ifndef _WIN32
#include <unistd.h>
#endif

namespace rhemu::app {

double agora_s() {
  using namespace std::chrono;
  return duration<double>(steady_clock::now().time_since_epoch()).count();
}

Registro& registro() {
  static Registro r;
  return r;
}

bool Registro::abrir(const std::string& caminho) {
  fechar();
  t0_ = agora_s();
  std::string anterior = caminho;
  size_t ponto = anterior.find_last_of('.');
  size_t barra = anterior.find_last_of("/\\");
  if (ponto == std::string::npos || (barra != std::string::npos && ponto < barra))
    anterior += "-anterior";
  else
    anterior.insert(ponto, "-anterior");
  std::remove(anterior.c_str());
  std::rename(caminho.c_str(), anterior.c_str());
  arq_ = std::fopen(caminho.c_str(), "w");
  ao_anotar([](const char* linha) { registro().escrever_ja("%s", linha); });  // o que os núcleos têm a dizer (D-375)
  return arq_ != nullptr;
}

void Registro::fechar() {
  if (arq_) std::fflush(arq_), std::fclose(arq_);
  arq_ = nullptr;
}

void Registro::escrever(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  linha_(fmt, ap, true);
  va_end(ap);
}

void Registro::escrever_v(const char* fmt, va_list ap) { linha_(fmt, ap, true); }

void Registro::escrever_ja(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  linha_(fmt, ap, true);
  va_end(ap);
}

void Registro::escrever_leve(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  linha_(fmt, ap, false);
  va_end(ap);
}

void Registro::escrever_no_fim(const char* fmt, ...) {
  int v = 0;
  while (!mu_.try_lock()) {
    if (++v > 100) return;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  va_list ap;
  va_start(ap, fmt);
  linha_(fmt, ap, true);
  va_end(ap);
  mu_.unlock();
}

void Registro::linha_(const char* fmt, va_list ap, bool cartao) {
  char texto[1024];
  std::vsnprintf(texto, sizeof texto, fmt, ap);
  char linha[1100];
  std::snprintf(linha, sizeof linha, "[%9.3f] %s\n", agora_s() - t0_, texto);
  std::lock_guard<std::recursive_mutex> trava(mu_);
  std::fputs(linha, stdout);
  std::fflush(stdout);
  if (!arq_) return;
  std::fputs(linha, arq_);
  std::fflush(arq_);
#ifndef _WIN32
  if (cartao) fsync(fileno(arq_));
#endif
}

void Registro::descarregar() {
  std::lock_guard<std::recursive_mutex> trava(mu_);
  if (!arq_) return;
  std::fflush(arq_);
#ifndef _WIN32
  fsync(fileno(arq_));
#endif
}

}  // namespace rhemu::app
