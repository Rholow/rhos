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
  // D-371: o nome diz que a linha tem de estar no cartão ao voltar. Desde a D-560 é o mesmo que escrever().
  void escrever_ja(const char* fmt, ...)
#if defined(__GNUC__)
      __attribute__((format(printf, 2, 3)))
#endif
      ;
  // D-560: toda linha vai para o cartão na hora (fflush e fsync), para a última antes de um fechamento chegar ao arquivo.
  // A da medida de cada 5 s é a exceção: só o fflush, que já a tira do app sem esperar pelo cartão.
  void escrever_leve(const char* fmt, ...)
#if defined(__GNUC__)
      __attribute__((format(printf, 2, 3)))
#endif
      ;
  // O tratador de exceção: não fica preso se outra thread parou no meio de uma linha.
  void escrever_no_fim(const char* fmt, ...)
#if defined(__GNUC__)
      __attribute__((format(printf, 2, 3)))
#endif
      ;
  void descarregar();

 private:
  std::FILE* arq_ = nullptr;
  std::recursive_mutex mu_;   // o log recebe linhas da thread do GS e da rede também
  double t0_ = 0;
  void linha_(const char* fmt, va_list ap, bool cartao);
};

Registro& registro();  // o registro do app
double agora_s();      // relógio monotônico em segundos

}  // namespace rhemu::app

#define RLOG(...) ::rhemu::app::registro().escrever(__VA_ARGS__)
#define RLOG_LEVE(...) ::rhemu::app::registro().escrever_leve(__VA_ARGS__)
#define RLOG_JA(...) ::rhemu::app::registro().escrever_ja(__VA_ARGS__)
