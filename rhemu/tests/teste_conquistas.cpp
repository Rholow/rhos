// RH-Emu — S7: RetroAchievements com um site de mentira: conta, reconhecer o jogo, ganhar, sem envio, sem internet, escolha à
// mão, andamento no estado salvo; e, em cada console, a memória no lugar em que o site a espera e o hash do jogo.
// Uso: teste_conquistas <tests/externos> <pasta temporária> <cartucho de teste do SNES>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <thread>

#include "../src/conquistas/conquistas.hpp"
#include "../src/rede/md5.hpp"
#include "dados/nds.hpp"
#include "dados/dc-chd.hpp"
#include "dc_disco.hpp"
#include "sat_disco.hpp"
#include "disco_ps2.hpp"
#include "imagens_teste.hpp"
#include "rc_consoles.h"
#include "rhemu/estados.hpp"
#include "rhemu/util.hpp"
#include "site_falso.hpp"

using namespace rhemu;
using namespace rhemu::conquistas;
namespace fs = std::filesystem;

static int falhas = 0;
#define CONFERE(c, ...) do { if (!(c)) std::printf("FALHOU: linha %d: %s ", __LINE__, #c), std::printf(" " __VA_ARGS__), std::printf("\n"), falhas++; } while (0)

struct NucleoFalso final : Core {
  std::vector<uint8_t> ram = std::vector<uint8_t>(0x20000), save = std::vector<uint8_t>(0x2000);
  InfoNucleo info() const override { return {"falso", "1", ""}; }
  bool carregar_jogo(const std::string&, std::string&) override { return true; }
  void descarregar_jogo() override {}
  InfoAV av() const override { return {}; }
  void definir_entrada(const Entrada&) override {}
  void rodar_quadro(Saida&) override {}
  void reiniciar() override {}
  bool salvar_estado(std::vector<uint8_t>& d) override { d = ram; return true; }
  bool carregar_estado(std::span<const uint8_t> d) override { ram.assign(d.begin(), d.end()); return true; }
  std::vector<TrechoMemoria> memoria_conquistas() override { return {{0, 0x20000, ram.data()}, {0x20000, 0x2000, save.data()}}; }
};

