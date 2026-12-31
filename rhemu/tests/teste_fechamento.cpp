// RH-Emu — D-560 a D-562: o que ajuda a achar (e a evitar) um fechamento do app no Switch.
//   1. Cada linha do log está no arquivo na hora, sem fechar nem descarregar.
//   2. O relatório do Atmosphère: acha o do nosso programa mais novo que o último log e resume motivo, PC, LR e pilha.
//   3. As barreiras dos sombreadores do UAM: a leitura que a próxima instrução espera para 2 ciclos; o resto não muda.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../src/app/registro.hpp"
#include "../src/app/relatorio.hpp"
#include "../src/core/g3d/barreiras.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
using namespace rhemu::app;
namespace fs = std::filesystem;

static int falhas = 0;
#define CONFERE(c)                                                        \
  do {                                                                    \
    if (!(c)) {                                                           \
      std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c); \
      falhas++;                                                           \
    }                                                                     \
  } while (0)

static std::string ler(const std::string& c) {
  std::vector<uint8_t> d;
  std::string e;
  ler_arquivo(c, d, e);
  return {d.begin(), d.end()};
}
static void gravar(const std::string& c, const std::string& t) { std::ofstream(c, std::ios::binary) << t; }
static bool tem(const std::vector<std::string>& v, const std::string& t) {
  for (const auto& l : v) if (l.find(t) != std::string::npos) return true;
  return false;
}

