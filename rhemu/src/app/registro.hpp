// RH-Emu — registro (log) do app: cada linha vai para a saída padrão (no Switch, o nxlink a manda
// para o PC quando o app foi aberto pelo nxlink) e para um arquivo (no Switch,
// sdmc:/switch/rhemu/log.txt). O log anterior fica em log-anterior.txt.
#pragma once

#include <cstdarg>
#include <cstdio>
#include <mutex>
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
  // D-371: o mesmo, com a linha já gravada no cartão ao voltar (fflush e fsync): os passos da abertura e do primeiro
  // quadro da placa, para o log mostrar onde parou mesmo se o sistema fechar o app.
  void escrever_ja(const char* fmt, ...)
#if defined(__GNUC__)
      __attribute__((format(printf, 2, 3)))
#endif
      ;
  // D-182: o arquivo vai para o cartão a cada 5 s (e nas linhas de ERRO); isto manda agora (ao sair, ao travar).
  void descarregar();
  // Uma vez por volta do laço do app: o que ficou esperando há mais de 5 s vai para o cartão (um travamento sem log
  // novo não perde as últimas linhas).
  void tique() {
    if (pendente_ && agora_s_() - ultimo_ >= kIntervalo) descarregar();
  }
  static constexpr double kIntervalo = 5.0;

 private:
  std::FILE* arq_ = nullptr;
  std::recursive_mutex mu_;   // o log recebe linhas da thread do GS e da rede também
  double t0_ = 0, ultimo_ = 0;
  bool pendente_ = false;
  static double agora_s_();
};

Registro& registro();  // o registro do app
double agora_s();      // relógio monotônico em segundos

}  // namespace rhemu::app

#define RLOG(...) ::rhemu::app::registro().escrever(__VA_ARGS__)
#define RLOG_JA(...) ::rhemu::app::registro().escrever_ja(__VA_ARGS__)
