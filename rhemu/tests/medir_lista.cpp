// RH-Emu — Prompt V, item 2 (D-457): o desenho da lista de jogos, para medir no ARM64 pelo qemu (plugin insn), como o
// tools/medir-desempenho.sh faz com os núcleos. Roda o app com uma plataforma mínima (sem diário, sem nada por quadro) numa
// pasta com 300 jogos de vários consoles, a seleção descendo a cada 8 quadros (com as transições) e o fundo animado.
//   medir-lista <pasta> <quadros> [largura altura]
// Medir duas vezes (por exemplo 60 e 360 quadros) e dividir a diferença das instruções pelos 300 quadros a mais tira o
// começo do app da conta.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "../src/app/app.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
using namespace rhemu::app;
namespace fs = std::filesystem;

namespace {
class Minima final : public Plataforma {
 public:
  long quadros = 0, limite = 0;
  unsigned l = 1920, a = 1080;
  bool continuar() override { return quadros < limite; }
  uint32_t teclas() override {
    if (quadros >= limite - 2) return TMais;
    return quadros > 4 && quadros % 8 == 0 ? (quadros % 400 < 200 ? TBaixo : TDireita) : 0u;
  }
  void video_jogo(const Quadro&) override {}
  void apresentar(bool, const Tela&, bool) override { quadros++; }
  void audio(const int16_t*, size_t) override {}
  double ocupacao_audio() override { return 0.5; }
  unsigned faltas_audio() override { return 0; }
  std::string modo() override { return "TV"; }
  bool modo_applet() override { return false; }
  std::string memoria() override { return "medida"; }
  void tamanho_tela(unsigned& x, unsigned& y) override { x = l, y = a; }
  std::unique_ptr<rede::Http> criar_http(const std::string&) override { return nullptr; }
  std::string data_hora() override { return "2026-12-31 12:00"; }
};
}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "uso: medir-lista <pasta> <quadros> [largura altura]\n");
    return 2;
  }
  const std::string raiz = argv[1];
  Minima p;
  p.limite = std::atol(argv[2]);
  if (argc >= 5) p.l = static_cast<unsigned>(std::atoi(argv[3])), p.a = static_cast<unsigned>(std::atoi(argv[4]));
  std::error_code ec;
  if (!fs::exists(fs::path(raiz) / "jogos")) {
    preparar_pastas(raiz);
    const char* pastas[][2] = {{"snes", ".sfc"}, {"nes", ".nes"}, {"gba", ".gba"}, {"md", ".md"}, {"gb", ".gb"}};
    std::string erro;
    for (int i = 0; i < 300; i++) {
      const auto& x = pastas[i % 5];
      fs::create_directories(fs::path(raiz) / "jogos" / x[0], ec);
      char nome[160];
      std::snprintf(nome, sizeof nome, "%s/jogos/%s/%c%c Jogo de Teste Número %03d (Brasil)%s", raiz.c_str(), x[0], 'A' + i % 26,
                    'a' + i / 26 % 26, i, x[1]);
      gravar_atomico(nome, std::vector<uint8_t>(1024, 0), erro);
    }
  }
  ConfigApp c;
  c.raiz = raiz;
  c.fundo_animado = true;
  const int r = rodar_app(p, c);
  std::printf("%ld quadros\n", p.quadros);
  return r;
}
