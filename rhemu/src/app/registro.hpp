// RH-Emu — registro (log) do app: cada linha vai para a saída padrão (no Switch, o nxlink a manda
// para o PC quando o app foi aberto pelo nxlink) e para um arquivo (no Switch,
// sdmc:/switch/rhemu/log.txt). O log anterior fica em log-anterior.txt.
#pragma once

#include <cstdarg>
#include <cstdio>
#include <string>

namespace rhemu::app {

class Registro {
 public:
  // Abre o arquivo (o anterior vira "<nome>-anterior<ext>"). Sem arquivo, registra só na saída padrão.
  bool abrir(const std::string& caminho);
  void fechar();
  // Linha com o tempo desde a abertura: "[  12.345] texto".
  void escrever(const char* fmt, ...)
#if defined(__GNUC__)
      __attribute__((format(printf, 2, 3)))
#endif
      ;
  void escrever_v(const char* fmt, va_list ap);

 private:
  std::FILE* arq_ = nullptr;
  double t0_ = 0;
};

Registro& registro();  // o registro do app
double agora_s();      // relógio monotônico em segundos

}  // namespace rhemu::app

#define RLOG(...) ::rhemu::app::registro().escrever(__VA_ARGS__)