static std::string ler(const std::string& c) {
  std::ifstream f(c, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
static std::string md5(const std::string& t) { return rede::md5(std::span(reinterpret_cast<const uint8_t*>(t.data()), t.size())); }

static std::string log_todo;
template <class F> static bool esperar(Conquistas& c, F f, int ms = 5000) {
  for (int i = 0; i < ms; i++) {
    c.parado();
    for (auto& l : c.pegar_log()) log_todo += l + "\n";
    if (f()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  std::printf("  parou em: %s\n", c.situacao().texto.c_str());
  return false;
}

static void fluxo(const std::string& tmp) {
  const std::string raiz = tmp + "/fluxo", rom = raiz + "/Jogo.sfc", outra = raiz + "/Traduzido.sfc";
  fs::remove_all(raiz);
  fs::create_directories(raiz);
  std::ofstream(rom, std::ios::binary) << std::string(0x8000, 'j');
  std::ofstream(outra, std::ios::binary) << std::string(0x8000, 'k');
  falso::Site s;
  s.hash = md5(std::string(0x8000, 'j'));
  using S = falso::Site;
  // 1: vale na hora. 2: 5 quadros com $0010 = 1 (uma contagem). 3: $0020 = 7. 4: na SRAM, um valor de 16 bits.
  s.conquistas = S::conquista(1, "Primeira", "0xH0000=5", 5) + "," + S::conquista(2, "Contagem", "0xH0010=1.5.", 10) + "," +
                 S::conquista(3, "Terceira", "0xH0020=7", 1) + "," + S::conquista(4, "No save", "0x 020000=4660", 3);
  const auto criar = [&] { return std::make_unique<Conquistas>(raiz, std::make_unique<falso::HttpSite>(s)); };
  const auto fase = [](Conquistas& c, Fase f) { return [&c, f] { return c.situacao().fase == f; }; };
  NucleoFalso n;

  auto c = criar();
  CONFERE(c->situacao().fase == Fase::Desligada && !c->situacao().conta());
  c->abriu(n, "snes", rom, "");
  c->quadro(), c->parado();
  CONFERE(s.pedidos.empty(), "sem conta, nada de internet");
  std::string senha = "errada";
  c->entrar("Fulano", senha);
  CONFERE(senha.empty());
  CONFERE(esperar(*c, fase(*c, Fase::Desligada)) && c->situacao().texto == "Usuário ou senha errados.");
  CONFERE(!fs::exists(raiz + "/conquistas/conta.txt"));
  senha = s.senha;
  c->entrar("Fulano", senha);
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)), "entrar com o jogo aberto já acha o jogo");
  CONFERE(ler(raiz + "/conquistas/conta.txt") == "Fulano\nTOKEN-DO-SITE\n");
  CONFERE(c->situacao().total == 4 && c->situacao().ganhas == 0 && c->situacao().pontos_total == 19 && c->lista().size() == 4);
  c->pegar_avisos();

  // Ganhar: aparece na hora e vai para o site em modo normal.
  for (int i = 0; i < 3; i++) c->quadro();
  CONFERE(c->pegar_avisos().empty());
  n.ram[0] = 5;
  c->quadro();
  const auto av = c->pegar_avisos();
  CONFERE(av.size() == 1 && av[0].texto == "Conquista: Primeira · 5 pontos", "%s", av.empty() ? "" : av[0].texto.c_str());
  CONFERE(c->enviando() == 1 && esperar(*c, [&] { return c->enviando() == 0; }) && s.ganhas.count(1) && s.pedidos.back()["m"] == s.hash);
  CONFERE(c->situacao().ganhas == 1);

  // O andamento vai no estado salvo: 3 de 5 quadros, salva, zera, carrega, mais 2.
  n.ram[0x10] = 1;
  for (int i = 0; i < 3; i++) c->quadro();
  const auto meio = c->progresso();
  CONFERE(!meio.empty());
  std::string erro;
  const LocalJogo l{raiz, "snes", "Jogo"};
  CONFERE(salvar_estado(n, l, 1, erro, meio));
  c->progresso({});
  c->quadro(), c->quadro();
  CONFERE(!s.ganhas.count(2) && c->pegar_avisos().empty(), "sem o andamento a contagem recomeça");
  std::vector<uint8_t> volta;
  CONFERE(carregar_estado(n, l, 1, erro, &volta) && volta == meio);
  c->progresso(volta);
  c->quadro();
  CONFERE(c->pegar_avisos().empty());
  c->quadro();
  CONFERE(c->pegar_avisos().size() == 1 && esperar(*c, [&] { return s.ganhas.count(2) != 0; }));
  auto ruim = meio;
  ruim[ruim.size() / 2] ^= 0xFF;
  c->progresso(ruim), c->quadro();   // andamento estragado: recomeça, sem quebrar

  // Sem internet: fica pendente, avisa e manda quando ela volta.
  s.fora = true;
  n.ram[0x20] = 7;
  c->quadro();
  CONFERE(esperar(*c, [&] { return log_todo.find("Error awarding achievement 3") != std::string::npos; }) && c->enviando() == 1);
  c->fechou();
  CONFERE(c->enviando() == 1, "fechar o jogo não perde a conquista");
  s.fora = false;
  CONFERE(esperar(*c, [&] { return c->enviando() == 0; }, 20000) && s.ganhas.count(3));
  c.reset();

  // O app abre de novo: entra com o token, e o site conta o que já foi ganho.
  c = criar();
  std::fill(n.ram.begin(), n.ram.end(), uint8_t(0));
  c->abriu(n, "snes", rom, "");
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)) && c->situacao().ganhas == 3);
  c->sem_envio(true);
  c->fechou();
  s.ganhas.clear(), s.pedidos.clear();

  // Sem envio: mostra, mas o site só recebe o pedido da lista. Nem a presença sai.
  c->abriu(n, "snes", rom, "");
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)) && c->situacao().sem_envio);
  c->pegar_avisos();
  c->quadro();
  n.ram[0] = 5;
  c->quadro();
  n.save[0] = 0x34, n.save[1] = 0x12;
  c->quadro();
  const auto av2 = c->pegar_avisos();
  CONFERE(av2.size() == 2 && av2[0].texto.rfind("Conquista (sem envio): Primeira", 0) == 0 && av2[1].texto.find("No save") != std::string::npos);
  esperar(*c, [] { return false; }, 100);
  CONFERE(s.quantos("awardachievement") == 0 && s.quantos("startsession") == 0 && s.quantos("ping") == 0 && s.pedidos.size() == 1);
  c->sem_envio(false);
  c->fechou();

  // Arquivo que o site não conhece: escolher à mão. Fica sempre sem envio.
  c->abriu(n, "snes", outra, "");
  CONFERE(esperar(*c, fase(*c, Fase::NaoReconhecido)));
  c->pedir_jogos();
  CONFERE(esperar(*c, [&] { return c->jogos_situacao() == Conquistas::Jogos::Prontos; }));
  CONFERE(c->jogos().size() == 3 && c->jogos()[0].nome == "Abelha" && c->jogos()[1].hash == s.hash);
  c->abriu(n, "snes", outra, s.hash);
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)) && c->situacao().a_mao && c->situacao().sem_envio);
  n.ram[0] = 0, c->quadro(), n.ram[0] = 5, c->quadro();
  esperar(*c, [] { return false; }, 50);
  CONFERE(s.quantos("awardachievement") == 0);

  // Fechar no meio de uma procura não quebra; a resposta atrasada não mexe no jogo novo.
  c->abriu(n, "snes", rom, "");
  c->abriu(n, "snes", outra, "");
  CONFERE(esperar(*c, fase(*c, Fase::NaoReconhecido)));
  c->abriu(n, "snes", rom, "");
  c.reset();

  // Login vencido: apaga o token e pede de novo. Sair da conta também apaga.
  s.vencido = true;
  c = criar();
  CONFERE(esperar(*c, fase(*c, Fase::Desligada)) && !fs::exists(raiz + "/conquistas/conta.txt") && c->situacao().texto.find("entre de novo") != std::string::npos);
  s.vencido = false;
  senha = s.senha;
  c->entrar("Fulano", senha);
  CONFERE(esperar(*c, fase(*c, Fase::Pronta)) && fs::exists(raiz + "/conquistas/conta.txt"));
  c->sair_da_conta();
  CONFERE(!fs::exists(raiz + "/conquistas/conta.txt") && c->situacao().fase == Fase::Desligada);
  for (const auto& p : s.problemas) CONFERE(false, "%s", p.c_str());
  CONFERE(log_todo.find(s.senha) == std::string::npos && log_todo.find(s.token) == std::string::npos);
}

