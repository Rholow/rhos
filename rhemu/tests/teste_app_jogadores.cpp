// Prompt 4: o app com dois jogadores, vibração, trapaças e patches, pela plataforma falsa e um núcleo falso (nenhum jogo).
//   1. Um controle: só o jogador 1 chega ao núcleo; o 2 fica zerado.
//   2. Dois controles: cada um chega ao jogador dele; um terceiro controle (que o aparelho diz ter) nunca é lido; num console
//      de um controle só (GB) o segundo não chega. As teclas do Jogador 2 trocadas na tela Controles (botao2.*), e "Trocar
//      controles" abre o applet.
//   3. Vibração: a força do núcleo chega ao aparelho vezes o ajuste (Forte, Fraca, Desligada) e para na barra e ao sair.
//   4. Trapaças: a página lê o .cht, tudo desligado de fábrica; ligar muda a RAM (a cada quadro) e a ROM (uma vez), desligar
//      devolve; o código ruim diz "Não aceito" e o jogo segue; a escolha fica no jogo e volta ao abrir de novo; "Baixar
//      trapaças deste jogo" pega só o arquivo do jogo (pelo nome, ou pela lista da pasta) e grava em cheats/.
//   5. Patches: a página lista patches/nes/Jogo/, liga na ordem escolhida e vale na próxima abertura; o núcleo recebe a ROM
//      com o IPS e o BPS (conferida pelo CRC), o arquivo do jogo não muda, os estados ficam num nome só do jogo com patch;
//      na ordem errada o BPS não bate, avisa, e o jogo abre só com o IPS.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "../src/app/app.hpp"
#include "../src/app/registro.hpp"
#include "plataforma_falsa.hpp"
#include "remendos_teste.hpp"
#include "../src/conquistas/conquistas.hpp"
#include "rhemu/ajustes.hpp"
#include "rhemu/remendos.hpp"
#include "../src/rede/http.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
using namespace rhemu::app;
using falsa::Falsa;
using falsa::Robo;
namespace fs = std::filesystem;

static int falhas = 0;
#define CONFERE(c)                                                        \
  do {                                                                    \
    if (!(c)) {                                                           \
      std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c); \
      falhas++;                                                           \
    }                                                                     \
  } while (0)

namespace {

// Um console de mentira: guarda a entrada e os bytes do jogo, vibra o jogador que segura A (forte) ou B (fraco), tem 2 KB de
// RAM no endereço 0 (a memória das conquistas e das trapaças) e a ROM a partir de 0x8000.
struct Visto {
  std::vector<Entrada> entradas;
  std::vector<uint8_t> jogo;        // os bytes que o núcleo leu ao abrir (com o patch, se houver)
  std::vector<uint8_t> ram_final;
  std::vector<uint8_t> rom_final;
  int rom_mudou = 0;
  uint8_t ram10 = 0, ram20 = 0, ram30 = 0;   // depois de cada quadro
};
class Falso final : public Core {
 public:
  Falso(unsigned portas, Visto* v) : portas_(portas), v_(v) {}
  InfoNucleo info() const override { return {"falso", "1", "*"}; }
  bool carregar_jogo(const std::string& caminho, std::string& erro) override {
    if (!remendos::ler_rom(caminho, rom_, erro)) return false;
    v_->jogo = rom_;
    return true;
  }
  void descarregar_jogo() override {}
  ~Falso() override { v_->ram_final.assign(ram_, ram_ + sizeof ram_), v_->rom_final = rom_; }
  InfoAV av() const override {
    InfoAV a;
    a.largura = a.largura_max = 16, a.altura = a.altura_max = 16;
    return a;
  }
  void definir_entrada(const Entrada& e) override { e_ = e, v_->entradas.push_back(e); }
  unsigned portas() const override { return portas_; }
  void rodar_quadro(Saida& s) override {
    // O "jogo" lê a RAM e a ROM todo quadro: ram[0x10] recebe a ROM do endereço 0x8000 (o que uma trapaça de ROM muda).
    ram_[0x10] = rom_.empty() ? 0 : rom_[0];
    ram_[0x20]++;   // um contador que uma trapaça de memória segura
    v_->ram10 = ram_[0x10], v_->ram20 = ram_[0x20], v_->ram30 = ram_[0x30];
    uint32_t px[16 * 16];
    for (uint32_t k = 0; k < 256; k++) px[k] = k * 0x010101u ^ ram_[0x20];
    Quadro q;
    q.pixels = px, q.largura = q.altura = 16, q.passo = 64;
    s.video(q);
    int16_t som[2 * 800] = {};
    s.audio(som, 800);
  }
  void reiniciar() override {}
  bool salvar_estado(std::vector<uint8_t>& d) override { d.assign(ram_, ram_ + sizeof ram_); return true; }
  bool carregar_estado(std::span<const uint8_t> d) override {
    if (d.size() != sizeof ram_) return false;
    std::copy(d.begin(), d.end(), ram_);
    return true;
  }
  void vibracao(unsigned j, float& forte, float& fraco) override {
    const uint32_t b = j < MaxJogadores ? e_.jogador[j].botoes : 0;
    forte = b >> BotaoA & 1 ? 1.0f : 0.0f, fraco = b >> BotaoB & 1 ? 0.5f : 0.0f;
  }
  std::vector<TrechoMemoria> memoria_conquistas() override { return {{0, sizeof ram_, ram_}}; }
  std::span<uint8_t> memoria_rom() override { return rom_; }
  std::vector<uint32_t> rom_do_endereco(uint32_t a) override {
    if (a >= 0x8000 && a - 0x8000 < rom_.size()) return {a - 0x8000};
    return {};
  }
  void rom_mudou() override { v_->rom_mudou++; }

