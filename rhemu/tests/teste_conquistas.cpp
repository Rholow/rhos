// RH-Emu — S7: RetroAchievements com um site de mentira: conta, reconhecer o jogo, ganhar, sem envio, sem internet, escolha à
// mão, andamento no estado salvo; e, em cada console, a memória no lugar em que o site a espera e o hash do jogo.
// Uso: teste_conquistas <tests/externos> <pasta temporária> <cartucho de teste do SNES>
#include "externos.hpp"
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
#include "../src/conquistas/fila.hpp"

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
  // Prompt R (D-646): a mensagem em português, também em situacao().erro, e o texto do site (em inglês) só no log.
  CONFERE(esperar(*c, fase(*c, Fase::Desligada)) &&
          c->situacao().texto == "O site não aceitou o usuário ou a senha. Confira o nome de usuário (não o e-mail) e a senha." &&
          c->situacao().erro == c->situacao().texto);
  CONFERE(!fs::exists(raiz + "/conquistas/conta.txt"));
  CONFERE(log_todo.find("Invalid user/password") != std::string::npos && log_todo.find("Fulano") == std::string::npos,
          "o erro do site no log, sem o nome da conta: %s", log_todo.c_str());
  c->limpar_erro();
  CONFERE(c->situacao().erro.empty());
  // Sem o site: campo vazio e e-mail no lugar do usuário não mandam nada.
  {
    const size_t antes = s.pedidos.size();
    std::string vazia;
    c->entrar("Fulano", vazia);
    CONFERE(c->situacao().erro == "Falta a senha.");
    senha = "x";
    c->entrar("  ", senha);
    CONFERE(c->situacao().erro == "Falta o usuário." && senha.empty());
    senha = s.senha;
    c->entrar("fulano@email.com", senha);
    CONFERE(senha.empty() && c->situacao().erro.find("Isso é um e-mail") != std::string::npos && c->situacao().fase == Fase::Desligada);
    CONFERE(s.pedidos.size() == antes, "nada foi ao site");
  }
  // A conta que não confirmou o e-mail (403 access_denied do RAWeb).
  s.nao_confirmada = true;
  senha = s.senha;
  c->entrar("Fulano", senha);
  CONFERE(esperar(*c, fase(*c, Fase::Desligada)) &&
          c->situacao().erro == "O site recusou esta conta. Confira o e-mail de confirmação do retroachievements.org.", "%s", c->situacao().erro.c_str());
  s.nao_confirmada = false;
  // Sem internet: a mensagem de sem conversa, sem o texto do rcheevos.
  s.fora = true;
  senha = s.senha;
  c->entrar("Fulano", senha);
  CONFERE(esperar(*c, fase(*c, Fase::Desligada)) &&
          c->situacao().erro == "Sem conversa com o RetroAchievements. Confira a internet e tente de novo.", "%s", c->situacao().erro.c_str());
  s.fora = false;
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
  const auto ganhou = std::chrono::system_clock::now();
  n.ram[0] = 5;
  c->quadro();
  const auto av = c->pegar_avisos();
  CONFERE(av.size() == 1 && av[0].texto == "Conquista: Primeira · 5 pontos", "%s", av.empty() ? "" : av[0].texto.c_str());
  CONFERE(c->guardadas() == 1 && esperar(*c, [&] { return c->guardadas() == 0; }) && s.ganhas.count(1) && s.pedidos.back()["m"] == s.hash);
  // Na hora: "o" (os segundos desde que ganhou) nem vai, ou não passa do tempo que esta máquina levou de verdade. No ARM64
  // emulado e cheio, mandar leva mais de 1 s (D-570).
  const auto levou = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now() - ganhou).count();
  const std::string atraso = s.pedidos.back().count("o") ? s.pedidos.back()["o"] : "0";
  CONFERE(std::atoll(atraso.c_str()) <= levou + 1, "na hora, sem atraso: o=%s em %lld s", atraso.c_str(), (long long)levou);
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

  // Sem internet: fica guardada no cartão, avisa e manda quando ela volta.
  s.fora = true;
  n.ram[0x20] = 7;
  c->quadro();
  CONFERE(esperar(*c, [&] { return log_todo.find("sem internet: 1 conquista guardada no cartão") != std::string::npos; }) && c->guardadas() == 1);
  CONFERE(ler(raiz + "/conquistas/fila.json").find("\"conquista\":3") != std::string::npos, "no cartão na hora");
  c->fechou();
  CONFERE(c->guardadas() == 1, "fechar o jogo não perde a conquista");
  s.fora = false;
  CONFERE(esperar(*c, [&] { return c->guardadas() == 0; }, 20000) && s.ganhas.count(3));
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

