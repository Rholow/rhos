// RH-Emu — D-560: por que o app fechou da última vez. O Atmosphère grava um relatório em sdmc:/atmosphere/crash_reports quando
// um programa cai. Ao abrir, se houver um do RH-Emu mais novo que o último log, o resumo dele vai para o log.txt de agora:
// motivo, PC e LR como deslocamento dentro do rhemu.nro e as 10 primeiras linhas da pilha. Nada mais do relatório é copiado.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rhemu::app::relatorio {

// Onde o rhemu.nro estava na memória e com que programa ele abriu. Cada log grava a sua (linha_do_modulo), porque o endereço muda a cada vez.
struct Modulo {
  uint64_t ini = 0, fim = 0, programa = 0;
  int64_t hora = 0;   // de quando o app abriu, no relógio que dá nome aos relatórios (o do sistema)
};
std::string linha_do_modulo(const Modulo& m);
bool ler_modulo(const std::string& log, Modulo& m);

// O resumo do relatório, linha por linha. Vazio = não é um relatório do Atmosphère.
std::vector<std::string> resumir(const std::string& relatorio, const Modulo& m);

// O relatório mais novo de `pasta` gravado depois de `desde` (segundos desde 1970) pelo programa `programa` (0 = qualquer um).
// O nome é "<11 dígitos de tempo>_<programa em 16 dígitos hexadecimais>.log". Vazio = nenhum.
std::string achar(const std::string& pasta, int64_t desde, uint64_t programa);

// O que dizer no log desta vez. `anterior` é o log da vez passada (log-anterior.txt).
std::vector<std::string> contar(const std::string& anterior, const std::string& pasta);

}  // namespace rhemu::app::relatorio