// O formato do creport do Atmosphère (stratosphere/creport), com endereços inventados.
static std::string relatorio_de_teste() {
  std::string s =
      "Atmosphère Crash Report (v1.7):\n"
      "Result:                          0x4A8 (2168-0002)\n\n"
      "Process Info:\n    Process Name:                hbloader\n    Program ID:                  0100000000001234\n    Process ID:                  0000000000000085\n"
      "Exception Info:\n    Type:                        Data Abort\n    Address:                     0000001000012340 ([aabbccdd] + 0x12340)\n"
      "    Fault Address:               0000000000000018\n"
      "Crashed Thread Info:\n    Thread ID:                   0000000000000123\n    Thread Name:                 MainThread\n    Registers:\n"
      "        X[00]:                   0000000000000000\n        FP:                      0000005000000000\n"
      "        LR:                      0000001000022222 ([aabbccdd] + 0x22222)\n        SP:                      0000005000000000\n"
      "        PC:                      0000001000012340 ([aabbccdd] + 0x12340)\n    Stack Trace:\n";
  for (int k = 0; k < 14; k++) {
    char b[96];
    std::snprintf(b, sizeof b, "        ReturnAddress[%02d]:       %016llx ([aabbccdd] + 0x%x)\n", k, 0x1000030000ull + (unsigned)k * 16, 0x30000 + k * 16);
    s += b;
  }
  s += "Module Info:\n    Number of Modules:           01\nThread Report:\nNumber of Threads:               01\nThreads[00]:\n    Registers:\n        PC:                      0000001000099999\n";
  return s;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const std::string raiz = argv[1];
  std::error_code ec;
  fs::remove_all(raiz, ec);
  fs::create_directories(raiz + "/relatorios", ec);

  // 1. O log
  const std::string log = raiz + "/log.txt";
  CONFERE(registro().abrir(log));
  RLOG("linha comum %d", 7);
  CONFERE(ler(log).find("linha comum 7\n") != std::string::npos);
  RLOG_LEVE("linha da medida");
  CONFERE(ler(log).find("linha da medida\n") != std::string::npos);
  anotar("linha do núcleo");
  CONFERE(ler(log).find("linha do núcleo\n") != std::string::npos);
  registro().escrever_no_fim("linha do fim %s", "x");
  CONFERE(ler(log).find("linha do fim x\n") != std::string::npos);

  // 2. O relatório
  relatorio::Modulo m{0x1000000000, 0x1003000000, 0x0100000000001234, 1700000000}, lido;
  CONFERE(relatorio::ler_modulo("[ 0.1] x\n[ 0.2] " + relatorio::linha_do_modulo(m) + "\n", lido));
  CONFERE(lido.ini == m.ini && lido.fim == m.fim && lido.programa == m.programa && lido.hora == m.hora);
  CONFERE(!relatorio::ler_modulo("nada\n", lido));
  const auto r = relatorio::resumir(relatorio_de_teste(), m);
  CONFERE(r.size() == 13);
  CONFERE(tem(r, "Motivo: Data Abort, Fault Address 0000000000000018; resultado 0x4A8 (2168-0002); thread MainThread"));
  CONFERE(tem(r, "PC: rhemu.nro + 0x12340") && tem(r, "LR: rhemu.nro + 0x22222"));
  CONFERE(tem(r, "pilha 0: rhemu.nro + 0x30000") && tem(r, "pilha 9: rhemu.nro + 0x30090") && !tem(r, "pilha 10"));
  CONFERE(relatorio::resumir("outra coisa\n", m).empty() && relatorio::resumir("", m).empty());
  CONFERE(tem(relatorio::resumir(relatorio_de_teste(), {}), "PC: 0000001000012340 ([aabbccdd] + 0x12340)"));

  const std::string pasta = raiz + "/relatorios", antes = raiz + "/log-anterior.txt";
  gravar(antes, "[ 0.1] " + relatorio::linha_do_modulo(m) + "\n[ 9.0] PS2 5 s: a última linha\n");
  gravar(pasta + "/01699999999_0100000000001234.log", relatorio_de_teste());   // de antes desta abertura
  gravar(pasta + "/01700000050_0100000000009999.log", relatorio_de_teste());   // de outro programa
  gravar(pasta + "/leia.log", "x");
  auto c = relatorio::contar(antes, pasta);
  CONFERE(tem(c, "não há relatório") && tem(c, "a última linha"));
  gravar(pasta + "/01700000040_0100000000001234.log", relatorio_de_teste());
  CONFERE(relatorio::achar(pasta, m.hora, m.programa) == juntar(pasta, "01700000040_0100000000001234.log"));
  c = relatorio::contar(antes, pasta);
  CONFERE(tem(c, "Da última vez o RH-Emu caiu") && tem(c, "PC: rhemu.nro + 0x12340") && tem(c, "a última linha"));
  // Fechou direito e sem relatório: nada a dizer.
  fs::remove(pasta + "/01700000040_0100000000001234.log", ec);
  gravar(antes, "[ 0.1] " + relatorio::linha_do_modulo(m) + "\n[ 9.0] Saindo (rc 0).\n");
  CONFERE(relatorio::contar(antes, pasta).empty());
  CONFERE(relatorio::contar(raiz + "/nao-existe.txt", pasta).empty() && relatorio::contar(antes, raiz + "/nao-existe").empty());

  // 3. As barreiras, com o trecho do gs.comp que derrubava a placa: a leitura do estado (0x9468) e o `y & 1` por cima do endereço.
  std::vector<uint8_t> d(256 + 128);
  const auto p32 = [&](size_t o, uint32_t v) { std::memcpy(&d[o], &v, 4); };
  const auto p64 = [&](size_t o, uint64_t v) { std::memcpy(&d[o], &v, 8); };
  const auto l64 = [&](size_t o) { uint64_t v; std::memcpy(&v, &d[o], 8); return v; };
  p32(0, 0x48534B44), p32(4, 24), p32(8, 256), p32(12, 128), p32(16, 64), p32(20, 1);
  p32(64, 5), p32(64 + 4, 0);
  p64(256, 0x001f983ffc200101), p64(264, 0xeed4200000080000), p64(272, 0x3847000000170301), p64(280, 0x384700000037020b);
  p64(288, 0x001f9800fcc007e6);
  p64(320, 0x07ff9800fda007e6);
  p64(352, 0x001f9800fcc007e6);
  const std::vector<uint8_t> velho = d;
  CONFERE(g3d::consertar_barreiras(d.data(), d.size()) == 1);
  CONFERE(l64(256) == 0x001f983ffc200102);
  p64(256, 0x001f983ffc200101);
  CONFERE(d == velho);   // só isso mudou
  CONFERE(g3d::consertar_barreiras(d.data(), d.size()) == 1 && g3d::consertar_barreiras(d.data(), d.size()) == 0);
  // A última do grupo com a primeira do seguinte.
  p64(288, (0x001f9800fcc007e6 & ~(0x1FFFFFull << 42)) | 0x101ull << 42), p64(320, 0x07ff9800fda00fe6);
  CONFERE(g3d::consertar_barreiras(d.data(), d.size()) == 1 && (l64(288) >> 42 & 0x1FFFFF) == 0x102);
  CONFERE(g3d::consertar_barreiras(d.data(), 100) == -1 && g3d::consertar_barreiras(d.data(), 0) == -1);
  d[0] = 'X';
  CONFERE(g3d::consertar_barreiras(d.data(), d.size()) == -1);

  registro().fechar();
  std::printf("teste do fechamento: %d falha(s)\n", falhas);
  return falhas ? 1 : 0;
}
