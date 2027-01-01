// RH-Emu — S7: a nuvem dentro do app, do login por QR ao conflito, com um robô que usa as telas e um Google de mentira.
// Uso: teste_app_nuvem <cartucho.sfc> <pasta temporária>
#include <filesystem>

#include "../src/app/registro.hpp"
#include "../src/nuvem/nuvem.hpp"
#include "google_falso.hpp"
#include "plataforma_falsa.hpp"
#include "rhemu/estados.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;
using namespace falsa;

static int falhas = 0;
#define CONFERE(c) do { if (!(c)) std::printf("FALHOU: linha %d: %s\n", __LINE__, #c), falhas++; } while (0)

static std::string ler(const std::string& c) {
  std::vector<uint8_t> d;
  std::string e;
  return existe(c) && ler_arquivo(c, d, e) ? std::string(d.begin(), d.end()) : "-";
}
static void por(const std::string& c, const std::string& t) {
  std::string e;
  fs::create_directories(fs::path(c).parent_path());
  gravar_atomico(c, std::span(reinterpret_cast<const uint8_t*>(t.data()), t.size()), e);
}
constexpr uint32_t Menu = TMais | TMenos;

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::string raiz = argv[2];
  fs::remove_all(raiz);
  preparar_pastas(raiz);
  fs::copy_file(argv[1], raiz + "/jogos/snes/Jogo.sfc");
  registro().abrir(raiz + "/log.txt");
  falso::Google g;
  ConfigApp c;
  c.raiz = raiz, c.versao = "0.3.0", c.cache = false;
  const auto rodar = [&](Robo& r, const char* nome) {
    Falsa f;
    f.dorme_ms = 2, f.limite = 20000, f.robo = &r;
    f.internet = [&] { return std::make_unique<falso::HttpFalso>(g); };
    CONFERE(rodar_app(f, c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    for (const auto& a : f.agentes) CONFERE(a.rfind("RH-Emu/0.3.0 (PC)", 0) == 0);
    std::printf("%s: %ld quadros\n", nome, f.quadros);
  };
  const std::string save = raiz + "/saves/snes/Jogo.srm", estado = raiz + "/estados/snes/Jogo.auto.state";

  {  // Sem o nuvem.ini: o aviso no menu, e o modelo do arquivo criado.
    Robo r;
    r.esperar(3).apertar(TMenos).esperar(2).ir("Nuvem desligada: falta configurar").ver([](Falsa& f) { CONFERE(f.na_tela("nuvem.ini")); });
    r.apertar(TA).esperar(2).ver([](Falsa& f) { CONFERE(f.na_tela("Velocidade")); }).apertar(TB).esperar(2).apertar(TMais);
    rodar(r, "sem configurar");
    CONFERE(existe(raiz + "/nuvem.ini") && g.pedidos.empty());
  }
  por(raiz + "/nuvem.ini", "identificador=" + g.id + "\nsegredo=" + g.segredo + "\n");
  // Prompt 5B: a fila das conquistas e a conta do RetroAchievements ficam no cartão, nunca na nuvem.
  fs::create_directories(raiz + "/conquistas/cache");
  por(raiz + "/conquistas/fila.json", "{\"versao\":1,\"fila\":[\n]}\n");
  por(raiz + "/conquistas/cache/jogo-00000000000000000000000000000001.json", "{}");
  {  // Prompt U (D-605 e D-606): os argumentos do RH Setup e do RH Launcher, e para onde o hbloader volta.
    ConfigApp a;
    const auto l = ler_argumentos({"--nuvem", "--voltar", "rhsetup"}, a);
    CONFERE(a.so_nuvem && a.voltar == "rhsetup" && a.jogo_inicial.empty() && !l.empty());
    ConfigApp b;
    ler_argumentos({"jogo.sfc", "--nuvem", "--voltar", "outro"}, b);
    CONFERE(b.so_nuvem && b.voltar == "rhlauncher" && b.jogo_inicial.empty());   // com --nuvem nada de jogo; nome estranho = RH Launcher
    ConfigApp d;
    ler_argumentos({"jogo.sfc", "--segundos", "3"}, d);
    CONFERE(!d.so_nuvem && d.jogo_inicial == "jogo.sfc" && d.segundos == 3);
    const std::string sd = raiz + "/sd";
    Volta v = volta_da_nuvem("rhsetup", sd);   // sem o rhsetup.nro no cartão: o RH Launcher
    CONFERE(v.nro == sd + "/hbmenu.nro" && v.argv == v.nro);
    por(sd + "/switch/rhsetup/rhsetup.nro", "nro");
    v = volta_da_nuvem("rhsetup", sd);
    CONFERE(v.nro == sd + "/switch/rhsetup/rhsetup.nro" && v.argv == v.nro + " --voltou-da-nuvem");
    v = volta_da_nuvem("rhlauncher", sd);
    CONFERE(v.nro == sd + "/hbmenu.nro");
    fs::remove_all(sd);
  }
  {  // Prompt U: aberto pelo RH Setup com --nuvem e sem conta, o QR aparece na hora; B volta (o app fecha sozinho).
    c.so_nuvem = true, c.voltar = "rhsetup";
    Robo r;
    r.ate([](Falsa& f) { return f.na_tela("GQVQ-JKEC"); }, "o QR direto");
    r.ver([](Falsa& f) { CONFERE(f.na_tela("voltar para o RH Setup") && !f.viu_lista); }).apertar(TB);
    rodar(r, "--nuvem e B");
    CONFERE(!existe(raiz + "/nuvem/conta.txt"));
  }
  {  // Prompt U: pelo RH Launcher, entra pelo QR e volta sozinho, sem tocar em mais nada.
    c.so_nuvem = true, c.voltar = "rhlauncher";
    Robo r;
    r.ate([](Falsa& f) { return f.na_tela("GQVQ-JKEC"); }, "o QR direto");
    r.ate([](Falsa& f) { return f.na_tela("Conta do Google ligada."); }, "o login terminar");
    r.ver([](Falsa& f) { CONFERE(f.na_tela("Voltando para o RH Launcher")); });
    rodar(r, "--nuvem e entrar");
    CONFERE(existe(raiz + "/nuvem/conta.txt"));
  }
  {  // Prompt U: com a conta ligada, --nuvem mostra a página Nuvem; "Sair da conta" fica nela, e B volta.
    c.so_nuvem = true, c.voltar = "rhsetup";
    Robo r;
    r.ate([](Falsa& f) { return f.na_tela("Sair da conta"); }, "a página Nuvem com a conta");
    r.ver([](Falsa& f) { CONFERE(f.na_tela("Arquivos na nuvem") && !f.viu_lista); }).escolher("Sair da conta");
    r.ate([&](Falsa&) { return !existe(raiz + "/nuvem/conta.txt"); }, "sair da conta");
    r.ate([](Falsa& f) { return f.na_tela("Entrar com o Google"); }, "a página sem conta").apertar(TB);
    rodar(r, "--nuvem com conta e sair");
    CONFERE(!existe(raiz + "/nuvem/conta.txt"));
  }
  c.so_nuvem = false, c.voltar.clear();
  g.pedidos.clear();
  {  // Login pelo QR, jogar, fechar: o save sobe sozinho.
    Robo r;
    // Prompt N (D-584): "Nuvem" sem conta já mostra o QR e o código, sem outro botão.
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Nuvem");
    r.ate([](Falsa& f) { return f.na_tela("GQVQ-JKEC"); }, "o código do login");
    r.ver([&](Falsa& f) { CONFERE(f.na_tela("https://www.google.com/device")); f.foto = raiz + "/login.ppm"; }).esperar(3);
    r.ate([](Falsa& f) { return f.na_tela("Subir agora"); }, "o login terminar");
    r.ver([&](Falsa& f) { f.foto = raiz + "/pagina.ppm"; }).esperar(2).apertar(TB).esperar(2).apertar(TB).esperar(2);
    r.ver([](Falsa& f) { CONFERE(f.na_tela("Nuvem em dia")); }).apertar(TA);
    r.ate([](Falsa& f) { return f.quadros_jogo > 700; }, "jogar", 9000);
    r.ver([&](Falsa&) { g.pedidos.clear(); }).esperar(50).ver([&](Falsa&) { CONFERE(g.pedidos.empty()); });   // nada durante o jogo
    r.apertar(Menu).esperar(2).escolher("Voltar à biblioteca").ate([&](Falsa&) { return !g.achar("snes/Jogo.auto.state").empty(); }, "o estado subir");
    r.ate([](Falsa& f) { return f.na_tela("Nuvem em dia"); }, "a nuvem terminar").apertar(TMais);
    rodar(r, "login e primeira subida");
    CONFERE(g.problemas.empty());
  }
  {  // Outro console mudou o save; aqui também: a pergunta, a escolha e o Desfazer.
    const std::string daqui = std::string(2048, 'A'), dela = std::string(2048, 'N');
    const bool tem = !g.achar("snes/Jogo.srm").empty();
    por(save, daqui);
    if (tem) g.arquivos[g.achar("snes/Jogo.srm")].dados = dela;
    else {   // o cartucho de teste não gravou nada: o save da nuvem nasce aqui
      falso::Google::Arquivo a;
      a.nome = "snes/Jogo.srm", a.dados = dela, a.quando = "2026-12-24T10:00:00.000Z";
      const std::string rel = "saves/snes/Jogo.srm";
      a.props = {{"rhemu", "1"}, {"tipo", "saves"}, {"c", hex64(xxh3(rel.data(), rel.size()))}};
      g.arquivos["idx"] = a;
    }
    Robo r;
    r.esperar(5).apertar(TA).ate([](Falsa& f) { return f.na_tela("Qual dos dois vale?"); }, "a pergunta");
    r.ver([&](Falsa& f) { CONFERE(f.na_tela("neste console: ") && f.na_tela("na nuvem: ")); f.foto = raiz + "/conflito.ppm"; }).esperar(2);
    r.apertar(TX).ate([](Falsa& f) { return f.quadros_jogo > 5; }, "abrir com o da nuvem");
    r.ver([&](Falsa& f) { CONFERE(f.na_tela("Save da nuvem: ") && ler(save) == dela); });
    r.apertar(Menu).esperar(2).escolher("Voltar à biblioteca").esperar(5).apertar(TMenos).esperar(2).escolher("Nuvem").esperar(2);
    r.escolher("Desfazer a última troca").esperar(5).ver([&](Falsa&) { CONFERE(ler(save) == daqui); });
    r.apertar(TB).esperar(2).apertar(TB).esperar(2).apertar(TMais);
    rodar(r, "conflito e desfazer");
    CONFERE(g.arquivos[g.achar("snes/Jogo.srm")].dados == daqui);   // o desfeito subiu antes de o app fechar
  }
  {  // Console novo: o "continuar" vem da nuvem. E sem internet o jogo abre mesmo assim.
    fs::remove(estado);
    Robo r;
    r.ate([](Falsa& f) { return f.na_tela("continuar de onde parei"); }, "o continuar da nuvem");
    r.apertar(TZR).ate([](Falsa& f) { return f.quadros_jogo > 5; }, "abrir").ver([&](Falsa&) { CONFERE(existe(estado)); g.sem_internet = true; });
    r.apertar(Menu).esperar(2).escolher("Voltar à biblioteca").ate([](Falsa& f) { return f.na_tela("sem internet"); }, "o aviso sem internet");
    r.ver([](Falsa& f) { f.quadros_jogo = 0; }).apertar(TA).ate([](Falsa& f) { return f.quadros_jogo > 20; }, "abrir sem internet").apertar(Menu).esperar(2).escolher("Sair do RH-Emu");
    rodar(r, "continuar e sem internet");
    CONFERE(ler(raiz + "/nuvem/fila.txt") == "snes\tJogo\n");
  }
  g.sem_internet = false;
  {  // Prompt N (D-583): a página Arquivos (apagar do cartão, baixar de volta) e o Sair da conta.
    Robo r;
    r.esperar(5).apertar(TMenos).esperar(2).escolher("Nuvem").esperar(2).escolher("Arquivos na nuvem");
    r.ate([](Falsa& f) { return f.na_tela("Jogo (onde parou, SNES)"); }, "a lista dos arquivos");
    r.ver([&](Falsa& f) { CONFERE(f.na_tela("iguais") || f.na_tela("diferentes") || f.na_tela("só no cartão")); f.foto = raiz + "/arquivos.ppm"; });
    r.escolher("Jogo (onde parou, SNES)").esperar(2).escolher("Apagar do cartão").esperar(2);
    r.ver([&](Falsa& f) { CONFERE(f.na_tela("A de novo: apaga") && existe(estado)); }).apertar(TA);
    r.ate([&](Falsa&) { return !existe(estado); }, "apagar do cartão").ate([](Falsa& f) { return f.na_tela("apagado do cartão"); }, "o aviso");
    r.ate([](Falsa& f) { return f.selecionado().rfind("Baixar para o cartão", 0) == 0 || f.na_tela("Baixar para o cartão"); }, "o Baixar");
    r.escolher("Baixar para o cartão").ate([&](Falsa&) { return existe(estado); }, "baixar de volta");
    r.esperar(5).apertar(TB).esperar(2).apertar(TB).esperar(2).escolher("Sair da conta");
    r.ate([&](Falsa&) { return !existe(raiz + "/nuvem/conta.txt"); }, "sair da conta").esperar(5).apertar(TB).esperar(3).apertar(TMais);
    rodar(r, "arquivos e sair da conta");
  }
  for (const auto& [i, a] : g.arquivos)
    CONFERE(a.nome.find("fila") == std::string::npos && a.nome.find("conquistas") == std::string::npos && a.nome.find("conta") == std::string::npos && a.nome.find("jogo-") == std::string::npos);
  registro().fechar();
  const std::string log = ler(raiz + "/log.txt");
  CONFERE(log.find("renovar-1") == std::string::npos && log.find("GQVQ") == std::string::npos && log.find(g.segredo) == std::string::npos);
  CONFERE(log.find("Nuvem: saves/snes/Jogo.srm") != std::string::npos);
  std::printf("app-nuvem: %s\n", falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