 private:
  unsigned portas_;
  Visto* v_;
  Entrada e_{};
  std::vector<uint8_t> rom_;
  uint8_t ram_[0x800] = {};
};

std::string ler(const std::string& a) {
  std::vector<uint8_t> d;
  std::string e;
  return ler_arquivo(a, d, e) ? std::string(d.begin(), d.end()) : std::string();
}
bool tem(const std::string& t, const char* x) { return t.find(x) != std::string::npos; }
// A Libretro de mentira: o .cht pelo nome exato não existe (404); a lista da pasta tem "Baixa (USA)".
struct HttpCht final : rede::Http {
  std::vector<std::string>* urls;
  explicit HttpCht(std::vector<std::string>* u) : urls(u) {}
  rede::Resposta pedir(const rede::Pedido& p) override {
    urls->push_back(p.url);
    rede::Resposta r;
    r.codigo = 404;
    if (p.url.find("api.github.com/repos/libretro/libretro-database/git/trees/master:cht/") != std::string::npos)
      r.codigo = 200, r.corpo = "{\"tree\":[{\"path\":\"Outro (USA).cht\"},{\"path\":\"Baixa (USA).cht\"},{\"path\":\"Baixa (Japan).cht\"}]}";
    else if (p.url.find("raw.githubusercontent.com/libretro/libretro-database/master/cht/") != std::string::npos && p.url.find("Baixa") != std::string::npos &&
             p.url.find("USA") != std::string::npos)
      r.codigo = 200, r.corpo = "cheats = 1\n\ncheat0_desc = \"Baixada\"\ncheat0_code = \"0030:07\"\ncheat0_enable = true\n";
    return r;
  }
};

void gravar(const std::string& a, const std::vector<uint8_t>& d) {
  std::string e;
  criar_pastas(fs::path(a).parent_path().string());
  CONFERE(gravar_atomico(a, d, e));
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "uso: teste_app_jogadores <pasta temporária>\n");
    return 2;
  }
  const std::string raiz = argv[1];
  std::error_code ec;
  fs::remove_all(raiz, ec);
  CONFERE(preparar_pastas(raiz));
  CONFERE(registro().abrir(raiz + "/log.txt"));
  // O "jogo": 256 bytes nossos, numa pasta de dois controles (NES) e noutra de um (GB).
  std::vector<uint8_t> rom(256);
  for (size_t k = 0; k < rom.size(); k++) rom[k] = (uint8_t)(k * 7 + 3);
  const std::string nes = raiz + "/jogos/nes/Jogo.nes", gb = raiz + "/jogos/gb/Jogo.gb";
  gravar(nes, rom), gravar(gb, rom);
  Visto visto;
  ConfigApp c;
  c.raiz = raiz;
  c.nucleo_falso = [&visto](const std::string& s, std::string&) -> std::unique_ptr<Core> {
    return std::make_unique<Falso>(s == "gb" ? 1u : 2u, &visto);
  };
  const uint32_t bA = 1u << BotaoA, bB = 1u << BotaoB, bStart = 1u << BotaoStart;

  // 1. Um controle só: o jogador 2 nunca recebe nada, mesmo com um segundo roteiro.
  {
    visto = Visto();
    Falsa f;
    f.roteiro = [](long q) { return q >= 5 && q < 30 ? TA : 0u; };
    f.outros = {[](long) { return TB; }};
    c.jogo_inicial = nes, c.quadros = 40;
    CONFERE(rodar_app(f, c) == 0);
    bool a1 = false, algo2 = false;
    for (const auto& e : visto.entradas) a1 |= (e.jogador[0].botoes & bA) != 0, algo2 |= e.jogador[1].botoes != 0;
    CONFERE(a1 && !algo2);
  }

  // 2. Dois controles (e um terceiro que não pode chegar): o A do 1 e o B do 2, cada um no seu jogador; o analógico do 2.
  {
    visto = Visto();
    Falsa f;
    f.n_controles = 3;
    f.roteiro = [](long q) { return q >= 5 && q < 30 ? TA : 0u; };
    f.outros = {[](long q) { return q >= 5 && q < 30 ? TB : 0u; }, [](long) { return TA | TB | TMais; }};
    c.jogo_inicial = nes, c.quadros = 40;
    CONFERE(rodar_app(f, c) == 0);
    bool ok1 = false, ok2 = false, terceiro = false, analogico2 = false;
    for (const auto& e : visto.entradas) {
      ok1 |= e.jogador[0].botoes == bA, ok2 |= e.jogador[1].botoes == bB, analogico2 |= e.jogador[1].analogico[0][0] == 1000;
      if (e.jogador[0].botoes & bB || e.jogador[1].botoes & (bA | bStart)) terceiro = true;
      for (unsigned j = 2; j < MaxJogadores; j++) terceiro |= e.jogador[j].botoes != 0 || e.jogador[j].analogico[0][0] != 0;
    }
    CONFERE(ok1 && ok2 && analogico2 && !terceiro);
    CONFERE(f.maior_pedido == 1);   // o terceiro nem foi perguntado
    CONFERE(tem(ler(raiz + "/log.txt"), "Controles: 2 ligado(s)"));
  }
  {   // GB: um controle só no console; o segundo não chega.
    visto = Visto();
    Falsa f;
    f.n_controles = 2;
    f.outros = {[](long) { return TB; }};
    c.jogo_inicial = gb, c.quadros = 20;
    CONFERE(rodar_app(f, c) == 0);
    bool algo2 = false;
    for (const auto& e : visto.entradas) algo2 |= e.jogador[1].botoes != 0;
    CONFERE(!visto.entradas.empty() && !algo2);
  }
  {   // A tela Controles: Jogador 2 com o B no lugar do A (no controle dele), e o applet do sistema.
    visto = Visto();
    Falsa f;
    f.n_controles = 2;
    uint32_t tecla2 = 0;
    f.outros = {[&tecla2](long) { return tecla2; }};
    Robo r;
    f.robo = &r;
    r.esperar(10).apertar(TMais | TMenos).escolher("Controles").ver([](Falsa& p) { CONFERE(p.na_tela("Jogador 1")); });
    r.escolher("Trocar controles").ver([](Falsa& p) { CONFERE(p.applet_aberto == 1); });
    r.ir("Botões do").apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("< Jogador 2 >")); });
    r.ir("A").apertar(TA).ver([&tecla2](Falsa& p) {
      CONFERE(p.na_tela("Aperte agora o botão do Switch para \"A\""));
      tecla2 = TL;   // o segundo controle aperta o L (que o NES não usa: sem pedir confirmação)
    });
    r.esperar(3).ver([&tecla2](Falsa&) { tecla2 = 0; }).esperar(3).ver([](Falsa& p) { CONFERE(p.na_tela("A: agora é L")); });
    r.apertar(TB).apertar(TB).esperar(3).ver([&tecla2](Falsa&) { tecla2 = TL; }).esperar(4).ver([&tecla2, &visto, bA](Falsa&) {
      CONFERE(!visto.entradas.empty() && (visto.entradas.back().jogador[1].botoes & bA));
      CONFERE(!(visto.entradas.back().jogador[0].botoes & bA));   // o jogador 1 continua como era
      tecla2 = 0;
    });
    r.apertar(TMais | TMenos).escolher("Sair do RH-Emu");
    c.jogo_inicial = nes, c.quadros = 0;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    const std::string conf = ler(raiz + "/config/nes/Jogo.conf");
    CONFERE(tem(conf, "botao2.a = l\n") && !tem(conf, "botao.a ="));
  }

  // 3. Vibração: segurar A vibra o jogador 1 (forte), B do segundo controle vibra o 2 (fraco); Forte = 1 × a força; na barra
  //    tudo para; Desligada não manda nada; ao sair para.
  {
    visto = Visto();
    Falsa f;
    f.n_controles = 2;
    f.outros = {[](long q) { return q >= 5 && q < 100 ? TB : 0u; }};
    Robo r;
    f.robo = &r;
    r.esperar(5).segurar(TA, 10).ver([](Falsa& p) {
      CONFERE(std::fabs(p.vib_agora[0][0] - 0.7f) < 1e-4f && p.vib_agora[0][1] == 0);   // Normal: 0,7
      CONFERE(p.vib_agora[1][0] == 0 && std::fabs(p.vib_agora[1][1] - 0.35f) < 1e-4f);
    });
    r.esperar(2).ver([](Falsa& p) { CONFERE(p.vib_agora[0][0] == 0); });   // soltou o A: parou
    r.apertar(TMais | TMenos).esperar(2).ver([](Falsa& p) { CONFERE(p.vib_agora[1][0] == 0 && p.vib_agora[1][1] == 0); });   // a barra para tudo
    r.escolher("Controles").ir("Vibração").apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("< Forte >")); });
    r.apertar(TB).apertar(TB).esperar(2).segurar(TA, 6).ver([](Falsa& p) { CONFERE(p.vib_agora[0][0] == 1.0f); });
    r.apertar(TMais | TMenos).escolher("Controles").ir("Vibração").apertar(TDireita).ver([](Falsa& p) { CONFERE(p.na_tela("< Desligada >")); });
    r.apertar(TB).apertar(TB).ver([](Falsa& p) { p.vibrou.clear(); }).segurar(TA, 6).ver([](Falsa& p) { CONFERE(p.vibrou.empty()); });
    r.apertar(TMais | TMenos).escolher("Controles").ir("Vibração").apertar(TDireita).apertar(TDireita);
    r.apertar(TB).apertar(TB).segurar(TA, 20);   // sai com o A segurado (vibrando): o "parar" vem ao fechar
    c.jogo_inicial = nes, c.quadros = 0;
    f.limite = 0;
    Robo* rr = &r;
    f.ao_apresentar = [rr](Falsa& p, const Tela&) { if (rr->acabou()) p.limite = p.quadros; };
    f.limite = 100000;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty());
    CONFERE(!f.vibrou.empty() && f.vibrou.back().forte == 0 && f.vibrou.back().fraco == 0);
    CONFERE(tem(ler(raiz + "/config/nes/Jogo.conf"), "vibracao = normal\n"));
  }

  // 4. Trapaças.
  {
    const std::string cht = "cheats = 3\n\ncheat0_desc = \"Vidas\"\ncheat0_code = \"0020:05\"\ncheat0_enable = true\n\n"
                            "cheat1_desc = \"ROM\"\ncheat1_code = \"8000?03:42\"\ncheat1_enable = false\n\n"
                            "cheat2_desc = \"Ruim\"\ncheat2_code = \"ZZZZ-ZZ\"\ncheat2_enable = false\n";
    gravar(raiz + "/cheats/nes/Jogo.cht", std::vector<uint8_t>(cht.begin(), cht.end()));
    visto = Visto();
    Falsa f;
    Robo r;
    f.robo = &r;
    r.esperar(10).ver([&visto](Falsa&) { CONFERE(visto.ram20 > 6); });   // o "enable = true" do arquivo não vale
    r.apertar(TMais | TMenos).escolher("Trapaças").ver([](Falsa& p) { CONFERE(p.na_tela("Vidas") && p.na_tela("Desligada") && !p.na_tela("Ligada")); });
    r.ir("Vidas").apertar(TA).ver([](Falsa& p) { CONFERE(p.na_tela("Ligada") && p.na_tela("conquistas desta partida")); });
    r.ir("ROM").apertar(TA).ir("Ruim").apertar(TA).ver([](Falsa& p) { CONFERE(p.na_tela("Não aceito")); });
    r.apertar(TMais | TMenos).esperar(5).ver([&visto](Falsa&) {
      CONFERE(visto.ram20 == 6);      // 5 gravado antes do quadro, +1 do jogo
      CONFERE(visto.ram10 == 0x42);   // o byte da ROM trocado (o 3 estava lá)
      CONFERE(visto.rom_mudou == 1);
    });
    r.apertar(TMais | TMenos).escolher("Trapaças").ir("ROM").apertar(TA).ir("Vidas").apertar(TA);
    r.apertar(TMais | TMenos).esperar(5).ver([&visto](Falsa&) {
      CONFERE(visto.ram10 == 3 && visto.ram20 > 6);   // desligadas: a ROM voltou e o contador anda
      CONFERE(visto.rom_mudou == 2);
    });
    r.apertar(TMais | TMenos).escolher("Trapaças").ir("Vidas").apertar(TA).apertar(TB);
    r.escolher("Sair do RH-Emu");
    c.jogo_inicial = nes, c.quadros = 0;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(tem(ler(raiz + "/config/nes/Jogo.conf"), "trapacas_ligadas = 0\n"));
    const std::string log = ler(raiz + "/log.txt");
    CONFERE(tem(log, "Trapaça não aceita (Ruim)") && tem(log, "as conquistas desta partida não são enviadas"));
  }
  {   // Abrir de novo: a "Vidas" volta ligada sozinha.
    visto = Visto();
    Falsa f;
    c.jogo_inicial = nes, c.quadros = 30;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(visto.ram20 == 6 && visto.ram10 == 3);
  }
  {   // Baixar: pelo nome exato não há; pela lista, "Baixa (USA)" (o mais parecido com o mesmo nome sem etiquetas).
    const std::string baixa = raiz + "/jogos/nes/Baixa.nes";
    gravar(baixa, rom);
    visto = Visto();
    Falsa f;
    std::vector<std::string> urls;
    f.internet_trapacas = [&urls] { return std::make_unique<HttpCht>(&urls); };
    Robo r;
    f.robo = &r;
    r.esperar(5).apertar(TMais | TMenos).escolher("Trapaças").ver([](Falsa& p) { CONFERE(p.na_tela("Nenhuma trapaça")); });
    r.escolher("Baixar trapaças deste jogo").ver([](Falsa& p) { p.dorme_ms = 1; });   // o download é noutra thread: espera por ele, não por quadros
    r.ate([](Falsa& p) { return p.na_tela("Baixou 1 trapaça(s)"); }, "o download", 20000).esperar(2).ver([](Falsa& p) {
      p.dorme_ms = 0;
      CONFERE(p.na_tela("Baixou 1 trapaça(s)") && p.na_tela("Baixada") && p.na_tela("Desligada"));
    });
    r.ir("Baixada").apertar(TA).apertar(TMais | TMenos).esperar(3).ver([&visto](Falsa&) { CONFERE(visto.ram30 == 7); });
    r.apertar(TMais | TMenos).escolher("Sair do RH-Emu");
    c.jogo_inicial = baixa, c.quadros = 0;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(urls.size() == 3 && tem(urls[0], "Baixa.cht") && tem(urls[1], "git/trees") && tem(urls[2], "Baixa"));
    CONFERE(tem(ler(raiz + "/cheats/nes/Baixa.cht"), "Baixada"));
  }

  // 5. Patches.
  {
    std::vector<uint8_t> meio = rom, fim;
    meio[0] = 0x99, meio[100] = 'T';   // a "tradução"
    fim = meio;
    fim[1] = 0x77;
    fim.resize(300, 0xEE);             // a "correção" feita sobre a tradução (e maior)
    const std::string pasta = raiz + "/patches/nes/Jogo/";
    gravar(pasta + "traducao.ips", remendo_teste::ips(rom, meio));
    gravar(pasta + "correcao.bps", remendo_teste::bps(meio, fim));
    gravar(pasta + "leia.txt", {'o', 'i'});   // não é patch: fica fora da lista
    visto = Visto();
    Falsa f;
    Robo r;
    f.robo = &r;
    r.esperar(5).apertar(TMais | TMenos).escolher("Patches").ver([](Falsa& p) {
      CONFERE(p.na_tela("traducao.ips") && p.na_tela("correcao.bps") && !p.na_tela("leia.txt") && p.na_tela("Desligado"));
    });
    r.ir("traducao.ips").apertar(TA).ir("correcao.bps").apertar(TA).ver([](Falsa& p) {
      CONFERE(p.na_tela("Ligado, 1º") && p.na_tela("Ligado, 2º") && p.na_tela("próxima abertura"));
    });
    r.apertar(TB).escolher("Sair do RH-Emu");
    c.jogo_inicial = nes, c.quadros = 0;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(visto.jogo == rom);   // vale na próxima abertura
    CONFERE(tem(ler(raiz + "/config/nes/Jogo.conf"), "patches_ligados = traducao.ips|correcao.bps\n"));
  }
  {   // Abrir de novo: a ROM com os dois, por hash; o arquivo igual; o estado "onde parou" num nome só dele.
    visto = Visto();
    Falsa f;
    c.jogo_inicial = nes, c.quadros = 620;   // mais de 10 s: guarda "onde parou"
    CONFERE(rodar_app(f, c) == 0);
    std::vector<uint8_t> fim = rom;
    fim[0] = 0x99, fim[100] = 'T', fim[1] = 0x77;
    fim.resize(300, 0xEE);
    CONFERE(remendo_teste::crc32(visto.jogo) == remendo_teste::crc32(fim) && visto.jogo.size() == 300);
    CONFERE(visto.ram10 == 0x99);
    std::vector<uint8_t> d;
    std::string e;
    CONFERE(ler_arquivo(nes, d, e) && d == rom);
    bool separado = false;
    for (const auto& x : fs::directory_iterator(raiz + "/estados/nes", ec)) separado |= x.path().filename().string().rfind("Jogo + traducao + correcao", 0) == 0;
    CONFERE(separado);
    CONFERE(tem(ler(raiz + "/log.txt"), "aplicado na memória (BPS)"));
  }
  {   // Na ordem errada: o BPS é para o jogo já traduzido, não bate; aviso e o jogo abre só com o IPS.
    std::string e;
    Ajustes a;
    a.carregar(raiz, "nes", "Jogo", e);
    CONFERE(a.gravar(Ajustes::Jogo, raiz, "nes", "Jogo", "patches_ligados", "correcao.bps|traducao.ips", e));
    visto = Visto();
    Falsa f;
    c.jogo_inicial = nes, c.quadros = 20;
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(visto.jogo.size() == rom.size() && visto.jogo[0] == 0x99 && visto.jogo[1] == rom[1]);
    CONFERE(tem(ler(raiz + "/log.txt"), "Patch não entrou: correcao.bps: o BPS é para outra versão do jogo"));
  }
  {   // O hash das conquistas da ROM com patch é o mesmo do arquivo já com patch (como o site calcula).
    std::vector<uint8_t> g(0x8000 + 0x10, 0);
    const char cab[] = "NES\x1a\x02\x00";
    std::memcpy(g.data(), cab, 6);
    for (size_t k = 16; k < g.size(); k++) g[k] = static_cast<uint8_t>(k * 31);
    gravar(raiz + "/h/com.nes", g);
    CONFERE(!conquistas::hash_dos_dados("nes", "x.nes", g).empty());
    CONFERE(conquistas::hash_dos_dados("nes", "x.nes", g) == conquistas::hash_do_jogo("nes", raiz + "/h/com.nes"));
  }
  {   // patches=0 no rhemu.ini: nenhum entra, e a página some.
    visto = Visto();
    Falsa f;
    ConfigApp c2 = c;
    c2.patches = false, c2.quadros = 10;
    CONFERE(rodar_app(f, c2) == 0);
    CONFERE(visto.jogo == rom);
  }

  if (falhas) {
    std::fprintf(stderr, "%d falha(s)\n", falhas);
    return 1;
  }
  std::printf("app-jogadores ok\n");
  return 0;
}
