// RH-Emu — S7: o RetroAchievements dentro do app, com um robô que usa as telas e um site de mentira.
// Prompt R (D-654): a página "Entrar no RetroAchievements", as mensagens, o "Digitar pelo celular" (com um cliente HTTP de
// teste) e o --conquistas.
// Uso: teste_app_conquistas <cartucho.sfc> <pasta temporária>
#if !defined(_WIN32)   // o servidor do celular é só um stub no Windows (D-650): lá o teste só compila, sem as partes do celular
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <cctype>
#include <filesystem>
#include <fstream>
#include <future>

#include "../src/app/celular.hpp"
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

#if !defined(_WIN32)
// Um cliente HTTP de teste: manda o pedido inteiro para 127.0.0.1:porta e lê até o servidor fechar ("" = fechado sem resposta;
// "(sem conexão)" = ninguém escutando).
static std::string pedir(int porta, const std::string& pedido) {
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  sockaddr_in e{};
  e.sin_family = AF_INET, e.sin_port = htons(static_cast<uint16_t>(porta)), e.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (s < 0 || connect(s, reinterpret_cast<sockaddr*>(&e), sizeof e) != 0) {
    if (s >= 0) close(s);
    return "(sem conexão)";
  }
  timeval t{20, 0};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
  send(s, pedido.data(), pedido.size(), MSG_NOSIGNAL);
  std::string r;
  char b[4096];
  for (ssize_t n; (n = recv(s, b, sizeof b, 0)) > 0;) r.append(b, static_cast<size_t>(n));
  close(s);
  return r;
}
static std::string post(int porta, const std::string& corpo) {
  return pedir(porta, "POST /entrar HTTP/1.1\r\nHost: x\r\nContent-Type: application/x-www-form-urlencoded\r\nContent-Length: " +
                          std::to_string(corpo.size()) + "\r\n\r\n" + corpo);
}
// A porta e o código que a tela do celular mostra (0 e "" = a tela não está aberta).
static int porta_na_tela(const Falsa& f) {
  for (const auto& e : f.escritos)
    if (const size_t i = e.texto.find("http://127.0.0.1:"); i != std::string::npos) return std::atoi(e.texto.c_str() + i + 17);
  return 0;
}
static std::string codigo_na_tela(const Falsa& f) {
  for (const auto& e : f.escritos)
    if (e.texto.size() == 6 && std::all_of(e.texto.begin(), e.texto.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); })) return e.texto;
  return "";
}
#endif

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
  c.celular_127 = true;   // o cliente HTTP de teste é da própria máquina (no console, só a rede local)
  std::vector<Falsa::Teclado> teclados;   // os do último rodar
  const auto rodar = [&](Robo& r, const char* nome, std::vector<std::string> digitar = {}, const std::string& ip = "", const ConfigApp* cfg = nullptr) {
    Falsa f;
    f.dorme_ms = 1, f.limite = 20000, f.robo = &r, f.digitar = std::move(digitar), f.ip = ip;
    f.internet = [&] { return std::make_unique<falso::HttpSite>(s); };
    CONFERE(rodar_app(f, cfg ? *cfg : c) == 0);
    CONFERE(r.falha.empty() && r.acabou());
    CONFERE(f.agentes.back().rfind("RH-Emu/0.3.0 (PC) rcheevos/", 0) == 0);
    CONFERE(f.digitar.empty());   // cada teclado esperado abriu
    teclados = f.teclados;
    std::printf("%s: %ld quadros, %zu teclados\n", nome, f.quadros, f.teclados.size());
    return f.viu_lista;
  };
  const auto site = [&](auto muda) { return [&s, muda](Falsa&) { std::lock_guard g(s.mu); muda(); }; };
  const auto tela = [](const char* t) { return [t](Falsa& f) { return f.na_tela(t); }; };

  {  // Prompt R: a página de entrar. Vazia, o teclado cancelado, o e-mail, a senha errada, corrigir só a senha e entrar; depois
     // jogar, ganhar e ver a lista das conquistas.
    Robo r;
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Conquistas").esperar(2);
    r.apertar(TBaixo).apertar(TBaixo).esperar(1).ver([&](Falsa& f) { CONFERE(f.na_tela("aprovados por ele")); f.foto = raiz + "/pagina.ppm"; }).apertar(TA).esperar(1);
    r.escolher("Entrar").esperar(2).ver([&](Falsa& f) {
      CONFERE(f.na_tela("Entrar no RetroAchievements") && f.na_tela("Use o nome de usuário e a senha da sua conta do retroachievements.org") &&
              f.na_tela("nunca a senha") && f.na_tela("toque para digitar") && f.selecionado() == "Usuário");
      f.foto = raiz + "/entrar.ppm";
    });
    // Entrar acende só com os dois campos; sem Wi-Fi, o celular diz para usar o teclado.
    r.apertar(TBaixo).apertar(TBaixo).ver([](Falsa& f) { CONFERE(f.na_tela("Falta o usuário.")); });
    r.apertar(TBaixo).ver([](Falsa& f) { CONFERE(f.na_tela("Sem rede: use o teclado do console.")); }).apertar(TBaixo);
    // O teclado fechado sem confirmar: a página diz o que falta.
    r.escolher("Usuário").esperar(2).ver([](Falsa& f) { CONFERE(f.na_tela("Falta o usuário.") && f.teclados.size() == 1); });
    // O e-mail no lugar do usuário: nem vai ao site.
    r.escolher("Usuário").esperar(2).ver([](Falsa& f) { CONFERE(f.selecionado() == "Senha" && f.na_tela("fulano@email.com")); });
    r.escolher("Senha").esperar(2).ver([](Falsa& f) { CONFERE(f.selecionado() == "Entrar" && f.na_tela("••••••")); });
    r.escolher("Entrar").esperar(3).ver([&](Falsa& f) { CONFERE(f.na_tela("Isso é um e-mail") && s.quantos("login2") == 0); });
    // A senha errada: a mensagem do site, em português, fica na tela; o usuário continua digitado.
    r.escolher("Usuário").esperar(2).escolher("Senha").esperar(2).escolher("Entrar");
    r.ate(tela("O site não aceitou o usuário ou a senha. Confira o nome de usuário (não o e-mail) e a senha."), "a senha errada");
    r.ver([&](Falsa& f) { CONFERE(f.na_tela("Fulano") && !f.na_tela("Invalid")); f.foto = raiz + "/senha-errada.ppm"; });
    // Corrigir só a senha.
    r.escolher("Senha").esperar(2).escolher("Entrar").ate(tela("Conectado como Fulano"), "entrar");
    r.ver([](Falsa& f) { CONFERE(f.na_tela("Sair da conta") && f.na_tela("Ver as conquistas")); }).apertar(TB).esperar(2).apertar(TB).esperar(2).apertar(TA);
    r.ate(tela("Jogo de Teste: 0 de 2 conquistas"), "o jogo ser reconhecido").ate(tela("Conquista: Chegou no 200 · 5 pontos"), "ganhar", 2000);
    r.ver([&](Falsa& f) { f.foto = raiz + "/ganhou.ppm"; }).esperar(2);
    r.apertar(Menu).esperar(2).escolher("Salvar estado").esperar(3).apertar(Menu).esperar(2).escolher("Conquistas").esperar(2).escolher("Ver as conquistas").esperar(2);
    r.ver([&](Falsa& f) { CONFERE(f.na_tela("Chegou no 200") && f.na_tela("ganha · 5") && f.na_tela("Impossível") && f.na_tela("Descrição de")); f.foto = raiz + "/lista.ppm"; });
    r.apertar(TBaixo).esperar(1).apertar(TB).esperar(2).apertar(TB).esperar(2).escolher("Voltar à biblioteca").esperar(3).apertar(TMais);
    rodar(r, "entrar e ganhar", {Falsa::kDesistir, "fulano@email.com", s.senha, " Fulano ", "errada", s.senha});
    CONFERE(s.ganhas == std::set<int>{1});
    // O que cada teclado recebeu (D-645).
    CONFERE(teclados.size() == 6);
    for (size_t i = 0; i < teclados.size() && teclados.size() == 6; i++) {
      const bool usu = i == 0 || i == 1 || i == 3;
      const Falsa::Teclado& k = teclados[i];
      if (usu) CONFERE(k.titulo == "Usuário do RetroAchievements" && k.subtexto == "Passo 1 de 2: o nome da conta, não o e-mail" && k.guia == "Seu usuário" &&
                       k.maximo == 20 && !k.senha);
      else CONFERE(k.titulo == "Senha do RetroAchievements" && k.subtexto == "Passo 2 de 2" && k.guia == "Passo 2 de 2: sua senha" && k.maximo == 128 &&
                   k.senha && k.comeco.empty());
    }
    CONFERE(teclados.size() == 6 && teclados[0].comeco.empty() && teclados[3].comeco == "fulano@email.com");   // corrigir o usuário começa do que estava
    CONFERE(s.quantos("login2") == 2);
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
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Conquistas").esperar(2).ate(tela("Conectado como Fulano"), "a conta").escolher("Enviar ao site").esperar(2);
    r.ver([](Falsa& f) { CONFERE(f.na_tela("nada do que você joga vai para o site")); }).apertar(TB).esperar(2).apertar(TB).esperar(2).apertar(TA);
    r.ate(tela("Conquista (sem envio)"), "ganhar sem envio", 3000).apertar(Menu).esperar(2).escolher("Conquistas").esperar(2).escolher("Sair da conta").esperar(2);
    r.ver([](Falsa& f) { CONFERE(f.na_tela("Entrar") && !f.na_tela("Conectado como")); }).apertar(TB).esperar(2).escolher("Sair do RH-Emu");
    rodar(r, "sem envio");
    CONFERE(s.quantos("awardachievement") == 0 && s.ganhas.empty() && !existe(raiz + "/conquistas/conta.txt"));
  }
  {  // Prompt R: a senha primeiro e o usuário depois; sem internet; a mensagem fica na página Conquistas e no item Conquistas da
     // barra até fechar a barra; a conta que o site recusa (e-mail não confirmado).
    s.pedidos.clear();
    Robo r;
    r.esperar(3).ver(site([&] { s.fora = true; })).apertar(TMenos).esperar(2).escolher("Conquistas").esperar(2).escolher("Entrar").esperar(2);
    r.escolher("Senha").esperar(2).ver([](Falsa& f) { CONFERE(f.selecionado() == "Usuário" && f.na_tela("Falta o usuário.")); });
    r.escolher("Usuário").esperar(2).ver([](Falsa& f) { CONFERE(f.selecionado() == "Entrar"); }).apertar(TA);
    r.ate(tela("Sem conversa com o RetroAchievements. Confira a internet e tente de novo."), "sem internet");
    r.apertar(TB).esperar(2).ver([](Falsa& f) { CONFERE(f.na_tela("Sem conversa com o RetroAchievements") && f.na_tela("Entrar")); });
    r.apertar(TB).esperar(2).ver([](Falsa& f) { CONFERE(f.selecionado() == "Conquistas" && f.na_tela("Sem conversa com o RetroAchievements")); });
    r.ver(site([&] { s.fora = false, s.nao_confirmada = true; })).escolher("Conquistas").esperar(2).escolher("Entrar").esperar(2);
    r.ver([](Falsa& f) { CONFERE(f.na_tela("Fulano") && f.na_tela("Sem conversa")); });   // o usuário ficou; a senha, não
    r.escolher("Senha").esperar(2).escolher("Entrar").ate(tela("O site recusou esta conta. Confira o e-mail de confirmação do retroachievements.org."), "conta recusada");
    r.ver(site([&] { s.nao_confirmada = false; })).apertar(TB).esperar(2).apertar(TB).esperar(2).apertar(TB).esperar(3);
    // Fechou a barra: o erro sumiu.
    r.apertar(TMenos).esperar(2).ir("Conquistas").ver([](Falsa& f) { CONFERE(!f.na_tela("recusou esta conta") && f.na_tela("Precisa de uma conta")); });
    r.apertar(TB).esperar(3).apertar(TMais);
    rodar(r, "mensagens", {s.senha, "Fulano", s.senha});
    CONFERE(s.quantos("login2") == 1 && !existe(raiz + "/conquistas/conta.txt"));   // sem internet não chega ao site
  }
