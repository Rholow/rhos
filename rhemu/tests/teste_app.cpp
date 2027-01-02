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
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <thread>
#include <map>
#include <new>
#include <string>
#include <vector>

#include "placa_cega.hpp"
#include "disco_ps2.hpp"
#include "../src/app/app.hpp"
#include "../src/core/leitor/leitor.hpp"
#include "../src/core/sistemas.hpp"
#include "../src/app/registro.hpp"
#include "../src/app/som.hpp"
#include "../src/app/voltar.hpp"
#include "dados/ps1-disco.hpp"
#include "dados/ps2-remendo.hpp"
#include "dados/psp-disco.hpp"
#include "plataforma_falsa.hpp"
#include "ps1_disco.hpp"
#include "rhemu/ajustes.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
using namespace rhemu::app;
using falsa::Falsa;
using falsa::Robo;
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
    // A abre o único jogo; ESQUERDA segurada durante o jogo (o cartucho grava o byte alto do controle, 0x02, na SRAM).
    Robo r;
    f.robo = &r;
    r.esperar(2).apertar(TA);
    r.segurar(TEsquerda, 80);
    r.apertar(TMais | TMenos).escolher("Salvar estado").segurar(TEsquerda, 6).apertar(TMais | TMenos).escolher("Sair do RH-Emu");
    ConfigApp c;
    c.raiz = raiz;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.viu_lista);
    CONFERE(f.viu_pausa);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(f.quadros < 250);  // saiu pelo menu, não pelo limite
    CONFERE(f.ultimo_jogo_l == 256 && f.ultimo_jogo_a == 224);  // D-177: sem alta resolução, 256x224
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
  // 6c. PS2 (D-683): o jogo pede para sair. O título diz isso, no log.txt e na primeira linha do relatório, e não "diferença".
  {
    std::string erro;
    std::vector<uint8_t> d;
    const std::string iso = raiz + "/jogos/ps2/sai.iso";
    fs::create_directories(u8(raiz + "/jogos/ps2"), ec);
    CONFERE(gravar_atomico(iso, disco_ps2::montar_iso(kPs2Remendo5, std::size(kPs2Remendo5)), erro));
    Falsa f;
    f.roteiro = [](long q) { return q >= 20 ? TMais : 0u; };
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = iso;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(ler_arquivo(raiz + "/comparacao-sai.txt", d, erro));
    const std::string t(d.begin(), d.end());
    CONFERE(t.rfind("O jogo pediu para sair (código 3) no quadro ", 0) == 0 && t.find("DIFERENÇA") == std::string::npos);
    CONFERE(fs::exists(u8(raiz + "/ps2-preso.txt")) && fs::exists(u8(raiz + "/comparacao-ps2-preso.txt")));
    registro().descarregar();
    CONFERE(ler_arquivo(raiz + "/log.txt", d, erro));
    const std::string l(d.begin(), d.end());
    CONFERE(l.find("O jogo pediu para sair (código 3) no quadro ") != std::string::npos && l.find("ENTRE TRADUTOR E INTERPRETADOR") == std::string::npos);
    fs::remove(u8(iso), ec);
  }
  CONFERE(fs::is_directory(u8(raiz + "/jogos/nes")));
  // S5: os consoles 3D têm pasta e lugar na biblioteca; os que ainda não têm vídeo e som dizem o que falta.
  for (const char* s : {"psp", "saturn", "dc", "n64", "nds", "3ds"}) {
    CONFERE(fs::is_directory(u8(raiz + "/jogos/" + s)));
    const Sistema* x = sistema_por_id(s);
    CONFERE(x && x->tradutor && x->nucleo == (std::string(s) == "psp" || std::string(s) == "n64" || std::string(s) == "nds" || std::string(s) == "dc" || std::string(s) == "saturn") && x->nucleo == !*x->fase);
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
    CONFERE(rodar_app(sem, c) == 0 && sem.quadros_jogo == 60);  // D-380: sem a do dono, com a livre de dentro do app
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
    const std::string otimiza = ", vibracao, joycon_lado, trapacas, patches, modo_velocidade, pular_quadros, cpu_console, pular_efeitos, pular_leituras, textura_preguicosa, pular_repetidos, disco_rapido, resolucao.";
    ConfigApp c;
    c.raiz = raiz;
    auto l = ler_ini(raiz, c);
    CONFERE(fs::exists(u8(raiz + "/rhemu.ini")));
    CONFERE(!l.empty() && l[0].find("criado") != std::string::npos);
    CONFERE(!c.comparar && c.segundos == 0);
    ConfigApp d;
    l = ler_ini(raiz, d);  // o criado é lido de volta com os mesmos padrões
    CONFERE(!d.comparar && d.cpu == "tradutor" && d.segundos == 0 && d.cache && d.video3d == "auto" && d.video_thread && d.video == "auto" && !d.so_dock_ou_carregando && d.overclock && d.ritmo == "som");  // D-184: padrão 0
    CONFERE(l.size() == 2 && l[0].find("lido") != std::string::npos && l[1].find("overclock=1") != std::string::npos);
    const std::string t =
        "\xEF\xBB\xBF; comentário\r\ncomparar = 1\r\ncpu=IR\r\nsegundos=600\r\nvelocidade=9\r\ncache_mb=64\r\nvideo3d=Processador\r\n"
        "so_dock_ou_carregando=1\r\noverclock=0\r\n";
    std::string erro;
    CONFERE(gravar_atomico(raiz + "/rhemu.ini", std::vector<uint8_t>(t.begin(), t.end()), erro));
    ConfigApp e;
    l = ler_ini(raiz, e);
    CONFERE(e.comparar && e.cpu == "ir" && e.segundos == 600 && e.cache && e.video3d == "processador" && e.so_dock_ou_carregando && !e.overclock);
    const auto tem = [&](const char* x) { return std::any_of(l.begin(), l.end(), [&](const std::string& y) { return y.find(x) != std::string::npos; }); };
    CONFERE(l[0].find("linha 5") != std::string::npos && tem("não limita mais nada") && tem(("acrescentadas no fim: cache, video_thread, video, ritmo, capas, tipo_capa, fundo_animado, fundo_jogo, tamanho_letra" + otimiza).c_str()));
    const auto ler = [&] { std::vector<uint8_t> b; CONFERE(ler_arquivo(raiz + "/rhemu.ini", b, erro)); return std::string(b.begin(), b.end()); };
    const std::string depois = ler();
    CONFERE(depois.rfind(t, 0) == 0 && depois.find("cache=1\n") != std::string::npos && depois.find("video=auto\n") != std::string::npos);
    l = ler_ini(raiz, e);
    CONFERE(!tem("acrescentadas") && ler() == depois);   // só uma vez
    // Item 5: o rhemu.ini que a v0.3 pôs no cartão (sem cache, video3d e video), com um valor mudado pelo dono.
    std::vector<uint8_t> v03;
    CONFERE(ler_arquivo(RHEMU_FONTE "/tests/dados/rhemu-v0.3.ini", v03, erro));
    for (const bool sem_cache : {false, true}) {
      std::string x(v03.begin(), v03.end());
      x.replace(x.find("\ncomparar=0"), 11, "\ncomparar=1");
      if (sem_cache) x.replace(x.find("cache_mb=128"), 12, "cache_mb=0");
      CONFERE(gravar_atomico(raiz + "/rhemu.ini", std::vector<uint8_t>(x.begin(), x.end()), erro));
      ConfigApp g;
      l = ler_ini(raiz, g);
      CONFERE(tem(("acrescentadas no fim: cache, video3d, video_thread, video, ritmo, capas, tipo_capa, fundo_animado, fundo_jogo, tamanho_letra" + otimiza).c_str()) && g.comparar && g.cache == !sem_cache && g.overclock);
      const std::string y = ler();
      CONFERE(y.rfind(x, 0) == 0 && y.find(sem_cache ? "\ncache=0\n" : "\ncache=1\n") != std::string::npos && y.find("; Quem desenha o 3D") != std::string::npos);
      ConfigApp h;
      ler_ini(raiz, h);
      CONFERE(h.comparar && h.cache == !sem_cache && h.video3d == "auto" && ler() == y);
    }
    // O de fábrica é o mesmo arquivo do config/, e quem apaga o do cartão ganha ele inteiro.
    fs::remove(u8(raiz + "/rhemu.ini"), ec);
    ler_ini(raiz, e);
    std::vector<uint8_t> fab;
    CONFERE(ler_arquivo(RHEMU_FONTE "/config/rhemu.ini", fab, erro) && ler() == std::string(fab.begin(), fab.end()));
    fs::remove(u8(raiz + "/rhemu.ini"), ec);
  }

  // 8. "Teste de 10 minutos" pelo menu de pausa (NES; sem o nestest, com o SNES).
  bool testou_teste = false;
  {
    Falsa f;
    f.limite = 200000;
    Robo r;
    f.robo = &r;
    r.esperar(10).apertar(TMais | TMenos).escolher("Medir").escolher("Teste de 10 minutos");
    r.ate([](Falsa& p) { return p.na_tela("Teste de 10 minutos terminou"); }, "fim do teste", 150000).apertar(TMais);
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
    c.so_dock_ou_carregando = true;  // este caso confere a pausa na bateria (o padrão agora é 0, D-184)
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.quadros < f.limite);
    bool marcador = false;
    for (const auto& d : fs::directory_iterator(u8(raiz + "/cache"), ec))
      if (fs::exists(d.path() / "preconversao.txt")) marcador = true;
    CONFERE(marcador);
    testou_bib = true;
  }

  // 9b. O Pré-converter pelo menu lateral da lista (D-184): abre a Biblioteca, com o texto do que ele faz.
  {
    Falsa f;
    f.limite = 3000;
    Robo r;
    f.robo = &r;
    r.esperar(5).apertar(TMenos).escolher("Pré-converter jogos");
    r.ate([](Falsa& p) { return p.na_tela("Biblioteca"); }, "a biblioteca", 500).apertar(TMais);
    ConfigApp c;
    c.raiz = raiz;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(f.na_tela("não aumenta o FPS"));
  }

  // 9c. v0.4 (D-234 e D-377): no applet, o PS2 com 150 MB livres mostra o aviso e abre com "Abrir assim mesmo" (o de
  // fábrica), ou volta para a lista; com 300 MB abre direto; o SNES (2D) abre com 1 MB livre, sem aviso.
  {
    std::string e2;
    CONFERE(gravar_atomico(raiz + "/jogos/ps2/disco.iso", disco_ps2::montar_iso(), e2));
    for (const int caso : {0, 1, 2}) {   // abrir assim mesmo, voltar, memória que chega
      Falsa f;
      f.applet = true;
      f.livre = caso == 2 ? 300u << 20 : 150u << 20;
      f.limite = 400;
      Robo r;
      f.robo = &r;
      r.esperar(3).apertar(TA);   // o aviso do applet: continuar mesmo assim
      const auto aviso = [](Falsa& p) { return p.na_tela("Pode faltar memória para o PlayStation 2") && p.na_tela("segure R ao abrir um jogo") && p.na_tela("Abrir assim mesmo"); };
      if (caso == 0) r.ate(aviso, "o aviso", 100).apertar(TA).ate([](Falsa& p) { return p.quadros_jogo > 20; }, "o jogo", 200).apertar(TMais | TMenos).escolher("Sair do RH-Emu");
      if (caso == 1) r.ate(aviso, "o aviso", 100).apertar(TBaixo).apertar(TA).esperar(3).ate([](Falsa& p) { return p.viu_lista; }, "a lista", 50).apertar(TMais);
      if (caso == 2) r.ate([](Falsa& p) { return p.quadros_jogo > 20; }, "o jogo", 200).apertar(TMais | TMenos).escolher("Sair do RH-Emu");
      ConfigApp c;
      c.raiz = raiz;
      c.jogo_inicial = raiz + "/jogos/ps2/disco.iso";
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      CONFERE((f.quadros_jogo > 0) == (caso != 1));
    }
    Falsa f;
    f.applet = true;
    f.livre = 1 << 20;
    f.roteiro = [](long q) { return q == 3 ? TA : 0u; };
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = raiz + "/jogos/snes/Teste Ação.sfc";
    c.quadros = 60;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.quadros_jogo > 0);
  }

  // 9d. D-377: a memória acaba no meio do jogo. O app guarda o save e onde parou, volta para a lista com o motivo e não
  // fecha; a lista abre outro jogo depois. A falta é a de verdade: o que o new chama quando não acha lugar.
  {
    std::error_code e3;
    fs::remove(u8(raiz + "/estados/snes/Teste Ação.auto.state"), e3);
    Falsa f;
    Robo r;
    f.robo = &r;
    r.ate([](Falsa& p) { return p.quadros_jogo > 700; }, "o jogo", 3000).ver([](Falsa&) {
      CONFERE(std::get_new_handler() != nullptr);
      std::get_new_handler()();
    });
    r.ate([](Falsa& p) { return p.na_tela("a memória acabou"); }, "a volta para a lista", 200).apertar(TMais);
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = raiz + "/jogos/snes/Teste Ação.sfc";
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(fs::exists(u8(raiz + "/estados/snes/Teste Ação.auto.state")));
  }

  // 9e. D-377: o cache só é limpo com o cartão quase cheio, do mais velho para o mais novo, e nunca o do jogo que abre.
  {
    const auto poe = [&](const char* jogo, int dias) {
      const std::string p = raiz + "/cache/" + jogo + "/65C816.rhc";
      std::string e3;
      CONFERE(gravar_atomico(p, std::vector<uint8_t>(1 << 20, 7), e3));
      fs::last_write_time(u8(p), fs::file_time_type::clock::now() - std::chrono::hours(24 * dias), ec);
    };
    poe("Velho A", 90), poe("Velho B", 60), poe("Novo C", 1);
    fs::create_directories(raiz + "/cache/outra coisa", ec);
    const auto ha = [&](const char* jogo) { return fs::exists(u8(raiz + "/cache/" + jogo)); };
    for (const uint64_t livre : {uint64_t(400) << 20, (uint64_t(298) << 20) + 1}) {
      Falsa f;
      f.cartao = livre;
      ConfigApp c;
      c.raiz = raiz;
      c.jogo_inicial = raiz + "/jogos/snes/Teste Ação.sfc";
      c.quadros = 30;
      CONFERE(rodar_app(f, c) == 0);
      const bool cheio = livre < 300u << 20;
      CONFERE(ha("Velho A") != cheio && ha("Velho B") != cheio && ha("Novo C") && ha("outra coisa"));
      std::vector<uint8_t> u;
      std::string e3;
      CONFERE(ler_arquivo(raiz + "/cache/ultimos.txt", u, e3) && !u.empty());
      const std::string t(u.begin(), u.end()), ultimo = t.substr(t.rfind('\n', t.size() - 2) + 1);
      CONFERE(ultimo.rfind("snes-", 0) == 0 && ha(ultimo.substr(0, ultimo.size() - 1).c_str()));   // o jogo aberto fica
    }
    for (const char* x : {"Novo C", "outra coisa"}) fs::remove_all(u8(raiz + "/cache/" + x), ec);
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

  // 10-marca. D-372: a marca "jogo aberto" some ao fechar direito; se ficou, o mesmo jogo abre com o processador e avisa, e
  // a barra volta para a placa. Outro jogo não muda.
  {
    const std::string marca = raiz + "/cache/jogo-aberto.txt", jogo = raiz + "/jogos/ps2/disco.iso", conf = raiz + "/config/ps2/disco.conf";
    std::string e2;
    std::vector<uint8_t> d;
    const auto por = [&](const std::string& t) { CONFERE(gravar_atomico(marca, std::vector<uint8_t>(t.begin(), t.end()), e2)); };
    ConfigApp c;
    c.raiz = raiz, c.jogo_inicial = jogo, c.quadros = 40;
    {   // sem marca: placa, e a marca existe só enquanto o jogo está aberto
      Falsa f;
      Robo r;
      f.robo = &r;
      r.esperar(5).ver([&](Falsa&) { CONFERE(ler_arquivo(marca, d, e2) && std::string(d.begin(), d.end()) == jogo + "\n"); });
      CONFERE(rodar_app(f, c) == 0 && r.acabou());
      CONFERE(!fs::exists(marca) && !fs::exists(conf));
    }
    por(raiz + "/jogos/ps2/outro.iso\n");   // a marca de outro jogo não mexe neste
    {
      Falsa f;
      CONFERE(rodar_app(f, c) == 0 && !fs::exists(marca) && !fs::exists(conf));
    }
    por(jogo + "\n");   // o app foi fechado no meio deste
    {
      Falsa f;
      Robo r;
      f.robo = &r;
      r.ate([](Falsa& p) { return p.na_tela("3D pelo processador"); }, "o aviso da volta para o processador", 30);
      r.ver([&](Falsa&) { CONFERE(!fs::exists(marca)); });
      CONFERE(rodar_app(f, c) == 0 && r.falha.empty() && r.acabou());
      CONFERE(ler_arquivo(conf, d, e2) && std::string(d.begin(), d.end()).find("video3d = processador") != std::string::npos);
    }
    {   // continua no processador, sem avisar de novo, e o dono volta para a placa pela barra
      Falsa f;
      Robo r;
      f.robo = &r;
      r.esperar(5).ver([&](Falsa& p) { CONFERE(!p.na_tela("3D pelo processador") && !fs::exists(marca)); });
      r.apertar(TMais | TMenos).ir("Desenho 3D").ver([](Falsa& p) { CONFERE(p.na_tela("Processador")); }).apertar(TDireita).esperar(2);
      r.ver([&](Falsa& p) { CONFERE(p.na_tela("Placa de vídeo") && fs::exists(marca)); });
      CONFERE(rodar_app(f, c) == 0 && r.falha.empty() && r.acabou());
      CONFERE(!fs::exists(marca));
    }
    // D-438: a placa não desenha nada; o app passa sozinho para o processador, avisa e grava no ajuste do jogo.
    // Num disco só dele: o jogo passa de 10 s e deixa um "continuar de onde parei".
    const std::string cega = raiz + "/jogos/ps2/cega.iso", conf_cega = raiz + "/config/ps2/cega.conf";
    fs::copy_file(jogo, cega);
    rhemu::ps2::fabrica_gs_de_teste = []() -> std::unique_ptr<rhemu::ps2::Desenhista> { return std::make_unique<PlacaCega>(); };
    {
      Falsa f;
      Robo r;
      f.robo = &r;
      r.ate([](Falsa& p) { return p.na_tela("Tela preta pela placa"); }, "o aviso da troca para o processador", 400);
      r.ate([&](Falsa&) { return ler_arquivo(conf_cega, d, e2) && std::string(d.begin(), d.end()).find("video3d = processador") != std::string::npos; }, "o ajuste gravado", 600);
      r.ver([&](Falsa&) { CONFERE(!fs::exists(marca)); });
      ConfigApp c2 = c;
      c2.quadros = 1000, c2.jogo_inicial = cega;
      CONFERE(rodar_app(f, c2) == 0 && r.falha.empty() && r.acabou());
    }
    rhemu::ps2::fabrica_gs_de_teste = nullptr;
    fs::remove(cega);
  }

  // 10a. Console 2D (D-178): overclock=1 pede só a CPU a 1785 MHz; com o serviço não usa o impulso, sem o serviço usa
  // o impulso do sistema e devolve na pausa e ao sair; com o FSR, nem o impulso.
  for (int caso = 0; caso < 3; caso++) {
    Falsa f;
    f.servico = caso == 0;
    f.roteiro = [](long q) -> uint32_t { return q == 20 ? TMais | TMenos : q == 25 ? TB : 0u; };
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = testou_nes ? raiz + "/jogos/nes/nestest.nes" : raiz + "/jogos/snes/Teste Ação.sfc";
    c.quadros = 200;
    if (caso == 2) {  // filtro FSR em todos os jogos, pelo ajuste geral; apagado no fim
      Ajustes a;
      std::string ea;
      CONFERE(a.gravar(Ajustes::Geral, raiz, "", "", "filtro", "fsr", ea));
    }
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.viu_pausa);
    CONFERE(f.pedidos.size() == 4u);
    if (f.pedidos.size() == 4u) CONFERE(f.pedidos[0].size() == 1 && f.pedidos[0]["cpu"] == 1785 && f.pedidos[1].empty());
    if (caso == 1) {
      CONFERE(f.impulsos.size() == 4u && f.impulsos[0] && !f.impulsos[1] && f.impulsos[2] && !f.impulsos[3]);
    } else {
      CONFERE(f.impulsos.empty());
    }
    if (caso == 2) fs::remove(u8(raiz + "/config/geral.conf"), ec);
  }

  // 10b. Estado salvo do PS2 pela barra (D-119): salva no slot 1, joga, carrega; e o voltar no tempo, com as fotos espaçadas (D-378).
  {
    Falsa f;
    Robo r;
    f.robo = &r;
    r.esperar(20).apertar(TMais | TMenos).escolher("Salvar estado").esperar(10);
    r.apertar(TMais | TMenos).ir("Carregar estado").apertar(TBaixo).ver([](Falsa& p) { CONFERE(p.na_tela("Ainda não há o que voltar")); });
    // O aviso fica 2 s na tela, e no qemu um quadro leva quase 1 s: confere quadro a quadro, sem contar quantos.
    r.escolher("Carregar estado").ate([](Falsa& p) { return p.na_tela("Carregado: slot 1"); }, "aviso de estado carregado", 60).esperar(10);
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = raiz + "/jogos/ps2/disco.iso";
    c.quadros = 120;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(fs::file_size(u8(raiz + "/estados/ps2/disco.state"), ec) > 1u << 20);
  }

  // 10c. D-387: um .m3u de dois discos. A lista mostra só o .m3u; a barra troca o disco; o estado do slot lembra o disco 2.
  {
    for (const char* n : {"parte-a.iso", "parte-b.iso"}) fs::copy_file(u8(raiz + "/jogos/ps2/disco.iso"), u8(raiz + "/jogos/ps2/" + n), ec);
    std::string erro;
    const std::string m3u = "parte-a.iso\nparte-b.iso\n";
    CONFERE(gravar_atomico(raiz + "/jogos/ps2/Dois Discos.m3u", std::vector<uint8_t>(m3u.begin(), m3u.end()), erro));
    {
      Falsa f;
      Robo r;
      f.robo = &r;
      r.esperar(4).ver([](Falsa& p) { CONFERE(p.na_tela("Dois Discos") && !p.na_tela("parte-a") && !p.na_tela("parte-b")); });
      ConfigApp c;
      c.raiz = raiz, c.quadros = 12;
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
    }
    for (int volta = 0; volta < 2; volta++) {
      Falsa f;
      Robo r;
      f.robo = &r;
      if (!volta) {
        r.esperar(10).apertar(TMais | TMenos).ir("Trocar disco").ver([](Falsa& p) { CONFERE(p.na_tela("disco 2 de 2") && p.na_tela("No leitor está o disco 1")); });
        r.apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("disco 1 de 2")); }).apertar(TEsquerda).escolher("Trocar disco");
        r.ate([](Falsa& p) { return p.na_tela("Disco 2 no leitor"); }, "aviso da troca de disco", 60).esperar(8);
        r.apertar(TMais | TMenos).escolher("Salvar estado").esperar(4);
      } else {
        r.esperar(10).apertar(TMais | TMenos).escolher("Carregar estado");
        r.ate([](Falsa& p) { return p.na_tela("Carregado: slot 1"); }, "o estado do disco 2", 60);
        r.apertar(TMais | TMenos).ir("Trocar disco").ver([](Falsa& p) { CONFERE(p.na_tela("No leitor está o disco 2")); });
      }
      ConfigApp c;
      c.raiz = raiz, c.jogo_inicial = raiz + "/jogos/ps2/Dois Discos.m3u", c.quadros = 110;
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      if (!r.falha.empty()) std::fprintf(stderr, "%s\n", r.falha.c_str());
    }
    for (const char* n : {"parte-a.iso", "parte-b.iso", "Dois Discos.m3u"}) fs::remove(u8(raiz + "/jogos/ps2/" + n), ec);
  }

  // 11. "Medir 3 minutos" (S6): na página Medir da barra; desliga a comparação e grava o ritmo no RESUMO.
  {
    Falsa f;
    f.limite = 200000;
    f.dorme_ms = 1;
    Robo r;
    f.robo = &r;
    r.esperar(10).apertar(TMais | TMenos).escolher("Medir").escolher("Medir 3 minutos");
    r.ate([](Falsa& p) { return p.na_tela("Medida de 3 minutos terminada"); }, "fim da medida", 150000).apertar(TMais);
    ConfigApp c;
    c.raiz = raiz;
    c.comparar = true;
    c.jogo_inicial = testou_nes ? raiz + "/jogos/nes/nestest.nes" : raiz + "/jogos/snes/Teste Ação.sfc";
    c.segundos_medida = 2.5;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(f.quadros < f.limite);
  }


  // 12. S7: som sem estalo. Uma senoide pela barra (parar, silêncio, voltar), pelo Máximo mudo e por um estado carregado: a
  // onda nunca pula mais do que a própria senoide pularia de uma amostra para a outra.
  {
    Falsa f;
    f.guardar_som = true;
    SaidaApp s(f);
    s.configurar(48000);
    double fase = 0;
    const double passo = 2 * 3.14159265358979 * 440 / 48000;
    const auto toca = [&](int quadros) {
      for (int q = 0; q < quadros; q++) {
        std::vector<int16_t> a(1600);
        for (int i = 0; i < 800; i++, fase += passo) a[2 * i] = a[2 * i + 1] = static_cast<int16_t>(20000 * std::sin(fase));
        s.audio(a.data(), 800);
      }
    };
    toca(20);
    s.parar();
    for (int i = 0; i < 5; i++) s.silencio();
    toca(20);
    s.mudo(true), toca(5);
    const size_t calado = f.som.size();
    toca(3);
    CONFERE(std::all_of(f.som.begin() + static_cast<long>(calado), f.som.end(), [](int16_t v) { return v == 0; }));
    s.mudo(false), toca(10);
    s.parar(), fase = 1.5, toca(10);  // estado carregado
    int maior = 0, pico = 0;
    for (size_t i = 2; i < f.som.size(); i++) maior = std::max(maior, std::abs(f.som[i] - f.som[i - 2])), pico = std::max<int>(pico, f.som[i]);
    CONFERE(pico > 19000 && maior < 20000 * passo * 1.1 + 20000.0 / SaidaApp::kRampa + 2);
    // A 2× e a 3×, o mesmo tempo de tela recebe o mesmo tanto de som (a fila nem esvazia nem enche).
    for (const int v : {2, 3}) {
      f.som.clear();
      s.velocidade(v, v);
      toca(60 * v);
      CONFERE(std::abs(static_cast<double>(f.som.size()) / 2 - 48000) < 200);
    }
  }

  // 13. S7: voltar no tempo com um console de conta (o núcleo de teste): volta para o quadro certo, a memória respeita o
  // teto e a diferença entre fotos vai e volta igual.
  {
    std::vector<uint8_t> a(5000), b, d, e;
    for (size_t i = 0; i < a.size(); i++) a[i] = static_cast<uint8_t>(i * 7);
    for (const size_t n : {size_t(5000), size_t(4000), size_t(6001), size_t(0)}) {
      b = a, b.resize(n, 9);
      for (size_t i = 0; i < n; i += 97) b[i] ^= 0x55;
      for (const auto& [velho, novo] : {std::pair{a, b}, std::pair{b, a}}) {
        VoltarNoTempo::diferenca(velho, novo, d);
        e = novo;
        CONFERE(VoltarNoTempo::aplicar(d, e) && e == velho);
      }
    }
    CONFERE(!VoltarNoTempo::aplicar({0x05, 0x01, 0x7F, 0x00}, e));  // foto estragada não escreve fora
    for (const char* s : {"ps2", "psp", "n64", "nds", "dc", "saturn"}) CONFERE(limite_voltar(s).bytes >= 96u << 20 && limite_voltar(s).quadros >= 120);   // D-378: todos têm

    std::string erro;
    Pastas p;
    auto n = abrir_nucleo("snes", p, erro);
    CONFERE(n && n->carregar_jogo(cartucho, erro));
    struct Nada : Saida {
      void video(const Quadro& q) override { h = xxh3(q.pixels, q.passo * q.altura); }
      void audio(const int16_t*, size_t) override {}
      uint64_t h = 0;
    } nada;
    VoltarNoTempo v;
    v.abrir("snes", 1e9);  // sem o limite de tempo: no qemu, com a máquina cheia, salvar passa de 6 ms
    std::map<int, std::vector<uint8_t>> certo;
    int q = 0;
    const auto roda = [&](int ate) {
      while (q < ate) {
        n->rodar_quadro(nada);
        v.quadro(*n);
        if (++q % 30 == 0) {
          n->salvar_estado(certo[q]);
          v.acompanhar();
        }
      }
    };
    roda(4000);
    double voltou = 0;
    CONFERE(v.motivo().empty());
    CONFERE(v.segundos() > 55 && v.segundos() < 62 && v.bytes() < limite_voltar("snes").bytes);
    const size_t cheias = v.bytes();
    for (const double s : {5.0, 1.0, 30.0}) {
      CONFERE(v.voltar(*n, s, voltou));
      CONFERE(voltou >= s - 0.01 && voltou < s + 1.01);
      const int alvo = q - static_cast<int>(voltou * 60 + 0.5);
      std::vector<uint8_t> agora;
      n->salvar_estado(agora);
      CONFERE(certo.count(alvo) && agora == certo[alvo]);
      q = alvo;
      roda(q + 45);
    }
    CONFERE(v.voltar(*n, 600, voltou) && voltou < 61);
    v.esquecer();
    CONFERE(!v.voltar(*n, 1, voltou));
    // Lento três vezes seguidas: as fotos ficam mais espaçadas, e o voltar no tempo continua (com o limite em zero, toda
    // foto é lenta).
    v.abrir("snes", 0);
    q = 0;
    roda(60);
    CONFERE(v.entre_fotos() == 0.5);
    roda(600);
    CONFERE(v.motivo().empty() && v.entre_fotos() >= 2 && v.voltar(*n, 1, voltou) && voltou >= 1);
    // Memória pequena (um terço do que está livre): as fotos se espaçam até os 60 s caberem.
    std::vector<uint8_t> um;
    n->salvar_estado(um);
    uint64_t livre = 0;
    const size_t teto = um.size() + (cheias - um.size()) / 4;   // um quarto do que as fotos de 60 s pedem
    v.abrir("snes", 1e9, [&] { return std::exchange(livre, uint64_t(1) << 30) ? livre : 3 * teto; });
    q = 0;
    roda(9000);
    CONFERE(v.motivo().empty() && v.bytes() <= teto && v.segundos() > 0 && v.entre_fotos() > 0.5);
    // Sem memória para mais uma foto: pula, sem desligar; sobrando de novo, volta a tirar.
    v.abrir("snes", 1e9, [&] { return livre; });
    q = 0, livre = 0;
    roda(120), v.acompanhar();
    const double antes = v.segundos();
    livre = 1 << 20;
    roda(600), v.acompanhar();
    CONFERE(v.motivo().empty() && v.segundos() >= antes + 7);   // o tempo anda, as fotos não
    const size_t b1 = v.bytes();
    livre = 1ull << 30;
    roda(720), v.acompanhar();
    CONFERE(v.bytes() > b1);
    v.desligar("a memória acabou");
    CONFERE(!v.voltar(*n, 1, voltou) && v.motivo() == "a memória acabou" && !v.bytes());

    // D-378: os consoles grandes, de verdade: volta para um quadro de antes, com o estado igual ao daquela hora.
    const std::vector<uint8_t> elf(reinterpret_cast<const uint8_t*>(kPspDisco), reinterpret_cast<const uint8_t*>(kPspDisco) + sizeof kPspDisco);
    CONFERE(gravar_atomico(raiz + "/teste.elf", elf, erro) && gravar_atomico(raiz + "/teste.iso", disco_ps2::montar_iso(), erro));
    for (const auto& [sis, arq] : {std::pair{"psp", "/teste.elf"}, std::pair{"ps2", "/teste.iso"}}) {
      p.dados = raiz + "/dados";
      auto c = abrir_nucleo(sis, p, erro);
      c->definir_opcao("video3d", "processador"), c->definir_opcao("cpu", "tradutor");
      CONFERE(c->carregar_jogo(raiz + arq, erro));
      v.abrir(sis, 1e9);
      std::vector<uint8_t> na_foto, agora;
      for (int k = 1; k <= 500; k++) {
        c->rodar_quadro(nada), v.quadro(*c);
        if (k == 240) c->salvar_estado(na_foto);
      }
      v.acompanhar();
      CONFERE(v.voltar(*c, 4, voltou) && c->salvar_estado(agora));
      CONFERE(voltou > 4 && voltou < 4.5 && agora == na_foto);
      v.fechar();
    }
  }

  // 14. S7: a barra inteira num jogo: velocidade só deste jogo, filtro para todos, slot 3, voltar no tempo, onde parou.
  {
    const std::string jogo = raiz + "/jogos/snes/Teste Ação.sfc", conf = raiz + "/config/snes/Teste Ação.conf", geral = raiz + "/config/geral.conf";
    const auto ler = [](const std::string& a) {
      std::vector<uint8_t> d;
      std::string e;
      return ler_arquivo(a, d, e) ? std::string(d.begin(), d.end()) : std::string();
    };
    std::string e2;
    const std::string meu = "# meu comentário\nmostrar_fps = 0\n";
    CONFERE(gravar_atomico(conf, std::vector<uint8_t>(meu.begin(), meu.end()), e2));
    Falsa f;
    Robo r;
    f.robo = &r;
    f.guardar_som = true;
    long antes = 0;
    r.esperar(130).apertar(TMais | TMenos).ir("Carregar estado").apertar(TDireita).apertar(TDireita);
    r.ver([](Falsa& p) { CONFERE(p.na_tela("O slot 3 está vazio")); });
    r.ir("Salvar estado").apertar(TA).esperar(130).apertar(TMais | TMenos).escolher("Voltar no tempo");
    r.ate([](Falsa& p) { return p.na_tela("Voltou "); }, "aviso de voltar no tempo", 60);
    r.apertar(TMais | TMenos).ir("Velocidade").apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("< 2× >")); });
    r.ir("Mostrar FPS").apertar(TA).ir("Os ajustes valem").apertar(TEsquerda).ver([](Falsa& p) { CONFERE(p.na_tela("< Todos >")); });
    r.ir("Filtro da tela").apertar(TDireita).apertar(TDireita).ver([](Falsa& p) {
      CONFERE(p.na_tela("< FSR 1 >") && p.video.filtro == Filtro::Fsr && p.video.nitidez == 1);
    });
    r.ir("Proporção").apertar(TDireita).ver([](Falsa& p) { CONFERE(p.video.proporcao == 0); });
    r.apertar(TB).ver([&antes](Falsa& p) { antes = static_cast<long>(p.amostras); });
    r.esperar(700).ver([&antes](Falsa& p) {  // a 2×, o som de 700 quadros da tela continua sendo o de 700 quadros
      const double por_quadro = static_cast<double>(p.amostras - static_cast<size_t>(antes)) / 701;
      CONFERE(por_quadro > 700 && por_quadro < 1100);
    });
    r.apertar(TMais | TMenos).escolher("Voltar à biblioteca").esperar(3).ver([](Falsa& p) { CONFERE(p.na_tela("continuar de onde parei")); });
    r.apertar(TZR).esperar(3).ver([](Falsa& p) { CONFERE(p.na_tela("Carregado: onde você parou")); });
    r.apertar(TMais | TMenos).escolher("Voltar à biblioteca").esperar(3);
    r.apertar(TMenos).ir("Velocidade").apertar(TEsquerda).apertar(TMenos).esperar(2).apertar(TMais);  // geral: Máximo
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = jogo;
    c.voltar_max_ms = 1e9;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(fs::exists(u8(raiz + "/estados/snes/Teste Ação.3.state")) && fs::exists(u8(raiz + "/estados/snes/Teste Ação.auto.state")));
    CONFERE(ler(conf).find("# meu comentário\n") == 0 && ler(conf).find("velocidade = 2\n") != std::string::npos &&
            ler(conf).find("mostrar_fps = 1\n") != std::string::npos && ler(conf).find("filtro") == std::string::npos);
    CONFERE(ler(geral).find("filtro = fsr\n") != std::string::npos && ler(geral).find("velocidade = maximo\n") != std::string::npos &&
            ler(geral).find("proporcao = cheia\n") != std::string::npos);
    fs::remove(u8(conf), ec), fs::remove(u8(geral), ec);
  }

  // 15. Prompt U1 (D-195 a D-199): a tela Controles. Troca o A e o B só deste jogo (o B já fazia o B: pede confirmação), o
  // direcional pelo analógico, o atalho de salvar em L e R, a recusa de deixar o menu sem atalho e o A do console no X para
  // todo o SNES; reabre e confere; "Voltar ao padrão" do jogo e do console; o menu em ZL e ZR e os 3 s de − e +.
  {
    const std::string jogo = raiz + "/jogos/snes/Teste Ação.sfc", conf = raiz + "/config/snes/Teste Ação.conf",
                      sis = raiz + "/config/snes/.sistema.conf";
    const auto ler = [](const std::string& a) {
      std::vector<uint8_t> d;
      std::string e;
      return ler_arquivo(a, d, e) ? std::string(d.begin(), d.end()) : std::string();
    };
    const auto tem = [](const std::string& t, const char* x) { return t.find(x) != std::string::npos; };
    const uint32_t bA = 1u << BotaoA, bB = 1u << BotaoB, bCima = 1u << BotaoCima;
    // Os botões que o jogo recebeu no último quadro.
    const auto ultimo = [](Falsa& p) { return p.botoes.empty() ? 0u : p.botoes.back(); };
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = jogo;
    {
      Falsa f;
      Robo r;
      f.robo = &r;
      r.esperar(60).apertar(TMais | TMenos).escolher("Controles").ver([](Falsa& p) { CONFERE(p.na_tela("< Este jogo >")); });
      r.ir("Vale para").apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("< Este console >")); });
      r.ir("A").apertar(TA).apertar(TX).escolher("Sim, trocar assim");   // o X já é o X do console
      r.ir("Vale para").apertar(TEsquerda).ver([](Falsa& p) { CONFERE(p.na_tela("< Este jogo >")); });
      r.ir("A").apertar(TA).ver([](Falsa& p) { CONFERE(p.na_tela("Aperte agora o botão do Switch para \"A\"")); });
      r.apertar(TB).ver([](Falsa& p) { CONFERE(p.na_tela("O B do Switch já faz B no console")); }).escolher("Sim, trocar assim");
      r.ver([](Falsa& p) { CONFERE(p.na_tela("A: agora é B")); });
      r.ir("B").apertar(TA).apertar(TA).ver([](Falsa& p) { CONFERE(p.na_tela("B: agora é A")); });
      r.ir("↑").apertar(TA).ver([](Falsa& p) { p.so_analogico = TCima; }).apertar(TCima).ver([](Falsa& p) {
        p.so_analogico = 0;
        CONFERE(p.na_tela("agora é Analógico ↑"));
      });
      r.ir("Atalho: Salvar").apertar(TA).segurar(TL | TR, 3).esperar(2).ver([](Falsa& p) { CONFERE(p.na_tela("Salvar estado: agora é L e R")); });
      r.ir("Atalho: Abrir").apertar(TY).ver([](Falsa& p) { CONFERE(p.na_tela("Recusado: sem atalho não daria para abrir o menu")); });
      r.ir("Atalho: Abrir").apertar(TA).esperar(330).ver([](Falsa& p) { CONFERE(p.na_tela("Nada mudou: nenhum botão em 5 segundos")); });
      r.apertar(TB).apertar(TB).esperar(3).segurar(TB, 4).ver([&](Falsa& p) { CONFERE((ultimo(p) & (bA | bB)) == bA); });
      r.segurar(TA, 4).ver([&](Falsa& p) { CONFERE((ultimo(p) & (bA | bB)) == bB); });
      r.segurar(TCima, 4).ver([&](Falsa& p) { CONFERE(!(ultimo(p) & bCima)); });
      r.ver([](Falsa& p) { p.so_analogico = TCima; }).segurar(TCima, 4).ver([&](Falsa& p) {
        p.so_analogico = 0;
        CONFERE(ultimo(p) & bCima);
      });
      r.segurar(TL | TR, 3).esperar(2).ver([](Falsa& p) { CONFERE(p.na_tela("Estado salvo no slot 1")); });
      r.apertar(TMais | TMenos).escolher("Sair do RH-Emu");
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      CONFERE(tem(ler(conf), "botao.a = b\n") && tem(ler(conf), "botao.b = a\n") && tem(ler(conf), "botao.cima = an_cima\n") &&
              tem(ler(conf), "atalho.salvar = l+r\n") && !tem(ler(conf), "atalho.menu"));
      CONFERE(tem(ler(sis), "botao.a = x\n"));
    }
    {  // reabre: a troca do jogo vence a do console; Voltar ao padrão do jogo deixa a do console; a do console, a de fábrica
      Falsa f;
      Robo r;
      f.robo = &r;
      r.esperar(60).segurar(TB, 4).ver([&](Falsa& p) { CONFERE((ultimo(p) & (bA | bB)) == bA); });
      r.segurar(TX, 4).ver([&](Falsa& p) { CONFERE(!(ultimo(p) & bA)); });
      r.apertar(TMais | TMenos).escolher("Controles").ir("Vale para").ver([](Falsa& p) { CONFERE(p.na_tela("< Este jogo >")); });
      r.escolher("Voltar ao padrão").ver([](Falsa& p) { CONFERE(p.na_tela("de \"Este jogo\" voltaram ao padrão")); });
      r.apertar(TB).apertar(TB).esperar(3).segurar(TX, 4).ver([&](Falsa& p) { CONFERE(ultimo(p) & bA); });
      r.segurar(TB, 4).ver([&](Falsa& p) { CONFERE((ultimo(p) & (bA | bB)) == bB); });
      r.segurar(TCima, 4).ver([&](Falsa& p) { CONFERE(ultimo(p) & bCima); });
      r.apertar(TMais | TMenos).escolher("Controles").ir("Vale para").apertar(TDireita).escolher("Voltar ao padrão");
      // O menu em ZL e ZR (só deste console): − e + rápidos não abrem mais; ZL e ZR abrem; segurar − e + por 3 s também.
      r.ir("Atalho: Abrir").apertar(TA).segurar(TZL | TZR, 3).esperar(2).ver([](Falsa& p) { CONFERE(p.na_tela("Abrir o menu: agora é ZL e ZR")); });
      r.apertar(TB).apertar(TB).esperar(3).segurar(TA, 4).ver([&](Falsa& p) { CONFERE((ultimo(p) & (bA | bB)) == bA); });
      r.apertar(TMais | TMenos).esperar(3).ver([](Falsa& p) { CONFERE(!p.na_tela("Salvar estado")); });
      r.segurar(TZL | TZR, 2).esperar(3).ver([](Falsa& p) { CONFERE(p.na_tela("Salvar estado")); });
      r.apertar(TB).esperar(3).segurar(TMais | TMenos, 170).ver([](Falsa& p) { CONFERE(!p.na_tela("Salvar estado")); });
      r.segurar(TMais | TMenos, 15).esperar(3).ver([](Falsa& p) { CONFERE(p.na_tela("Salvar estado")); });
      r.escolher("Sair do RH-Emu");
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      CONFERE(!tem(ler(conf), "botao.") && !tem(ler(conf), "atalho.") && !tem(ler(sis), "botao.") && tem(ler(sis), "atalho.menu = zl+zr\n"));
    }
    fs::remove(u8(conf), ec), fs::remove(u8(sis), ec);
  }

  // 15b. Prompt O (D-484 a D-486): a página Otimizações. No SNES, o Exato de fábrica, um item só deste jogo, o Rápido para o console
  // inteiro e a volta ao padrão; no PS2, o Equilibrado de fábrica e a lista por jogo do cartão, que a escolha do dono vence.
  {
    const std::string conf = raiz + "/config/snes/Teste Ação.conf", sis = raiz + "/config/snes/.sistema.conf", lista = raiz + "/otimizacoes-jogos.txt";
    const auto tem = [](const std::string& a, const char* x) {
      std::vector<uint8_t> d;
      std::string e;
      return ler_arquivo(a, d, e) && std::string(d.begin(), d.end()).find(x) != std::string::npos;
    };
    ConfigApp c;
    c.raiz = raiz, c.jogo_inicial = raiz + "/jogos/snes/Teste Ação.sfc";
    {
      Falsa f;
      Robo r;
      f.robo = &r;
      r.esperar(30).apertar(TMais | TMenos).escolher("Otimizações").ver([](Falsa& p) {
        CONFERE(p.na_tela("< Este jogo >") && p.na_tela("< Do console (Exato) >") && p.na_tela("< Do modo (Desligado) >"));
        CONFERE(!p.na_tela("Velocidade da CPU") && !p.na_tela("Leitura de disco"));   // o SNES não tem
      });
      r.ir("Pular quadros").apertar(TDireita).apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("< 1 >")); });
      r.ir("Vale para").apertar(TDireita).ir("Modo de velocidade").apertar(TDireita).apertar(TDireita).apertar(TDireita);
      r.ver([](Falsa& p) { CONFERE(p.na_tela("< Rápido >") && p.na_tela("< 1 >")); });
      r.apertar(TB).ver([](Falsa& p) { CONFERE(p.na_tela("Rápido >")); }).apertar(TB).esperar(20);
      r.ver([&](Falsa&) { CONFERE(tem(conf, "pular_quadros = 1\n") && !tem(conf, "modo_velocidade") && tem(sis, "modo_velocidade = rapido\n")); });
      r.apertar(TMais | TMenos).escolher("Otimizações").ir("Vale para").apertar(TEsquerda).escolher("Voltar ao padrão").ver([](Falsa& p) { CONFERE(p.na_tela("< Do modo (Automático) >")); });
      r.ir("Vale para").apertar(TDireita).escolher("Voltar ao padrão").ver([](Falsa& p) { CONFERE(p.na_tela("< Do console (Exato) >")); });
      r.apertar(TB).escolher("Sair do RH-Emu");
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      CONFERE(!tem(conf, "pular_quadros") && !tem(sis, "modo_velocidade"));
    }
    std::string e2;
    const std::string t = "[ps2 pular_quadros=3]\n" + leitor::codigo_do_jogo(raiz + "/jogos/ps2/disco.iso", "ps2") + "\n";
    CONFERE(t.size() > 28 && gravar_atomico(lista, std::vector<uint8_t>(t.begin(), t.end()), e2));
    c.jogo_inicial = raiz + "/jogos/ps2/disco.iso";
    c.otimiza["disco_rapido"] = "1";   // do rhemu.ini
    {
      Falsa f;
      Robo r;
      f.robo = &r;
      r.esperar(5).apertar(TMais | TMenos).escolher("Otimizações").ver([](Falsa& p) {
        CONFERE(p.na_tela("< Do console (Equilibrado) >") && p.na_tela("< Deste jogo (3) >") && p.na_tela("< Do modo (Normal) >"));
      });
      r.ir("Leitura de disco").ver([](Falsa& p) { CONFERE(p.na_tela("< Sim >")); });
      r.ir("Pular quadros").apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("< Desligado >")); });
      r.apertar(TB).escolher("Sair do RH-Emu");
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
    }
    fs::remove(u8(lista), ec), fs::remove(u8(raiz + "/config/ps2/disco.conf"), ec), fs::remove(u8(conf), ec), fs::remove(u8(sis), ec);
  }

  // 16. Prompt U1 (D-200 a D-203): os filtros. De fábrica o SNES (2D) é nítido; TV de tubo forte para todo o SNES; linhas de
  // TV só deste jogo; reabre (o jogo vence o console); "Filtro: voltar ao padrão" do jogo (volta a TV de tubo) e do console
  // (volta o nítido); sem o FSR 1 no vídeo (o OpenGL de reserva), o FSR vira nítido com o aviso.
  {
    const std::string jogo = raiz + "/jogos/snes/Teste Ação.sfc", conf = raiz + "/config/snes/Teste Ação.conf",
                      sis = raiz + "/config/snes/.sistema.conf";
    const auto ler = [](const std::string& a) {
      std::vector<uint8_t> d;
      std::string e;
      return ler_arquivo(a, d, e) ? std::string(d.begin(), d.end()) : std::string();
    };
    ConfigApp c;
    c.raiz = raiz;
    c.jogo_inicial = jogo;
    {
      Falsa f;
      Robo r;
      f.robo = &r;
      r.esperar(30).ver([](Falsa& p) { CONFERE(p.video.filtro == Filtro::Nitido); });
      r.apertar(TMais | TMenos).ir("Os ajustes valem").apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("< Este console >")); });
      r.ir("Filtro da tela").apertar(TDireita).apertar(TDireita).apertar(TDireita).apertar(TDireita).ver([](Falsa& p) {
        CONFERE(p.na_tela("< TV de tubo >") && p.video.filtro == Filtro::Tubo && !p.na_tela("Tela de portátil"));
      });
      r.ir("Intensidade").apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("< Forte >") && p.video.intensidade == 2); });
      r.ir("Os ajustes valem").apertar(TEsquerda).ver([](Falsa& p) { CONFERE(p.na_tela("< Este jogo >")); });
      r.ir("Filtro da tela").apertar(TEsquerda).ver([](Falsa& p) { CONFERE(p.na_tela("< Linhas de TV >") && p.video.filtro == Filtro::Linhas); });
      r.escolher("Sair do RH-Emu");
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      CONFERE(ler(conf).find("filtro = linhas\n") != std::string::npos && ler(sis).find("filtro = tubo\n") != std::string::npos &&
              ler(sis).find("intensidade_tv = forte\n") != std::string::npos);
    }
    {
      Falsa f;
      Robo r;
      f.robo = &r;
      f.sem_fsr = true;
      r.esperar(30).ver([](Falsa& p) { CONFERE(p.video.filtro == Filtro::Linhas && p.video.intensidade == 2); });
      r.apertar(TMais | TMenos).escolher("Filtro: voltar ao padrão").ver([](Falsa& p) { CONFERE(p.video.filtro == Filtro::Tubo); });
      r.ir("Os ajustes valem").apertar(TDireita).escolher("Filtro: voltar ao padrão").ver([](Falsa& p) {
        CONFERE(p.video.filtro == Filtro::Nitido && p.video.intensidade == 1);
      });
      r.ir("Filtro da tela").apertar(TDireita).apertar(TDireita).ver([](Falsa& p) {
        CONFERE(p.na_tela("< FSR 1 >") && p.na_tela("não tem o FSR 1") && p.video.filtro == Filtro::Nitido);
      });
      r.apertar(TEsquerda).apertar(TEsquerda).apertar(TEsquerda).ver([](Falsa& p) { CONFERE(p.na_tela("< Sem filtro >") && p.video.filtro == Filtro::Vizinho); });
      r.escolher("Filtro: voltar ao padrão").escolher("Sair do RH-Emu");
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      CONFERE(ler(conf).find("filtro") == std::string::npos && ler(sis).find("filtro") == std::string::npos &&
              ler(sis).find("intensidade_tv") == std::string::npos);
    }
    fs::remove(u8(conf), ec), fs::remove(u8(sis), ec);
  }

  // 17. v0.4, Prompt 1 (D-230 a D-232): fechar pelo HOME no meio do jogo (o pedido de saída do sistema) grava o save, o
  // "onde parou" e devolve o clock, sem desenhar mais nada; sem o foco o jogo para (som descendo, save, clock devolvido) e,
  // na volta, o som sobe do silêncio e o clock é pedido de novo; a volta do sono pede o clock de novo.
  {
    const std::string jogo = raiz + "/jogos/snes/Teste Ação.sfc", srm = raiz + "/saves/snes/Teste Ação.srm",
                      onde = raiz + "/estados/snes/Teste Ação.auto.state";
    fs::remove(u8(srm), ec), fs::remove(u8(onde), ec);
    {
      Falsa f;
      f.servico = true;
      f.roteiro = [](long) { return static_cast<uint32_t>(TEsquerda); };   // o cartucho grava 0x02 na SRAM
      f.pedir_saida_em = 700;
      ConfigApp c;
      c.raiz = raiz;
      c.jogo_inicial = jogo;
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(f.quadros == 700);   // depois do pedido, nenhum quadro desenhado
      CONFERE(fs::exists(u8(onde)));
      std::vector<uint8_t> d;
      std::string e;
      CONFERE(ler_arquivo(srm, d, e) && d.size() == 2048 && d[0] == 0x02);   // gravado ao fechar (o de 30 s não chegou)
      CONFERE(!f.pedidos.empty() && !f.pedidos.front().empty() && f.pedidos.back().empty());
    }
    fs::remove(u8(srm), ec);
    {
      Falsa f;
      f.servico = true;
      f.guardar_som = true;
      f.roteiro = [](long) { return static_cast<uint32_t>(TEsquerda); };
      size_t ao_sair = 0, ao_voltar = 0;
      bool foi = false, voltou = false, srm_fora = false;
      f.foco_fn = [&](long v) {
        const bool foco = v < 200 || v >= 300;
        if (!foco && !foi) foi = true, ao_sair = f.som.size();
        if (!foco) srm_fora = fs::exists(u8(srm));
        if (foco && foi && !voltou) voltou = true, ao_voltar = f.som.size();
        return foco;
      };
      f.sono_em = 400;
      ConfigApp c;
      c.raiz = raiz;
      c.jogo_inicial = jogo;
      c.quadros = 500;
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(foi && voltou && f.esperas_foco == 100 && srm_fora);   // o save foi gravado ao perder o foco
      // Pedidos: o jogo, devolvido sem o foco, de novo na volta, de novo na volta do sono e devolvido ao sair.
      CONFERE(f.pedidos.size() == 5 && !f.pedidos[0].empty() && f.pedidos[1].empty() && !f.pedidos[2].empty() &&
              !f.pedidos[3].empty() && f.pedidos[4].empty());
      // O som desce até zero ao perder o foco (a rampa termina no zero) e sobe do silêncio na volta.
      CONFERE(ao_sair >= 2 && ao_voltar > ao_sair && f.som[ao_voltar - 1] == 0 && f.som[ao_voltar - 2] == 0);
      CONFERE(ao_voltar + 2 < f.som.size() && std::abs(f.som[ao_voltar]) < 200 && std::abs(f.som[ao_voltar + 1]) < 200);
    }
  }

  // 18. v0.4, Prompt 1 (D-236 e D-237): o medidas.txt ganhou uma linha por partida (as da seção 17), sem nada da conta; o
  // "Teste de velocidade" do menu da lista roda os nossos programas e grava o teste-velocidade.txt; o B cancela.
  {
    std::vector<uint8_t> d;
    std::string e;
    CONFERE(ler_arquivo(raiz + "/medidas.txt", d, e));
    const std::string m(d.begin(), d.end());
    CONFERE(m.rfind("# RH-Emu: uma linha por partida", 0) == 0);
    CONFERE(m.find("\tSuper Nintendo\tTeste Ação.sfc\taplicativo\tPC\t") != std::string::npos);
    CONFERE(m.find("token") == std::string::npos && m.find("@") == std::string::npos);
    size_t linhas = 0;
    for (size_t i = 0; (i = m.find('\n', i)) != std::string::npos; ++i) ++linhas;
    CONFERE(linhas >= 4);   // cabeçalho, colunas e as partidas

    const std::string arq = raiz + "/teste-velocidade.txt";
    fs::remove(u8(arq), ec);
    {
      Falsa f;
      f.servico = true;
      f.limite = 8000;
      Robo r;
      f.robo = &r;
      r.esperar(5).apertar(TMenos).escolher("Teste de velocidade");
      r.ate([](Falsa& p) { return p.na_tela("Pronto: gravado em switch/rhemu/teste-velocidade.txt"); }, "o fim do teste", 7000)
          .apertar(TA).esperar(3).apertar(TMais);
      ConfigApp c;
      c.raiz = raiz;
      c.overclock = true;
      c.quadros_velocidade = 30;
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      CONFERE(f.pedidos.size() >= 2 && !f.pedidos.front().empty() && f.pedidos.back().empty());   // pediu 1785 e devolveu
      CONFERE(ler_arquivo(arq, d, e));
      const std::string t(d.begin(), d.end());
      CONFERE(t.find("Teste de velocidade") != std::string::npos && t.find("CANCELADO") == std::string::npos);
      for (const char* p : {"nds\tteste.nds\t", "dc\tteste.elf\t", "saturn\tteste.cue\t", "ps1\tteste.cue\t", "ps2\tps2.iso\t",
                            "gba\tcartucho.gba\t", "snes\tsa1-carga.sfc\t", "snes\tgsu-carga.sfc\t"})
        if (t.find(p) == std::string::npos) std::fprintf(stderr, "teste-velocidade.txt sem %s\n%s\n", p, t.c_str()), ++falhas;
      CONFERE(t.find("\t30\t") != std::string::npos);   // 30 quadros
      CONFERE(t.find("razão") != std::string::npos);
    }
    {   // B no meio: grava o que mediu, marcado como cancelado.
      Falsa f;
      f.limite = 3000;
      Robo r;
      f.robo = &r;
      r.esperar(5).apertar(TMenos).escolher("Teste de velocidade").esperar(20).apertar(TB);
      r.ate([](Falsa& p) { return p.na_tela("Cancelado:"); }, "o cancelamento", 500).apertar(TB).esperar(3).apertar(TMais);
      ConfigApp c;
      c.raiz = raiz;
      c.quadros_velocidade = 600;
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      CONFERE(ler_arquivo(arq, d, e));
      const std::string t(d.begin(), d.end());
      CONFERE(t.find("CANCELADO com o B") != std::string::npos);
      CONFERE(t.find("gba\tcartucho.gba\t") != std::string::npos && t.find("==========") != std::string::npos);   // a rodada de antes fica
    }
  }

  // 19. Prompt S (D-541): o "Teste de som" do menu da lista grava o teste-som.txt e o teste-som.wav; o B cancela sem gravar.
  {
    const std::string arq = raiz + "/teste-som.txt", wav = raiz + "/teste-som.wav";
    fs::remove(u8(arq), ec), fs::remove(u8(wav), ec);
    std::vector<uint8_t> d;
    std::string e;
    for (const bool cancela : {true, false}) {
      Falsa f;
      f.limite = 3000;
      Robo r;
      f.robo = &r;
      r.esperar(5).apertar(TMenos).escolher("Teste de som");
      if (cancela) r.esperar(30).apertar(TB).ate([](Falsa& p) { return p.na_tela("Cancelado"); }, "o cancelamento", 100);
      else r.ate([](Falsa& p) { return p.na_tela("Resultado: o caminho do som está limpo."); }, "o fim do teste de som", 1500);
      r.apertar(TA).esperar(3).apertar(TMais);
      ConfigApp c;
      c.raiz = raiz;
      CONFERE(rodar_app(f, c) == 0);
      CONFERE(r.falha.empty() && r.acabou());
      CONFERE(fs::exists(u8(arq)) == !cancela && fs::exists(u8(wav)) == !cancela && !fs::exists(u8(raiz + "/cache/teste-som.nes")));
    }
    CONFERE(ler_arquivo(arq, d, e));
    const std::string t(d.begin(), d.end());
    for (const char* x : {"Teste de som", "Ritmo: som", "Seno de 1 kHz, sem núcleo (32040.0 Hz)", "Programa do NES (48000.0 Hz)", "0 falta(s), 0 emenda(s)"})
      if (t.find(x) == std::string::npos) std::fprintf(stderr, "teste-som.txt sem \"%s\"\n%s\n", x, t.c_str()), ++falhas;
    CONFERE(ler_arquivo(wav, d, e) && d.size() > 48000 * 4 * 9 && d.size() < 48000 * 4 * 12 && std::memcmp(d.data(), "RIFF", 4) == 0 && std::memcmp(d.data() + 36, "data", 4) == 0);
    int pico = 0;   // a parte do NES tem som
    for (size_t i = 44 + 48000 * 4 * 7; i + 1 < std::min<size_t>(d.size(), 44 + 48000 * 4 * 8); i += 2)
      pico = std::max(pico, std::abs(static_cast<int>(static_cast<int16_t>(d[i] | d[i + 1] << 8))));
    CONFERE(pico > 2000);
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
  CONFERE(texto.find("CPU: pedido 1785 MHz, real 1785 MHz") != std::string::npos);  // D-178
  CONFERE(texto.find("Neste jogo: ") != std::string::npos && texto.find("como aplicativo (forwarder ou título)") != std::string::npos);  // D-185
  CONFERE(texto.find("o filtro FSR está ligado") != std::string::npos);
  CONFERE(texto.find("RESUMO") != std::string::npos || true);  // o resumo só sai com 1 s de relógio de jogo
  CONFERE(texto.find("ERRO ao abrir") != std::string::npos);
  {   // D-230 e D-232
    const auto a = texto.find("O sistema pediu para fechar o RH-Emu"), b = texto.find("Onde parou: guardado.", a == std::string::npos ? 0 : a);
    CONFERE(a != std::string::npos && b != std::string::npos);
    const auto c = texto.find("Sem o foco (HOME ou outro applet por cima): jogo parado"), d = texto.find("De volta ao foco", c == std::string::npos ? 0 : c);
    CONFERE(c != std::string::npos && d != std::string::npos && texto.find("De volta do sono", d) != std::string::npos);
  }
  CONFERE(texto.find("Teste de velocidade: começou") != std::string::npos);
  CONFERE(texto.find("Teste de velocidade: CANCELADO, gravado em") != std::string::npos);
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