// ---------------------------------------------------------------------------------------------- a fila no cartão (Prompt 5B)
static std::string so_log() { return log_todo; }
static void gravar_texto(const std::string& c, const std::string& t) { std::ofstream(c, std::ios::binary) << t; }

static void fila(const std::string& tmp) {
  const std::string raiz = tmp + "/fila", rom = raiz + "/Jogo.sfc", arq = raiz + "/conquistas/fila.json";
  fs::remove_all(raiz);
  fs::create_directories(raiz);
  std::ofstream(rom, std::ios::binary) << std::string(0x8000, 'j');
  falso::Site s;
  s.hash = md5(std::string(0x8000, 'j'));
  using S = falso::Site;
  s.conquistas = S::conquista(1, "Primeira", "0xH0000=5", 5) + "," + S::conquista(2, "Segunda", "0xH0001=6", 10) + "," + S::conquista(3, "Terceira", "0xH0002=7", 1);
  const auto criar = [&] { return std::make_unique<Conquistas>(raiz, std::make_unique<falso::HttpSite>(s)); };
  const auto fase = [](Conquistas& c, Fase f) { return [&c, f] { return c.situacao().fase == f; }; };
  const auto avisos = [](Conquistas& c) { std::string t; for (const auto& a : c.pegar_avisos()) t += a.texto + "\n"; return t; };
  NucleoFalso n;
  const auto zerar = [&] { std::fill(n.ram.begin(), n.ram.end(), uint8_t(0)); };
  const auto ganhar = [&](Conquistas& c, int end, uint8_t v) { c.quadro(); n.ram[end] = v; c.quadro(); };

  // 0) A primeira vez, com internet: entra, abre o jogo e guarda no cartão a lista dele e o que a conta já ganhou.
  auto c = criar();
  std::string senha = s.senha;
  c->entrar("Fulano", senha);
  CONFERE(esperar(*c, fase(*c, Fase::Pronta)));
  c->abriu(n, "snes", rom, "");
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)));
  CONFERE(fs::exists(raiz + "/conquistas/cache/jogo-" + s.hash + ".json"));
  c.reset();

  // 1) Sem internet desde o começo: a conta e o jogo vêm do cartão, a conquista vai para a fila na hora, com o necessário.
  s.fora = true;
  s.pedidos.clear();
  c = criar();
  zerar();
  c->abriu(n, "snes", rom, "");
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)), "jogar sem internet um jogo que já abriu com ela");
  CONFERE(c->situacao().sem_internet && c->situacao().total == 3);
  avisos(*c);
  const long long antes = static_cast<long long>(std::time(nullptr));
  ganhar(*c, 0, 5);
  CONFERE(c->guardadas() == 1 && fs::exists(arq), "no cartão na hora em que acontece");
  {
    std::vector<Desbloqueio> v;
    CONFERE(Fila::ler(ler(arq), v) && v.size() == 1);
    if (v.size() == 1) {
      CONFERE(v[0].usuario == "Fulano" && v[0].jogo == 1234 && v[0].hash == s.hash && v[0].conquista == 1 && v[0].modo == "normal");
      CONFERE(v[0].quando >= antes && v[0].quando <= antes + 5);
    }
  }
  CONFERE(esperar(*c, [&] { return c->situacao().sem_internet; }));
  esperar(*c, [] { return false; }, 50);
  const std::string av = avisos(*c);
  CONFERE(av.find("Conquista: Primeira") != std::string::npos && av.find("1 conquista guardada no microSD") != std::string::npos, "%s", av.c_str());
  ganhar(*c, 2, 7);
  CONFERE(c->guardadas() == 2 && c->situacao().ganhas == 2);
  c.reset();   // o app fecha sem internet
  CONFERE(Fila::ler(ler(arq), *std::make_unique<std::vector<Desbloqueio>>()), "a fila ficou no cartão");

  // 2) Mesma conquista duas vezes: abrindo de novo sem internet, as guardadas contam como ganhas e não voltam a entrar.
  c = criar();
  zerar();
  c->abriu(n, "snes", rom, "");
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)) && c->situacao().ganhas == 2 && c->guardadas() == 2);
  ganhar(*c, 0, 5);
  CONFERE(c->guardadas() == 2);
  {
    Fila f(raiz + "/conquistas");
    Desbloqueio d;
    d.usuario = "FULANO", d.jogo = 1234, d.hash = s.hash, d.conquista = 1, d.quando = 1;
    CONFERE(f.adicionar(Desbloqueio{d}) && f.itens().size() == 1);
    CONFERE(!f.adicionar(d) && f.itens().size() == 1 && f.itens()[0].quando == 1, "o mesmo usuário (sem diferenciar maiúsculas) e a mesma conquista: um item só, a hora mais antiga");
  }
  c.reset();
  CONFERE(s.pedidos.empty() || std::none_of(s.pedidos.begin(), s.pedidos.end(), [](auto& p) { return p.at("r") == "awardachievement"; }));
  s.pedidos.clear();
  for (const auto& p : s.problemas) CONFERE(false, "%s", p.c_str());
  s.problemas.clear();

  // 3) Abrir de novo com internet: a fila sobe em ordem, com a hora certa ("o"), uma vez cada uma, e um aviso diz quantas.
  int64_t q1 = 0, q3 = 0;
  {
    std::vector<Desbloqueio> v;
    CONFERE(Fila::ler(ler(arq), v) && v.size() == 2);
    if (v.size() == 2) {
      v[0].quando -= 100, v[1].quando -= 50;   // como se tivessem acontecido 100 e 50 s antes
      q1 = v[0].quando, q3 = v[1].quando;
    }
    gravar_texto(arq, Fila::texto(v));
  }
  s.fora = false;
  c = criar();
  CONFERE(esperar(*c, [&] { return c->guardadas() == 0 && s.ganhas.count(1) && s.ganhas.count(3); }, 10000), "a fila sobe ao abrir");
  CONFERE(s.envios[1] == 1 && s.envios[3] == 1, "uma vez cada");
  std::vector<std::string> ordem;
  for (const auto& p : s.pedidos) if (p.at("r") == "awardachievement") ordem.push_back(p.at("a"));
  CONFERE(ordem == std::vector<std::string>({"1", "3"}), "em ordem");
  CONFERE(std::llabs(s.horas[1] - q1) <= 2 && std::llabs(s.horas[3] - q3) <= 2, "a hora que o site grava é a de quando aconteceu");
  esperar(*c, [] { return false; }, 50);
  {
    bool viu = false;
    for (const auto& a : c->pegar_avisos()) viu |= a.texto == "2 conquistas guardadas foram enviadas ao site" && a.lista;
    CONFERE(viu);
  }
  std::vector<Desbloqueio> vazia;
  CONFERE(Fila::ler(ler(arq), vazia) && vazia.empty());

  // 4) A internet volta durante o jogo.
  s.fora = true;
  s.ganhas.clear(), s.envios.clear();
  zerar();
  c->abriu(n, "snes", rom, "");
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)));
  ganhar(*c, 1, 6);
  CONFERE(esperar(*c, [&] { return c->situacao().sem_internet && !c->mandando(); }) && c->guardadas() == 1);
  s.fora = false;
  for (int i = 0; i < 6000 && c->guardadas(); i++) { c->quadro(); c->parado(); for (auto& l : c->pegar_log()) log_todo += l + "\n"; std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
  CONFERE(c->guardadas() == 0 && s.ganhas.count(2) && s.envios[2] == 1);
  CONFERE(esperar(*c, [&] { return !c->situacao().sem_internet; }));

  // 5) O site recusa: a que sumiu sai da fila e vai para o log; a que já estava ganha sai sem erro; site ocupado espera.
  c->fechou();
  {
    std::vector<Desbloqueio> v(3);
    const int64_t t = std::time(nullptr);
    for (int i = 0; i < 3; i++) v[i].usuario = "Fulano", v[i].jogo = 1234, v[i].hash = s.hash, v[i].conquista = static_cast<uint32_t>(i + 1), v[i].quando = t;
    gravar_texto(arq, Fila::texto(v));
  }
  s.sumidas = {2};
  s.ganhas = {3};
  s.envios.clear();
  s.ocupado = true;
  c.reset();
  c = criar();
  CONFERE(esperar(*c, [&] { return c->situacao().conta() && s.quantos("awardachievement") > 0; }));
  esperar(*c, [] { return false; }, 300);
  CONFERE(c->guardadas() == 3, "site ocupado: nada sai da fila");
  s.ocupado = false;
  CONFERE(esperar(*c, [&] { return c->guardadas() == 0; }, 10000));
  CONFERE(s.envios[1] == 1 && s.envios[2] == 1 && s.envios[3] == 1 && s.ganhas.count(1));
  CONFERE(so_log().find("o site recusou a conquista 2 do jogo 1234 (Unknown achievement.); ela saiu da fila.") != std::string::npos);
  s.sumidas.clear();

  // 6) Login que venceu: a fila fica e sobe quando a conta entrar de novo.
  zerar();
  s.ganhas.clear(), s.envios.clear();
  s.fora = true;
  c->abriu(n, "snes", rom, "");
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)));
  ganhar(*c, 0, 5);
  CONFERE(esperar(*c, [&] { return c->situacao().sem_internet && !c->mandando(); }) && c->guardadas() == 1);
  s.vencido = true, s.fora = false;
  CONFERE(esperar(*c, [&] { return so_log().find("o site não aceitou o login ao enviar a fila") != std::string::npos; }, 10000));
  CONFERE(c->guardadas() == 1 && s.ganhas.empty());
  c.reset();
  s.vencido = false;
  c = criar();
  CONFERE(esperar(*c, [&] { return c->guardadas() == 0 && s.ganhas.count(1); }, 10000));

  // 7) Troca de conta: as da conta antiga ficam guardadas e só sobem quando ela entrar de novo.
  s.ganhas.clear(), s.envios.clear();
  s.fora = true;
  zerar();
  c->abriu(n, "snes", rom, "");
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)));
  ganhar(*c, 0, 5);
  CONFERE(c->guardadas() == 1 && esperar(*c, [&] { return c->situacao().sem_internet && !c->mandando(); }));
  c->fechou();
  c->sair_da_conta();
  CONFERE(c->situacao().de_outros == 1 && fs::exists(arq));
  s.fora = false;
  senha = s.senha2;
  c->entrar("Beltrano", senha);
  CONFERE(esperar(*c, fase(*c, Fase::Pronta)));
  esperar(*c, [] { return false; }, 300);
  CONFERE(c->guardadas() == 0 && c->situacao().de_outros == 1 && s.envios.empty() && s.ganhas2.empty(), "nada da conta antiga sobe com a outra: %zu %zu %zu %zu", c->guardadas(), c->situacao().de_outros, s.envios.size(), s.ganhas2.size());
  c->enviar_agora(true);
  esperar(*c, [] { return false; }, 200);
  CONFERE(s.envios.empty());
  c->sair_da_conta();
  senha = s.senha;
  c->entrar("Fulano", senha);
  CONFERE(esperar(*c, [&] { return c->situacao().de_outros == 0 && c->guardadas() == 0 && s.ganhas.count(1); }, 10000));

  // 8) "Enviar ao site: Não": nada entra na fila, e a que já estava espera até a pessoa pedir.
  s.ganhas.clear(), s.envios.clear(), s.pedidos.clear();
  c->sem_envio(true);
  zerar();
  c->abriu(n, "snes", rom, "");
  CONFERE(esperar(*c, fase(*c, Fase::Jogando)));
  ganhar(*c, 0, 5);
  esperar(*c, [] { return false; }, 100);
  CONFERE(c->guardadas() == 0 && s.quantos("awardachievement") == 0);
  c->fechou();
  {
    std::vector<Desbloqueio> v(1);
    v[0].usuario = "Fulano", v[0].jogo = 1234, v[0].hash = s.hash, v[0].conquista = 2, v[0].quando = std::time(nullptr);
    gravar_texto(arq, Fila::texto(v));
  }
  c.reset();
  c = criar();
  c->sem_envio(true);
  CONFERE(esperar(*c, fase(*c, Fase::Pronta)));
  esperar(*c, [] { return false; }, 300);
  CONFERE(c->guardadas() == 1 && s.quantos("awardachievement") == 0, "com Não, a fila espera");
  c->enviar_agora(true);
  CONFERE(esperar(*c, [&] { return c->guardadas() == 0 && s.ganhas.count(2); }));
  c->sem_envio(false);

  // 9) Mais de 14 dias, ou o relógio atrás: não manda hora inventada; sai da fila e fica no log.
  {
    std::vector<Desbloqueio> v(2);
    const int64_t t = std::time(nullptr);
    v[0].usuario = v[1].usuario = "Fulano", v[0].jogo = v[1].jogo = 1234, v[0].hash = v[1].hash = s.hash;
    v[0].conquista = 3, v[0].quando = t - 15 * 24 * 3600;
    v[1].conquista = 1, v[1].quando = t + 3600;
    gravar_texto(arq, Fila::texto(v));
  }
  s.envios.clear();
  c.reset();
  c = criar();
  CONFERE(esperar(*c, [&] { return c->situacao().fase == Fase::Pronta && c->guardadas() == 0; }));
  CONFERE(s.envios.empty() && so_log().find("passou de 14 dias") != std::string::npos && so_log().find("o relógio do console está antes da hora dela") != std::string::npos);
  c.reset();

  // 10) O console desliga no meio da gravação.
  const std::string um = Fila::texto({Desbloqueio{"Fulano", 1234, s.hash, 1, "normal", 1700000000, false}});
  const std::string dois = Fila::texto({Desbloqueio{"Fulano", 1234, s.hash, 1, "normal", 1700000000, false}, Desbloqueio{"Fulano", 1234, s.hash, 2, "normal", 1700000001, false}});
  std::vector<std::string> lg;
  {  // (a) o .tmp ficou pela metade: vale o arquivo de antes.
    gravar_texto(arq, um), gravar_texto(arq + ".tmp", dois.substr(0, dois.size() / 2));
    Fila f(raiz + "/conquistas");
    f.carregar(lg);
    CONFERE(f.itens().size() == 1);
  }
  {  // (b) no Switch, entre as duas trocas de nome: o .tmp inteiro é o mais novo.
    fs::remove(arq), gravar_texto(arq + ".old", um), gravar_texto(arq + ".tmp", dois);
    Fila f(raiz + "/conquistas");
    f.carregar(lg);
    CONFERE(f.itens().size() == 2 && fs::exists(arq));
  }
  {  // (c) sem o final e com o .tmp pela metade: vale o .old.
    fs::remove(arq), gravar_texto(arq + ".old", um), gravar_texto(arq + ".tmp", "{\"versao\":1,\"fi");
    Fila f(raiz + "/conquistas");
    f.carregar(lg);
    CONFERE(f.itens().size() == 1);
    fs::remove(arq + ".old"), fs::remove(arq + ".tmp");
  }

  // 11) Arquivo estragado: fica de lado com outro nome, o app avisa no log (sem dados da conta) e segue.
  for (const std::string& lixo : {std::string("{lixo"), dois.substr(0, dois.size() - 9), std::string("{\"versao\":1,\"fila\":[{\"usuario\":\"Fulano\",\"conquista\":1}]}")}) {
    gravar_texto(arq, lixo);
    log_todo.clear();
    c = criar();
    CONFERE(c->guardadas() == 0);
    CONFERE(esperar(*c, fase(*c, Fase::Pronta)));
    const std::string l = so_log();
    CONFERE(l.find("estava estragada") != std::string::npos && l.find("Fulano") == std::string::npos, "%s", l.c_str());
    size_t lado = 0;
    for (const auto& e : fs::directory_iterator(raiz + "/conquistas")) lado += e.path().filename().string().rfind("fila-estragada-", 0) == 0;
    CONFERE(lado >= 1);
    zerar();
    c->abriu(n, "snes", rom, "");
    CONFERE(esperar(*c, fase(*c, Fase::Jogando)), "o app segue");
    c.reset();
    for (const auto& e : fs::directory_iterator(raiz + "/conquistas")) if (e.path().filename().string().rfind("fila-estragada-", 0) == 0) fs::remove(e.path());
  }

  // 12) O token e a senha não aparecem em nenhum log nem em nenhum arquivo do cartão além do conta.txt.
  CONFERE(log_todo.find(s.token) == std::string::npos && log_todo.find(s.senha) == std::string::npos && log_todo.find(s.token2) == std::string::npos);
  for (const auto& e : fs::recursive_directory_iterator(raiz + "/conquistas")) {
    if (!e.is_regular_file() || e.path().filename() == "conta.txt") continue;
    const std::string t = ler(e.path().string());
    CONFERE(t.find(s.token) == std::string::npos && t.find(s.token2) == std::string::npos && t.find(s.senha) == std::string::npos, "%s", e.path().string().c_str());
  }
  for (const auto& p : s.problemas) CONFERE(false, "%s", p.c_str());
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
  fila(argv[2]);
  if (std::getenv("RHEMU_VER_LOG")) std::printf("%s", log_todo.c_str());
  // D-239: os consoles usam os programas de tests/externos; sem eles, o resto já rodou e o teste conta como pulado.
  if (!tem_externo(std::string(argv[1]) + "/nestest.nes")) {
    std::printf("conquistas: %s; consoles pulados: falta %s/nestest.nes (rode tests/baixar-externos.sh)\n", falhas ? "FALHOU" : "ok", argv[1]);
    return falhas ? 1 : 77;
  }
  consoles(argv[1], argv[2], argv[3]);
  std::printf("%s\nconquistas: %s\n", agente_rcheevos().c_str(), falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
