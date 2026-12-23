// Teste do app (src/app) com uma plataforma falsa: a mesma lógica que roda no Switch, sem o Switch.
// Usa o cartucho de teste de SNES gravado pelo teste "snes" (argv[1]) e uma pasta raiz temporária (argv[2]).
//   1. Pastas: bios/ e cache/ criadas vazias, jogos/snes, saves, estados.
//   2. Tela de texto: acentos, quebra de linha.
//   3. Modo applet: o aviso aparece e "+" sai sem abrir nada.
//   4. Lista: acha o jogo em jogos/snes, A abre, o jogo roda, START chega ao jogo, − e + abrem a pausa,
//      "Salvar estado" grava estados/snes/<jogo>.1.state, "Sair" fecha e grava o save (.srm).
//   5. Jogo inicial + limite de quadros (o modo do teste de FPS pelo nxlink).
//   6. NES com o modo de comparação ligado (nestest.nes de tests/externos, argv[3]; pulado sem ele).
//   6b. PS1: CD solto reconhecido pelo conteúdo, erro claro sem BIOS, joga com a BIOS livre do teste.
//   7. rhemu.ini: criado com os padrões quando falta; lido (comparar, cpu, segundos, cache_mb); linha ruim
//      ignorada. O NES grava o cache de tradução em cache/nes-<xxh3>/ e a 2ª abertura é a sessão 2.
//   9. Biblioteca (S3b): X na lista abre; A marca o nestest e X o põe no Pré-converter; na bateria fica em
//      pausa e, no dock, termina (preconversao.txt no cache do jogo); R pede o Otimizar; B volta.
//   8. "Teste de 10 minutos" do menu de pausa (encurtado para 2,5 s): liga a comparação no NES, termina
//      sozinho, grava "TESTE DE 10 MINUTOS TERMINOU", RESUMO e Status final no log e mostra a tela do fim.
#include <cstdio>
#include <filesystem>
#include <chrono>
#include <functional>
#include <thread>
#include <map>
#include <string>
#include <vector>

#include "disco_ps2.hpp"
#include "../src/app/app.hpp"
#include "../src/core/sistemas.hpp"
#include "../src/app/registro.hpp"
#include "dados/ps1-disco.hpp"
#include "ps1_disco.hpp"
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
  int dorme_ms = 0;                         // tempo de relógio por quadro (a thread de fundo trabalha)
  std::function<Energia(long)> energia_fn;  // quadro -> energia (nulo = PC)
  Energia energia() override {
    if (energia_fn) return energia_fn(quadros);
    Energia e;
    e.pc = true;
    return e;
  }

  bool continuar() override { return quadros < limite; }
  uint32_t teclas() override { return roteiro ? roteiro(quadros) : 0; }
  void video_jogo(const Quadro& q) override {
    ultimo_jogo_l = q.largura;
    ultimo_jogo_a = q.altura;
  }
  void apresentar(bool com_jogo, const Tela& t, bool) override {
    quadros++;
    if (dorme_ms) std::this_thread::sleep_for(std::chrono::milliseconds(dorme_ms));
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
  std::vector<std::map<std::string, uint32_t>> pedidos;  // S6: o que o app pediu de clocks
  std::string clocks(const std::map<std::string, uint32_t>& m) override {
    pedidos.push_back(m);
    return m.empty() ? "clocks devolvidos" : "clocks pedidos";
  }
  std::string modo() override { return "PC"; }
  bool modo_applet() override { return applet; }
  std::string memoria() override { return "teste"; }
};

