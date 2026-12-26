#include "registro.hpp"
#include "rhemu/util.hpp"

#include <chrono>
#include <cstring>
#include <ctime>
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
  t0_ = ultimo_ = agora_s();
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
  escrever_v(fmt, ap);
  va_end(ap);
}

void Registro::escrever_v(const char* fmt, va_list ap) {
  char texto[1024];
  std::vsnprintf(texto, sizeof texto, fmt, ap);
  char linha[1100];
  std::snprintf(linha, sizeof linha, "[%9.3f] %s\n", agora_s() - t0_, texto);
  std::lock_guard<std::recursive_mutex> trava(mu_);
  std::fputs(linha, stdout);
  std::fflush(stdout);
  if (arq_) {
    std::fputs(linha, arq_);
    // D-182: antes cada linha ia para o cartão na hora, e cada escrita no microSD podia segurar um quadro. Agora vai a
    // cada 5 s, nas linhas de ERRO, ao fechar e, no Switch, quando o app trava (o tratador de exceção chama descarregar).
    const double t = agora_s();
    pendente_ = true;
    if (t - ultimo_ >= kIntervalo || !std::strncmp(texto, "ERRO", 4)) {
      std::fflush(arq_);
      ultimo_ = t, pendente_ = false;
    }
  }
}

void Registro::escrever_ja(const char* fmt, ...) {
  std::lock_guard<std::recursive_mutex> trava(mu_);
  va_list ap;
  va_start(ap, fmt);
  escrever_v(fmt, ap);
  va_end(ap);
  descarregar();
#ifndef _WIN32
  if (arq_) fsync(fileno(arq_));
#endif
}

void Registro::descarregar() {
  if (arq_) std::fflush(arq_);
  ultimo_ = agora_s(), pendente_ = false;
}

double Registro::agora_s_() { return agora_s(); }

}  // namespace rhemu::app
