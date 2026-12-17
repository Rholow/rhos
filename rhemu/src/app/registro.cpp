#include "registro.hpp"

#include <chrono>
#include <cstring>
#include <ctime>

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
  return arq_ != nullptr;
}

void Registro::fechar() {
  if (arq_) std::fclose(arq_);
  arq_ = nullptr;
}

void Registro::escrever(const char* fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  escrever_v(fmt, ap);
  va_end(ap);
}

void Registro::escrever_v(const char* fmt, va_list ap) {
  char texto[1024];
  std::vsnprintf(texto, sizeof texto, fmt, ap);
  char linha[1100];
  std::snprintf(linha, sizeof linha, "[%9.3f] %s\n", agora_s() - t0_, texto);
  std::fputs(linha, stdout);
  std::fflush(stdout);
  if (arq_) {
    std::fputs(linha, arq_);
    // Cada linha vai para o cartão: se o app travar, o log fica até a última linha.
    std::fflush(arq_);
  }
}

}  // namespace rhemu::app