#if !defined(_WIN32)
  {  // Prompt R: "Digitar pelo celular". A página do celular, um código errado e o certo: entra.
    s.pedidos.clear();
    std::future<std::vector<std::string>> cliente;
    Robo r;
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Conquistas").esperar(2).escolher("Entrar").esperar(2).escolher("Digitar pelo celular");
    r.ate([](Falsa& f) { return porta_na_tela(f) && !codigo_na_tela(f).empty(); }, "a tela do QR");
    r.ver([&](Falsa& f) {
      CONFERE(f.na_tela("mesma rede Wi-Fi") && f.na_tela("Fecha em 4:5"));
      f.foto = raiz + "/celular.ppm";
      const int porta = porta_na_tela(f);
      const std::string cod = codigo_na_tela(f), errado = cod == "000000" ? "111111" : "000000";
      cliente = std::async(std::launch::async, [porta, cod, errado, &s] {
        std::vector<std::string> v;
        // Uma conexão de reserva do navegador, que não manda nada: não pode segurar o pedido de verdade até o prazo de 10 s.
        const int parada = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in e{};
        e.sin_family = AF_INET, e.sin_port = htons(static_cast<uint16_t>(porta)), e.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        connect(parada, reinterpret_cast<sockaddr*>(&e), sizeof e);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const auto t0 = std::chrono::steady_clock::now();
        v.push_back(pedir(porta, "GET / HTTP/1.1\r\nHost: x\r\n\r\n"));
        v.push_back(std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count()));
        close(parada);
        v.push_back(post(porta, "usuario=Fulano&senha=" + s.senha + "&codigo=" + errado));
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        v.push_back(post(porta, "usuario=Fulano&senha=segredo%261&codigo=" + cod));   // o "&" da senha vai como %26, como o navegador manda
        return v;
      });
    });
    r.ate(tela("Código errado (1 de 3)"), "o código errado").ate(tela("Conectado como Fulano"), "entrar pelo celular");
    r.ver([&](Falsa&) {
      const auto v = cliente.get();
      CONFERE(v[0].rfind("HTTP/1.1 200", 0) == 0 && v[0].find("Usuário") != std::string::npos && v[0].find("Senha") != std::string::npos &&
              v[0].find("Código") != std::string::npos && v[0].find("mesma rede Wi-Fi") != std::string::npos && v[0].find("name=\"senha\"") != std::string::npos);
      CONFERE(std::stoi(v[1]) < 5000);   // a conexão parada saiu depois de 1 s, e não no prazo de 10 s
      CONFERE(v[2].find("Código errado") != std::string::npos && v[2].find("1 de 3") != std::string::npos);
      CONFERE(v[3].find("Recebido") != std::string::npos);
    });
    r.apertar(TB).esperar(2).apertar(TB).esperar(3).apertar(TMais);
    rodar(r, "celular", {}, "127.0.0.1");
    CONFERE(existe(raiz + "/conquistas/conta.txt") && s.quantos("login2") == 1);
    fs::remove(raiz + "/conquistas/conta.txt");
  }
  {  // Prompt R: código errado 3 vezes fecha a tela; o servidor para de atender.
    std::future<std::vector<std::string>> cliente;
    int porta = 0;
    Robo r;
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Conquistas").esperar(2).escolher("Entrar").esperar(2).escolher("Digitar pelo celular");
    r.ate([](Falsa& f) { return porta_na_tela(f) != 0; }, "a tela do QR");
    r.ver([&](Falsa& f) {
      porta = porta_na_tela(f);
      cliente = std::async(std::launch::async, [p = porta] {
        std::vector<std::string> v;
        for (int i = 0; i < 3; i++) v.push_back(post(p, "usuario=Fulano&senha=qualquer&codigo=abc"));
        return v;
      });
    });
    r.ate(tela("Código errado 3 vezes: a tela do celular fechou."), "fechar depois de 3 erros");
    r.ver([&](Falsa& f) {
      const auto v = cliente.get();
      CONFERE(v.size() == 3 && v[2].find("Código errado 3 vezes") != std::string::npos);
      CONFERE(pedir(porta, "GET / HTTP/1.1\r\n\r\n") == "(sem conexão)" && f.na_tela("Entrar no RetroAchievements"));
    });
    r.apertar(TB).esperar(2).apertar(TB).esperar(2).apertar(TB).esperar(3).apertar(TMais);
    rodar(r, "celular: 3 códigos errados", {}, "127.0.0.1");
    CONFERE(!existe(raiz + "/conquistas/conta.txt"));
  }
  {  // Prompt R: um endereço de fora da rede local é recusado (aqui, o 127.0.0.1 sem a exceção dos testes) e a tela fecha
     // sozinha no tempo.
    ConfigApp c2 = c;
    c2.celular_segundos = 2, c2.celular_127 = false;
    int porta = 0;
    std::future<std::string> fora;
    Robo r;
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Conquistas").esperar(2).escolher("Entrar").esperar(2).escolher("Digitar pelo celular");
    r.ate([](Falsa& f) { return porta_na_tela(f) != 0; }, "a tela do QR");
    r.ver([&](Falsa& f) {
      porta = porta_na_tela(f);
      fora = std::async(std::launch::async, [p = porta] { return pedir(p, "GET / HTTP/1.1\r\n\r\n"); });
    });
    r.ate([&](Falsa&) { return fora.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }, "recusar", 1000);
    r.ver([&](Falsa&) { CONFERE(fora.get().empty()); });
    r.ate(tela("A tela do celular fechou sozinha depois de"), "fechar no tempo", 3000);
    r.ver([&](Falsa&) { CONFERE(pedir(porta, "GET / HTTP/1.1\r\n\r\n") == "(sem conexão)"); });
    r.apertar(TB).esperar(2).apertar(TB).esperar(2).apertar(TB).esperar(3).apertar(TMais);
    rodar(r, "celular: endereço de fora e tempo", {}, "127.0.0.1", &c2);
  }