// ---------------------------------------------------------------------------------------------- cada console
struct Mudo final : Saida { void video(const Quadro&) override {} void audio(const int16_t*, size_t) override {} };

static void consoles(const std::string& x, const std::string& tmp, const std::string& snes) {
  const std::string raiz = tmp + "/consoles";
  fs::remove_all(raiz);
  for (const char* p : {"/bios", "/saves", "/dados"}) fs::create_directories(raiz + p);
  const auto gravar = [](const std::string& c, const std::vector<uint8_t>& d) { std::ofstream(c, std::ios::binary).write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size())); };
  std::vector<uint8_t> prog;
  if (const std::string t = ler(x + "/pspautotests/demos/cubevfpu.prx"); !t.empty()) prog.assign(t.begin(), t.end());
  const auto sfo_psp = sfo("TEST00000", "TESTE");
  gravar(raiz + "/ps2.iso", disco_ps2::montar_iso());
  gravar(raiz + "/teste.nds", {reinterpret_cast<const uint8_t*>(kRomNds), reinterpret_cast<const uint8_t*>(kRomNds) + sizeof kRomNds});
  sat_disco::gravar_cue(raiz + "/sat");
  dc_disco::gravar_gdi(raiz + "/dc"), gravar(raiz + "/dc/teste.chd", dc_disco::de_base64(kChdDc, std::size(kChdDc)));
  gravar(raiz + "/psp.iso", ::montar_iso({{"UMD_DATA.BIN", std::vector<uint8_t>(16, 0x41)}, {"PSP_GAME/PARAM.SFO", sfo_psp}, {"PSP_GAME/SYSDIR/EBOOT.BIN", prog}}));
  if (fs::exists(x + "/ps1/bios/openbios.bin")) fs::copy(x + "/ps1/bios/openbios.bin", raiz + "/bios");
  struct Caso { const char* sistema; std::string jogo; bool cru; };
  const Caso casos[] = {{"nes", x + "/nestest.nes", false}, {"snes", snes, true}, {"gb", x + "/gb/gb240p.gb", true}, {"gbc", x + "/gb/ucity.gbc", true},
                        {"gba", x + "/gba/ucity-advance.gba", true}, {"sms", x + "/sega/SMSTestSuite.sms", true}, {"gg", x + "/sega/GGTestSuite.gg", true},
                        {"md", x + "/sega/sgdk.md", true}, {"ps1", x + "/ps1/240p/240pTestSuitePS1-EMU.cue", false}, {"ps2", raiz + "/ps2.iso", false}, {"psp", raiz + "/psp.iso", false},
                        {"n64", x + "/n64/RSP/DMAStride/RSPDMAStride.N64", true}, {"nds", raiz + "/teste.nds", false}, {"dc", raiz + "/dc/teste.gdi", false}, {"dc", raiz + "/dc/teste.chd", false}, {"saturn", raiz + "/sat/teste.cue", false}};
  for (const Caso& k : casos) {
    if (!fs::exists(k.jogo)) { std::printf("%-4s sem o arquivo de teste\n", k.sistema); continue; }
    const std::string h = hash_do_jogo(k.sistema, k.jogo), d = ler(k.jogo);
    CONFERE(h.size() == 32, "%s", k.sistema);
    if (k.cru) CONFERE(h == md5(d), "%s", k.sistema);
    if (!std::strcmp(k.sistema, "nes")) CONFERE(h == md5(d.substr(16)));
    const auto trilha = dc_disco::dados(45000, true), programa = dc_disco::programa();
    const std::string ip(trilha.begin(), trilha.begin() + 256), ex(programa.begin(), programa.end());
    if (!std::strcmp(k.sistema, "dc")) CONFERE(h == md5(ip.substr(0, 256) + ex), "%s", k.jogo.c_str());
    const auto sat = sat_disco::dados();
    if (!std::strcmp(k.sistema, "saturn")) CONFERE(h == md5(std::string(sat.begin(), sat.begin() + 512)));
    if (!std::strcmp(k.sistema, "psp")) CONFERE(h == md5(std::string(sfo_psp.begin(), sfo_psp.end()) + std::string(prog.begin(), prog.end())));

    Pastas p;
    p.bios = raiz + "/bios", p.saves = raiz + "/saves", p.dados = raiz + "/dados";
    std::string erro;
    auto n = abrir_nucleo(k.sistema, p, erro);
    CONFERE(n, "%s", k.sistema);
    n->definir_opcao("video3d", "processador");
    CONFERE(n->carregar_jogo(k.jogo, erro), "%s: %s", k.sistema, erro.c_str());
    Mudo m;
    for (int q = 0; q < 60; q++) n->rodar_quadro(m);
    const auto v = n->memoria_conquistas();
    // Toda RAM que o site espera está lá (fora o chip SA-1 do SNES e a RAM extra do PSP de desenvolvimento), sem dois trechos
    // no mesmo endereço.
    const rc_memory_regions_t* r = rc_console_memory_regions(console_do_site(k.sistema));
    for (uint32_t i = 0; i < r->num_regions; i++) {
      const auto& g = r->region[i];
      if (g.type != RC_MEMORY_TYPE_SYSTEM_RAM || std::strstr(g.description, "SA-1") || std::strstr(g.description, "Extended")) continue;
      for (uint64_t e = g.start_address; e <= g.end_address; e += 0x100) {
        const auto n_t = std::count_if(v.begin(), v.end(), [&](const TrechoMemoria& t) { return e >= t.inicio && e - t.inicio < t.tamanho; });
        if (n_t != 1) { CONFERE(false, "%s: %s em %06x tem %d trechos", k.sistema, g.description, static_cast<unsigned>(e), static_cast<int>(n_t)); break; }
      }
    }
    uint64_t acesos = 0;
    for (const auto& t : v)
      for (uint32_t o = 0; o < t.tamanho; o++) acesos += (t.ler ? t.ler(o) : t.p[o ^ t.troca]) != 0;
    CONFERE(acesos > 0, "%s: a memória está toda zerada", k.sistema);
    std::printf("%-4s %s, %lu bytes em uso\n", k.sistema, h.c_str(), static_cast<unsigned long>(acesos));
    if (!std::strcmp(k.sistema, "snes")) {   // o cartucho soma 1 em $7E:0000 por quadro e copia para a SRAM
      const uint8_t a = v[0].p[0];
      n->rodar_quadro(m);
      CONFERE(v[0].p[0] == uint8_t(a + 1) && v.size() == 2 && v[1].p[0] == n->memoria_save()[0]);
    }
  }
  CONFERE(!console_do_site("3ds") && hash_do_jogo("3ds", snes).empty() && hash_do_jogo("ps1", snes).empty());
}

int main(int argc, char** argv) {
  if (argc < 4) return 2;
  fluxo(argv[2]);
  consoles(argv[1], argv[2], argv[3]);
  std::printf("%s\nconquistas: %s\n", agente_rcheevos().c_str(), falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
