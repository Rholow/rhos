// RH-Emu — S7: o RetroAchievements dentro do app, com um robô que usa as telas e um site de mentira.
// Uso: teste_app_conquistas <cartucho.sfc> <pasta temporária>
#include <filesystem>
#include <fstream>

#include "../src/app/registro.hpp"
#include "../src/rede/md5.hpp"
#include "plataforma_falsa.hpp"
#include "rhemu/estados.hpp"
#include "rhemu/util.hpp"
#include "site_falso.hpp"

namespace fs = std::filesystem;
using namespace falsa;

static int falhas = 0;
#define CONFERE(c) do { if (!(c)) std::printf("FALHOU: linha %d: %s\n", __LINE__, #c), falhas++; } while (0)
static std::string ler(const std::string& c) {
  std::ifstream f(c, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
constexpr uint32_t Menu = TMais | TMenos;

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::string raiz = argv[2];
  fs::remove_all(raiz);
  preparar_pastas(raiz);
  std::string rom = ler(argv[1]);
  std::ofstream(raiz + "/jogos/snes/Jogo.sfc", std::ios::binary) << rom;
  rom[0x4000] = 'x';   // uma "tradução": o site não a conhece
  std::ofstream(raiz + "/jogos/snes/Jogo traduzido.sfc", std::ios::binary) << rom;
  registro().abrir(raiz + "/log.txt");
  falso::Site s;
  const std::string original = ler(argv[1]);
  s.hash = rhemu::rede::md5(std::span(reinterpret_cast<const uint8_t*>(original.data()), original.size()));
  // O cartucho de teste soma 1 em $0000 por quadro.
  s.conquistas = falso::Site::conquista(1, "Chegou no 200", "0xH0000=200", 5) + "," + falso::Site::conquista(2, "Impossível", "0xH0001=99", 10);
  ConfigApp c;
  c.raiz = raiz, c.versao = "0.3.0", c.cache = false;
  const auto rodar = [&](Robo& r, const char* nome, std::vector<std::string> digitar = {}) {
    Falsa f;
    f.dorme_ms = 1, f.limite = 20000, f.robo = &r, f.digitar = std::move(digitar);
    f.internet = [&] { return std::make_unique<falso::HttpSite>(s); };
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(f.agentes.back().rfind("RH-Emu/0.3.0 (PC) rcheevos/", 0) == 0);
    std::printf("%s: %ld quadros\n", nome, f.quadros);
  };
  const auto tela = [](const char* t) { return [t](Falsa& f) { return f.na_tela(t); }; };

  {  // Entrar pela lista, jogar, ganhar, ver a lista das conquistas.
    Robo r;
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Conquistas").esperar(2);
    r.apertar(TBaixo).apertar(TBaixo).esperar(1).ver([&](Falsa& f) { CONFERE(f.na_tela("aprovados por ele")); f.foto = raiz + "/pagina.ppm"; }).apertar(TA).esperar(1);
    r.escolher("Entrar").ate(tela("Conta de Fulano"), "entrar").apertar(TB).esperar(2).apertar(TB).esperar(2).apertar(TA);
    r.ate(tela("Jogo de Teste: 0 de 2 conquistas"), "o jogo ser reconhecido").ate(tela("Conquista: Chegou no 200 · 5 pontos"), "ganhar", 2000);
    r.ver([&](Falsa& f) { f.foto = raiz + "/ganhou.ppm"; }).esperar(2);
    r.apertar(Menu).esperar(2).escolher("Salvar estado").esperar(3).apertar(Menu).esperar(2).escolher("Conquistas").esperar(2).escolher("Ver as conquistas").esperar(2);
    r.ver([&](Falsa& f) { CONFERE(f.na_tela("Chegou no 200") && f.na_tela("ganha · 5") && f.na_tela("Impossível") && f.na_tela("Descrição de")); f.foto = raiz + "/lista.ppm"; });
    r.apertar(TBaixo).esperar(1).apertar(TB).esperar(2).apertar(TB).esperar(2).escolher("Voltar à biblioteca").esperar(3).apertar(TMais);
    rodar(r, "entrar e ganhar", {"Fulano", s.senha});
    CONFERE(s.ganhas == std::set<int>{1});
    const std::string e = ler(rhemu::caminho_estado({raiz, "snes", "Jogo"}, 1));
    CONFERE(e.find("RHAN") != std::string::npos);   // o andamento foi junto
  }
  {  // O jogo que o site não conhece: escolher na lista; sem envio; o app lembra; esquecer.
    s.pedidos.clear();
    Robo r;
    r.esperar(3).apertar(TBaixo).apertar(TA).ate([](Falsa& f) { return f.quadros_jogo > 60; }, "abrir");
    r.apertar(Menu).esperar(2).escolher("Conquistas").ate(tela("não reconheceu este arquivo"), "não reconhecer").escolher("Escolher o jogo à mão");
    r.ate(tela("Zebra"), "a lista de jogos").ver([&](Falsa& f) { CONFERE(f.na_tela("2 de 3")); f.foto = raiz + "/escolher.ppm"; }).esperar(1).apertar(TA);
    r.ate(tela("(sem envio)"), "o jogo escolhido").apertar(TB).esperar(2).apertar(TB);
    r.ate(tela("Conquista (sem envio): Chegou no 200"), "ganhar sem envio", 2000).apertar(Menu).esperar(2).escolher("Voltar à biblioteca").esperar(3);
    r.apertar(TA).ate(tela("(sem envio)"), "lembrar a escolha").apertar(Menu).esperar(2).escolher("Conquistas").esperar(2).escolher("Esquecer o jogo escolhido");
    r.ate(tela("não reconheceu este arquivo"), "esquecer").apertar(TB).esperar(2).escolher("Sair do RH-Emu");
    rodar(r, "escolher à mão");
    CONFERE(s.quantos("awardachievement") == 0 && s.quantos("startsession") == 0);
  }
  {  // Desligar o envio no menu vale para o próximo jogo; desligar a conta apaga o token.
    s.pedidos.clear(), s.ganhas.clear();
    Robo r;
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Conquistas").esperar(2).ate(tela("Conta de Fulano"), "a conta").escolher("Enviar ao site").esperar(2);
    r.ver([](Falsa& f) { CONFERE(f.na_tela("nada do que você joga vai para o site")); }).apertar(TB).esperar(2).apertar(TB).esperar(2).apertar(TA);
    r.ate(tela("Conquista (sem envio)"), "ganhar sem envio", 3000).apertar(Menu).esperar(2).escolher("Conquistas").esperar(2).escolher("Desligar esta conta").esperar(2);
    r.ver([](Falsa& f) { CONFERE(f.na_tela("Entrar")); }).apertar(TB).esperar(2).escolher("Sair do RH-Emu");
    rodar(r, "sem envio");
    CONFERE(s.quantos("awardachievement") == 0 && s.ganhas.empty() && !existe(raiz + "/conquistas/conta.txt"));
  }
  {  // Prompt 5B: jogar sem internet um jogo que já abriu com ela, ganhar, fechar; abrir com internet e ela sobe.
    std::ofstream(raiz + "/conquistas/conta.txt", std::ios::binary) << "Fulano\n" << s.token << "\n";
    s.fora = true;
    s.ganhas.clear(), s.envios.clear(), s.pedidos.clear();
    Robo r;
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Conquistas").ate(tela("Conta de Fulano. Sem internet."), "a conta pelo cartão");
    r.escolher("Enviar ao site").esperar(2).ver([](Falsa& f) { CONFERE(f.na_tela("Modo normal")); }).apertar(TB).esperar(2).apertar(TB).esperar(2);
    r.apertar(TA).ate(tela("Jogo de Teste: 0 de 2 conquistas · sem internet"), "o jogo vir do cartão");
    r.ate(tela("Conquista: Chegou no 200"), "ganhar sem internet", 2000).ate(tela("1 conquista guardada no microSD"), "o aviso da fila", 4000);  // os avisos vêm um de cada vez, medidos em segundos: folga para o Actions
    r.apertar(Menu).esperar(2).escolher("Conquistas").esperar(2);
    r.ver([&](Falsa& f) { CONFERE(f.na_tela("Enviar agora") && f.na_tela("1 esperando") && f.na_tela("sem internet")); });
    r.ir("Enviar agora").esperar(2).ver([&](Falsa& f) { CONFERE(f.na_tela("guardada no microSD")); f.foto = raiz + "/fila.ppm"; }).esperar(2);
    r.apertar(TB).esperar(2).escolher("Voltar à biblioteca").esperar(3).apertar(TMais);
    r.ate(tela("1 conquista ficou guardada no microSD para enviar depois."), "o aviso ao fechar", 500);
    rodar(r, "sem internet");
    CONFERE(s.ganhas.empty() && existe(raiz + "/conquistas/fila.json"));
    CONFERE(ler(raiz + "/conquistas/fila.json").find("\"conquista\":1,") != std::string::npos);
  }
  {  // Abrir com internet: a fila sobe sozinha e a lista avisa quantas foram.
    s.fora = false;
    Robo r;
    r.ate(tela("1 conquista guardada foi enviada ao site"), "o aviso na lista", 3000).apertar(TMais);
    rodar(r, "com internet de novo");
    CONFERE(s.ganhas == std::set<int>{1} && s.envios[1] == 1);
    CONFERE(ler(raiz + "/conquistas/fila.json").find("\"conquista\"") == std::string::npos);
  }
  registro().fechar();
  const std::string log = ler(raiz + "/log.txt");
  CONFERE(log.find(s.senha) == std::string::npos && log.find(s.token) == std::string::npos);
  for (const auto& p : s.problemas) std::printf("FALHOU: %s\n", p.c_str()), falhas++;
  std::printf("app-conquistas: %s\n", falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