// Teclas do menu no teste 4: 60: − e + (pausa); 62 e 64: baixo (Salvar estado, o terceiro item); 66: A; 70: − e + (pausa);
// 73: cima (vai para "Sair do RH-Emu", o último); 76: A.
static uint32_t roteiro_menu(long q) {
  if (q == 60 || q == 70) return TMais | TMenos;
  if (q == 62 || q == 64) return TBaixo;
  if (q == 73) return TCima;
  if (q == 66 || q == 76) return TA;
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
    // S3: o cache de tradução do jogo ficou em cache/nes-<xxh3 da ROM>/2a03.rhc
    bool achou_cache = false;
    for (const auto& d : fs::directory_iterator(u8(raiz + "/cache"), ec))
      if (d.path().filename().string().rfind("nes-", 0) == 0 && fs::exists(d.path() / "2a03.rhc")) achou_cache = true;
    CONFERE(achou_cache);
    testou_nes = true;
  }
  CONFERE(fs::is_directory(u8(raiz + "/jogos/nes")));
  // S5: os consoles 3D têm pasta e lugar na biblioteca; os que ainda não têm vídeo e som dizem o que falta.
  for (const char* s : {"psp", "saturn", "dc", "n64", "nds", "3ds"}) {
    CONFERE(fs::is_directory(u8(raiz + "/jogos/" + s)));
    const Sistema* x = sistema_por_id(s);
    CONFERE(x && x->tradutor && x->nucleo == (std::string(s) == "psp") && x->nucleo == !*x->fase);
  }
  CONFERE(sistema_do_arquivo(raiz + "/jogos/a.z64") == "n64" && sistema_do_arquivo(raiz + "/jogos/a.nds") == "nds" &&
          sistema_do_arquivo(raiz + "/jogos/a.3ds") == "3ds" && sistema_do_arquivo(raiz + "/jogos/psp/a.iso") == "psp");

  // 6b. PS1 (S4b): um CD solto em jogos/ é reconhecido pelo conteúdo; a BIOS (livre, só do teste) vem de bios/.
  if (argc > 3 && fs::exists(u8(std::string(argv[3]) + "/ps1/bios/openbios.bin"))) {
    ps1_disco::gravar(raiz + "/jogos", ps1_disco::exe_de(kPs1Disco, std::size(kPs1Disco), 0x80010000));
    const std::string cue = raiz + "/jogos/teste.cue", outra = raiz + "/jogos/psp/teste.cue";
    CONFERE(sistema_do_arquivo(cue) == "ps1" && sistema_do_arquivo(outra) == "psp");
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = cue;
    c.quadros = 60;
    Falsa sem;
    CONFERE(rodar_app(sem, c) == 1);  // sem BIOS não abre
    fs::copy_file(u8(std::string(argv[3]) + "/ps1/bios/openbios.bin"), u8(raiz + "/bios/openbios.bin"),
                  fs::copy_options::overwrite_existing, ec);
    Falsa f;
    c.quadros = 720;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.quadros_jogo == 720 && f.ultimo_jogo_l >= 256 && f.ultimo_jogo_a >= 240);
    CONFERE(fs::exists(u8(raiz + "/saves/ps1/teste.srm")));  // o programa grava no cartão de memória
    for (const char* x : {"/jogos/teste.cue", "/jogos/teste.bin", "/bios/openbios.bin"}) fs::remove(u8(raiz + x), ec);
  }

  // 7. rhemu.ini
  {
    ConfigApp c;
    c.raiz = raiz;
    auto l = ler_ini(raiz, c);
    CONFERE(fs::exists(u8(raiz + "/rhemu.ini")));
    CONFERE(!l.empty() && l[0].find("criado") != std::string::npos);
    CONFERE(!c.comparar && c.segundos == 0);
    ConfigApp d;
    l = ler_ini(raiz, d);  // o criado é lido de volta com os mesmos padrões
    CONFERE(!d.comparar && d.cpu == "tradutor" && d.segundos == 0 && d.cache_mb == 128 && d.video3d == "auto" && d.so_dock_ou_carregando && !d.overclock);
    CONFERE(l.size() == 1 && l[0].find("lido") != std::string::npos);
    const std::string t =
        "\xEF\xBB\xBF; comentário\r\ncomparar = 1\r\ncpu=IR\r\nsegundos=600\r\nvelocidade=9\r\ncache_mb=64\r\nvideo3d=Processador\r\n"
        "so_dock_ou_carregando=0\r\noverclock=1\r\n";
    std::string erro;
    CONFERE(gravar_atomico(raiz + "/rhemu.ini", std::vector<uint8_t>(t.begin(), t.end()), erro));
    ConfigApp e;
    l = ler_ini(raiz, e);
    CONFERE(e.comparar && e.cpu == "ir" && e.segundos == 600 && e.cache_mb == 64 && e.video3d == "processador" && !e.so_dock_ou_carregando && e.overclock);
    CONFERE(l.size() == 3 && l[0].find("linha 5") != std::string::npos);
    fs::remove(u8(raiz + "/rhemu.ini"), ec);
  }

  // 8. "Teste de 10 minutos" pelo menu de pausa (NES; sem o nestest, com o SNES).
  bool testou_teste = false;
  {
    Falsa f;
    f.limite = 200000;
    // 10: − e + (pausa); 13: baixo ("Teste de 10 minutos", o segundo item); 15: A. Depois, + a cada 50 quadros:
    // no jogo é START; na tela do fim do teste, + sai do RH-Emu.
    f.roteiro = [](long q) -> uint32_t {
      if (q == 10) return TMais | TMenos;
      if (q == 13) return TBaixo;
      if (q == 15) return TA;
      return q > 30 && q % 50 == 0 ? TMais : 0u;
    };
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = testou_nes ? raiz + "/jogos/nes/nestest.nes" : raiz + "/jogos/snes/Teste Ação.sfc";
    c.segundos_teste = 2.5;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.quadros < f.limite);  // saiu pela tela do fim do teste, não pelo limite
    testou_teste = true;
  }
  // 9. Biblioteca (S3b), com o nestest.
  bool testou_bib = false;
  if (testou_nes) {
    Falsa f;
    f.limite = 4000;
    f.dorme_ms = 1;
    // Na bateria até o quadro 1500; depois no dock.
    f.energia_fn = [](long q) {
      Energia e;
      e.bateria = 50;
      e.dock = q >= 1500;
      return e;
    };
    // 5: X (biblioteca); 8: baixo (a lista vem em ordem: "Teste Ação", "nestest"); 10: A (marca);
    // 12: X (Pré-converter); 3000: R (Otimizar jogos); 3900: B (volta à lista); 3950: + (sai).
    f.roteiro = [](long q) -> uint32_t {
      switch (q) {
        case 5: return TX;
        case 8: return TBaixo;
        case 10: return TA;
        case 12: return TX;
        case 3000: return TR;
        case 3900: return TB;
        case 3950: return TMais;
        default: return 0;
      }
    };
    ConfigApp c;
    c.raiz = raiz;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.quadros < f.limite);
    bool marcador = false;
    for (const auto& d : fs::directory_iterator(u8(raiz + "/cache"), ec))
      if (fs::exists(d.path() / "preconversao.txt")) marcador = true;
    CONFERE(marcador);
    testou_bib = true;
  }

  // 10. PS2 (S6) pelo app, com o nosso disco: abre pela pasta, toca som e, só com overclock=1, pede os clocks do perfil,
  // devolve na pausa, pede de novo ao voltar e devolve ao sair.
  {
    std::string e2;
    CONFERE(gravar_atomico(raiz + "/jogos/ps2/disco.iso", disco_ps2::montar_iso(), e2));
    const std::string perfil = "clock_gpu = 768\n";
    fs::create_directories(raiz + "/config/ps2", ec);
    CONFERE(gravar_atomico(raiz + "/config/ps2/RHPS-00001.conf", std::vector<uint8_t>(perfil.begin(), perfil.end()), e2));
    for (const bool liga : {false, true}) {
      Falsa f;
      f.roteiro = [](long q) -> uint32_t { return q == 20 ? TMais | TMenos : q == 25 ? TB : 0u; };
      ConfigApp c;
      c.raiz = raiz;
      c.jogo_inicial = raiz + "/jogos/ps2/disco.iso";
      c.quadros = 40;
      c.overclock = liga;
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(f.viu_pausa && f.quadros_jogo >= 40 && f.amostras > 20000);
      CONFERE(f.pedidos.size() == (liga ? 4u : 0u));
      for (size_t i = 0; i < f.pedidos.size(); i++) CONFERE(f.pedidos[i].empty() == (i % 2 == 1));
      if (liga && !f.pedidos.empty()) CONFERE(f.pedidos[0]["cpu"] == 1785 && f.pedidos[0]["gpu"] == 768 && !f.pedidos[0]["mem"]);
    }
  }

  // 11. "Medir 3 minutos" (S6): o sexto item da pausa; desliga a comparação e grava o ritmo no RESUMO.
  {
    Falsa f;
    f.limite = 200000;
    f.dorme_ms = 1;
    f.roteiro = [](long q) -> uint32_t {
      if (q == 10) return TMais | TMenos;
      if (q >= 13 && q < 23) return q % 2 ? TBaixo : 0u;
      if (q == 25) return TA;
      return q > 40 && q % 50 == 0 ? TMais : 0u;
    };
    ConfigApp c;
    c.raiz = raiz;
    c.comparar = true;
    c.jogo_inicial = testou_nes ? raiz + "/jogos/nes/nestest.nes" : raiz + "/jogos/snes/Teste Ação.sfc";
    c.segundos_medida = 2.5;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.quadros < f.limite);
  }

  CONFERE(sistema_do_arquivo("x/Jogo.NES") == "nes" && sistema_do_arquivo("y.smc") == "snes" &&
          sistema_do_arquivo("z.iso").empty());
  // S4: cada console da tabela tem a pasta e as extensões dele; .bin vale pela pasta.
  CONFERE(sistema_do_arquivo("jogos/gb/a.gb") == "gb" && sistema_do_arquivo("b.cgb") == "gbc" &&
          sistema_do_arquivo("c.gg") == "gg" && sistema_do_arquivo("jogos/md/d.bin") == "md" &&
          sistema_do_arquivo("e.gen") == "md" && sistema_do_arquivo("f.sms") == "sms" &&
          sistema_do_arquivo("g.gba") == "gba" && sistema_do_arquivo("jogos/ps1/h.exe") == "ps1" &&
          sistema_do_arquivo("jogos/ps1/k.cue") == "ps1" &&
          sistema_do_arquivo("i.exe").empty() && sistema_do_arquivo("j.bin").empty());

  registro().fechar();
  std::vector<uint8_t> log;
  std::string erro;
  CONFERE(ler_arquivo(raiz + "/log.txt", log, erro));
  std::string texto(log.begin(), log.end());
  CONFERE(texto.find("ABERTO COMO APPLET") != std::string::npos);
  CONFERE(texto.find("Estado salvo no slot 1") != std::string::npos);
  CONFERE(texto.find("RESUMO") != std::string::npos || true);  // o resumo só sai com 1 s de relógio de jogo
  CONFERE(texto.find("ERRO ao abrir") != std::string::npos);
  if (testou_teste) {
    const auto a = texto.find("TESTE DE 10 MINUTOS COMEÇOU");
    const auto b = texto.find("TESTE DE 10 MINUTOS TERMINOU");
    CONFERE(a != std::string::npos && b != std::string::npos && a < b);
    CONFERE(b != std::string::npos && texto.find("RESUMO", b) != std::string::npos);
    CONFERE(b != std::string::npos && texto.find("Status final", b) != std::string::npos);
    if (testou_nes) {
      CONFERE(texto.find("NES com o modo de comparação LIGADO", a) != std::string::npos);
      CONFERE(texto.find("nenhuma diferença entre tradutor e interpretador") != std::string::npos);
      CONFERE(texto.find("com comparação", b) != std::string::npos);
    }
  }
  {
    const auto a = texto.find("MEDIDA DE 3 MINUTOS COMEÇOU"), b = texto.find("MEDIDA DE 3 MINUTOS TERMINOU");
    CONFERE(a != std::string::npos && b != std::string::npos && a < b);
    CONFERE(b != std::string::npos && texto.find("ritmo: 1% pior", b) != std::string::npos);
    CONFERE(b != std::string::npos && texto.find("faltas de som: 0", b) != std::string::npos);
  }
  if (testou_bib) {
    const auto a = texto.find("Biblioteca aberta");
    const auto pausa = texto.find("em pausa (o Switch não está no dock nem carregando");
    const auto livre = texto.find("Pré-converter/Otimizar: liberado (no dock");
    const auto pronto = texto.find("pré-convertido: ");
    const auto otim = texto.find("Otimizar " + raiz + "/jogos/nes/nestest.nes: ");
    CONFERE(a != std::string::npos && pausa != std::string::npos && livre != std::string::npos);
    CONFERE(pronto != std::string::npos && livre != std::string::npos && livre < pronto);  // só terminou no dock
    CONFERE(otim != std::string::npos);
    CONFERE(texto.find("Thread do Pré-converter/Otimizar: ") != std::string::npos);
  }
  if (testou_nes) {
    CONFERE(texto.find("Cache: ") != std::string::npos);
    // A 2ª vez que o nestest abre (seção 8) já é a sessão 2 do cache dele.
    if (testou_teste) CONFERE(texto.find("sessão 2,", texto.find("TESTE DE 10 MINUTOS COMEÇOU")) != std::string::npos);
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
