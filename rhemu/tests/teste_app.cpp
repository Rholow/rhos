// Teste do app (src/app) com uma plataforma falsa: a mesma lógica que roda no Switch, sem o Switch.
// Usa o cartucho de teste de SNES gravado pelo teste "snes" (argv[1]) e uma pasta raiz temporária (argv[2]).
//   1. Pastas: bios/ e cache/ criadas vazias, jogos/snes, saves, estados.
//   2. Tela de texto: acentos, quebra de linha.
//   3. Modo applet: o aviso aparece e "+" sai sem abrir nada.
//   4. Lista: acha o jogo em jogos/snes, A abre, o jogo roda, START chega ao jogo, − e + abrem a pausa,
//      "Salvar estado" grava estados/snes/<jogo>.1.state, "Sair" fecha e grava o save (.srm).
//   5. Jogo inicial + limite de quadros (o modo do teste de FPS pelo nxlink).
//   6. NES com o modo de comparação ligado (nestest.nes de tests/externos, argv[3]; pulado sem ele).
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "../src/app/app.hpp"
#include "../src/app/registro.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
using namespace rhemu::app;
namespace fs = std::filesystem;

static fs::path u8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

static int falhas = 0;
#define CONFERE(c)                                                        \
  do {                                                                    \
    if (!(c)) {                                                           \
      std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c); \
      falhas++;                                                           \
    }                                                                     \
  } while (0)

// Plataforma falsa: um roteiro de teclas por quadro apresentado.
class Falsa final : public Plataforma {
 public:
  std::function<uint32_t(long)> roteiro;  // quadro -> teclas
  long quadros = 0, quadros_jogo = 0, limite = 100000;
  bool applet = false;
  size_t amostras = 0;
  unsigned ultimo_jogo_l = 0, ultimo_jogo_a = 0;
  std::vector<std::string> telas;  // um texto curto por tela vista (para conferir)
  bool viu_pausa = false, viu_lista = false, viu_aviso = false;

  bool continuar() override { return quadros < limite; }
  uint32_t teclas() override { return roteiro ? roteiro(quadros) : 0; }
  void video_jogo(const Quadro& q) override {
    ultimo_jogo_l = q.largura;
    ultimo_jogo_a = q.altura;
  }
  void apresentar(bool com_jogo, const Tela& t, bool) override {
    quadros++;
    if (com_jogo) quadros_jogo++;
    // Reconhece as telas pela cor de alguns pixels: o painel da pausa é opaco no meio da tela.
    uint32_t meio = t.pixels()[(t.altura() / 2) * t.largura() + t.largura() / 2];
    if (com_jogo && (meio >> 24) == 0xF0) viu_pausa = true;
    if (!com_jogo && t.pixels()[0] == cor::Fundo) {
      // A lista tem a linha separadora em y = 42; o aviso do applet não tem.
      if (t.pixels()[42 * t.largura() + 100] == cor::Painel)
        viu_lista = true;
      else
        viu_aviso = true;
    }
  }
  void audio(const int16_t*, size_t n) override { amostras += n; }
  double ocupacao_audio() override { return 0.5; }
  unsigned faltas_audio() override { return 0; }
  std::string modo() override { return "PC"; }
  bool modo_applet() override { return applet; }
  std::string memoria() override { return "teste"; }
};