#endif
  {  // As regras do servidor, sem o app: a rede local, o formulário e o código.
    using celular::endereco_local;
    const auto ip = [](unsigned a, unsigned b, unsigned c3, unsigned d) { return a << 24 | b << 16 | c3 << 8 | d; };
    CONFERE(endereco_local(ip(10, 0, 0, 5), false) && endereco_local(ip(172, 16, 1, 1), false) && endereco_local(ip(172, 31, 255, 1), false) &&
            endereco_local(ip(192, 168, 0, 20), false));
    CONFERE(!endereco_local(ip(172, 32, 0, 1), false) && !endereco_local(ip(172, 15, 0, 1), false) && !endereco_local(ip(8, 8, 8, 8), false) &&
            !endereco_local(ip(192, 169, 0, 1), false) && !endereco_local(ip(127, 0, 0, 1), false) && endereco_local(ip(127, 0, 0, 1), true));
    CONFERE(celular::campo_do_formulario("usuario=Ful+ano&senha=a%26b%3D&codigo=123456", "senha") == "a&b=" &&
            celular::campo_do_formulario("usuario=Ful+ano&senha=x", "usuario") == "Ful ano" && celular::campo_do_formulario("a=1", "codigo").empty());
    const std::string k = celular::sortear_codigo();
    CONFERE(k.size() == 6 && std::all_of(k.begin(), k.end(), [](char x) { return x >= '0' && x <= '9'; }));
  }
  {  // Prompt 5B: jogar sem internet um jogo que já abriu com ela, ganhar, fechar; abrir com internet e ela sobe.
    std::ofstream(raiz + "/conquistas/conta.txt", std::ios::binary) << "Fulano\n" << s.token << "\n";
    s.fora = true;
    s.ganhas.clear(), s.envios.clear(), s.pedidos.clear();
    Robo r;
    r.esperar(3).apertar(TMenos).esperar(2).escolher("Conquistas").ate(tela("Conectado como Fulano. Sem internet."), "a conta pelo cartão");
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
  {  // Prompt R (D-653): os argumentos e a volta do --conquistas.
    ConfigApp a;
    auto l = ler_argumentos({"--conquistas", "--voltar", "rhsetup"}, a);
    CONFERE(a.so_conquistas && !a.so_nuvem && a.voltar == "rhsetup" && !l.empty() && l.back().find("o RH Setup") != std::string::npos);
    ConfigApp b;
    ler_argumentos({"--conquistas", "Jogo.sfc"}, b);
    CONFERE(b.so_conquistas && b.jogo_inicial.empty());
    ConfigApp d;
    ler_argumentos({"--nuvem", "--conquistas"}, d);
    CONFERE(d.so_nuvem && !d.so_conquistas);
    const std::string sd = raiz + "/sd";
    fs::create_directories(sd + "/switch/rhsetup");
    Volta v = volta_das_conquistas("rhsetup", sd);
    CONFERE(v.nro == sd + "/hbmenu.nro");   // sem o RH Setup no cartão, vai para o RH Launcher
    std::ofstream(sd + "/switch/rhsetup/rhsetup.nro") << "nro";
    v = volta_das_conquistas("rhsetup", sd);
    CONFERE(v.nro == sd + "/switch/rhsetup/rhsetup.nro" && v.argv == sd + "/switch/rhsetup/rhsetup.nro --voltou-das-conquistas");
    v = volta_das_conquistas("rhlauncher", sd);
    CONFERE(v.nro == sd + "/hbmenu.nro" && v.argv == sd + "/hbmenu.nro");
    CONFERE(volta_da_nuvem("rhsetup", sd).argv.find("--voltou-da-nuvem") != std::string::npos);
  }
  {  // --conquistas sem conta: abre direto na página de entrar, sem a lista; entra e fecha sozinho.
    fs::remove(raiz + "/conquistas/conta.txt");
    ConfigApp c2 = c;
    c2.so_conquistas = true, c2.voltar = "rhsetup";
    Robo r;
    r.esperar(2).ver([](Falsa& f) { CONFERE(f.na_tela("Entrar no RetroAchievements") && f.selecionado() == "Usuário"); });
    r.escolher("Usuário").esperar(2).escolher("Senha").esperar(2).escolher("Entrar");
    r.ate(tela("Voltando para o RH Setup..."), "entrar com --conquistas").ver([](Falsa& f) { CONFERE(f.na_tela("Conectado como Fulano")); });
    const bool lista = rodar(r, "--conquistas sem conta", {"Fulano", s.senha}, "", &c2);
    CONFERE(!lista && existe(raiz + "/conquistas/conta.txt"));
  }
  {  // --conquistas com a conta: a página Conquistas ("Conectado como Fulano"); B volta.
    ConfigApp c2 = c;
    c2.so_conquistas = true, c2.voltar = "rhlauncher";
    Robo r;
    r.ate(tela("Conectado como Fulano"), "a conta").ver([](Falsa& f) { CONFERE(f.na_tela("Sair da conta") && f.na_tela("B")); }).apertar(TB);
    const bool lista = rodar(r, "--conquistas com a conta", {}, "", &c2);
    CONFERE(!lista && existe(raiz + "/conquistas/conta.txt"));
  }
  {  // --conquistas sem conta e B: volta sem entrar (e a senha digitada sai da memória).
    fs::remove(raiz + "/conquistas/conta.txt");
    ConfigApp c2 = c;
    c2.so_conquistas = true;
    Robo r;
    r.esperar(2).escolher("Senha").esperar(2).apertar(TB);
    const bool lista = rodar(r, "--conquistas e B", {"uma senha"}, "", &c2);
    CONFERE(!lista && !existe(raiz + "/conquistas/conta.txt"));
  }
  registro().fechar();
  const std::string log = ler(raiz + "/log.txt");
  CONFERE(log.find(s.senha) == std::string::npos && log.find(s.token) == std::string::npos);
  // Prompt R: o nome da conta, a senha errada e o que veio do celular nunca vão para o log; só "celular: recebido" e
  // "celular: código errado".
  CONFERE(log.find("Fulano") == std::string::npos && log.find("fulano@") == std::string::npos && log.find("errada") == std::string::npos &&
          log.find("qualquer") == std::string::npos && log.find("segredo") == std::string::npos && log.find("uma senha") == std::string::npos);
  CONFERE(log.find("celular: recebido.") != std::string::npos && log.find("celular: código errado.") != std::string::npos &&
          log.find("celular: um endereço de fora da rede local foi recusado.") != std::string::npos &&
          log.find("celular: a tela fechou sozinha pelo tempo.") != std::string::npos);
  CONFERE(log.find("Invalid user/password") != std::string::npos);   // o texto do site, só no log
  for (const auto& p : s.problemas) std::printf("FALHOU: %s\n", p.c_str()), falhas++;
  std::printf("app-conquistas: %s\n", falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