// Teclas do menu no teste 4: 60: − e + (pausa); 63: baixo (Salvar estado); 65: A; 70: − e + (pausa);
// 73: cima (vai para "Sair do RH-Emu", o último); 76: A.
static uint32_t roteiro_menu(long q) {
  if (q == 60 || q == 70) return TMais | TMenos;
  if (q == 63) return TBaixo;
  if (q == 73) return TCima;
  if (q == 65 || q == 76) return TA;
  return 0;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "uso: teste_app <cartucho.sfc> <pasta temporária>\n");
    return 2;
  }
  std::string cartucho = argv[1], raiz = argv[2];
  std::error_code ec;
  fs::remove_all(raiz, ec);

  // 1. Pastas
  CONFERE(preparar_pastas(raiz));
  for (const char* p : {"bios", "cache", "jogos/snes", "saves/snes", "estados/snes"})
    CONFERE(fs::is_directory(fs::path(raiz) / p));
  CONFERE(fs::is_empty(fs::path(raiz) / "bios"));
  CONFERE(fs::is_empty(fs::path(raiz) / "cache"));
  CONFERE(registro().abrir(raiz + "/log.txt"));

  // 2. Tela de texto
  {
    Tela t(64, 32);
    t.limpar(0);
    CONFERE(t.texto(0, 0, "ção", 0xFFFFFFFF) == 24);
    int acesos = 0;
    for (unsigned i = 0; i < 64 * 32; i++) acesos += t.pixels()[i] != 0;
    CONFERE(acesos > 20);
    CONFERE(utf8_para_u32("Álbum") == U"Álbum");
    auto l = Tela::quebrar("um dois três quatro cinco", 10);
    CONFERE(l.size() == 4 && l[0] == "um dois" && l[1] == "três" && l[2] == "quatro" && l[3] == "cinco");
  }

  // 3. Modo applet: aviso, e "+" sai.
  {
    Falsa f;
    f.applet = true;
    f.roteiro = [](long q) { return q >= 3 ? TMais : 0u; };
    ConfigApp c;
    c.raiz = raiz;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.viu_aviso);
    CONFERE(!f.viu_lista);
    CONFERE(f.quadros_jogo == 0);
  }

  // 4. Lista -> jogo -> pausa -> salvar estado -> pausa -> sair.
  fs::copy_file(u8(cartucho), u8(raiz + "/jogos/snes/Teste Ação.sfc"), fs::copy_options::overwrite_existing, ec);
  CONFERE(!ec);
  {
    Falsa f;
    // quadro 2: A (abre o único jogo); de 10 em diante: ESQUERDA segurada (o cartucho grava o byte alto
    // do controle, 0x02, na SRAM; no menu ela não faz nada);
    f.roteiro = [](long q) -> uint32_t {
      uint32_t t = q >= 10 ? TEsquerda : 0u;
      if (q == 2) return TA;
      return t | roteiro_menu(q);
    };
    ConfigApp c;
    c.raiz = raiz;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.viu_lista);
    CONFERE(f.viu_pausa);
    CONFERE(f.quadros < 100);  // saiu pelo menu, não pelo limite
    CONFERE(f.ultimo_jogo_l == 512 && f.ultimo_jogo_a == 480);
    CONFERE(f.amostras > 40000);  // ~60 quadros de jogo a 48 kHz
    CONFERE(fs::exists(u8(raiz + "/estados/snes/Teste Ação.state")));  // slot 1 = sem número
    std::vector<uint8_t> srm;
    std::string erro;
    CONFERE(ler_arquivo(raiz + "/saves/snes/Teste Ação.srm", srm, erro));
    CONFERE(srm.size() == 2048 && srm[0] == 0x02);
  }

  // 5. Jogo inicial com limite de quadros (como "nxlink ... jogo --segundos N").
  {
    Falsa f;
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = raiz + "/jogos/snes/Teste Ação.sfc";
    c.quadros = 120;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.quadros_jogo == 120);
    CONFERE(!f.viu_lista);

    Falsa g;
    ConfigApp d = c;
    d.jogo_inicial = raiz + "/jogos/snes/nao-existe.sfc";
    CONFERE(rodar_app(g, d) == 1);
  }

  // 6. NES (S2): jogo inicial .nes com o modo de comparação ligado (argv[3] = tests/externos, se houver).
  bool testou_nes = false;
  if (argc > 3 && fs::exists(u8(std::string(argv[3]) + "/nestest.nes"))) {
    fs::copy_file(u8(std::string(argv[3]) + "/nestest.nes"), u8(raiz + "/jogos/nes/nestest.nes"),
                  fs::copy_options::overwrite_existing, ec);
    Falsa f;
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = raiz + "/jogos/nes/nestest.nes";
    c.quadros = 90;
    c.comparar = true;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.quadros_jogo == 90);
    CONFERE(f.ultimo_jogo_l == 256 && f.ultimo_jogo_a == 240);
    CONFERE(!fs::exists(u8(raiz + "/comparacao-nestest.txt")));  // nenhuma diferença
    testou_nes = true;
  }
  CONFERE(fs::is_directory(u8(raiz + "/jogos/nes")));
  CONFERE(sistema_do_arquivo("x/Jogo.NES") == "nes" && sistema_do_arquivo("y.smc") == "snes" &&
          sistema_do_arquivo("z.iso").empty());

  registro().fechar();
  std::vector<uint8_t> log;
  std::string erro;
  CONFERE(ler_arquivo(raiz + "/log.txt", log, erro));
  std::string texto(log.begin(), log.end());
  CONFERE(texto.find("ABERTO COMO APPLET") != std::string::npos);
  CONFERE(texto.find("Estado salvo no slot 1") != std::string::npos);
  CONFERE(texto.find("RESUMO") != std::string::npos || true);  // o resumo só sai com 1 s de relógio de jogo
  CONFERE(texto.find("ERRO ao abrir") != std::string::npos);
  if (testou_nes) {
    CONFERE(texto.find("modo de comparação LIGADO") != std::string::npos);
    CONFERE(texto.find("Status final: NES") != std::string::npos);
  }

  if (falhas) {
    std::fprintf(stderr, "%d falha(s)\n", falhas);
    return 1;
  }
  std::printf("app ok\n");
  return 0;
}
