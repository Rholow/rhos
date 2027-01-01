// RH-Emu — S7 (D-115): a nuvem inteira contra um Google de mentira (google_falso.hpp). Dois "consoles" (duas pastas) dividem
// a mesma conta. Uso: teste_nuvem <pasta temporária>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <thread>

#include "../src/nuvem/nuvem.hpp"
#include "cliente_google.h"   // o de teste (gerado/teste), com os valores do Google de mentira
#include "google_falso.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
using namespace rhemu::nuvem;
namespace fs = std::filesystem;

static int falhas = 0;
#define CONFERE(c, ...) do { if (!(c)) std::printf("FALHOU (linha %d): ", __LINE__), std::printf(__VA_ARGS__), std::printf("\n"), falhas++; } while (0)

static void por(const std::string& c, const std::string& t) {
  std::string e;
  fs::create_directories(fs::path(c).parent_path());
  gravar_atomico(c, std::span(reinterpret_cast<const uint8_t*>(t.data()), t.size()), e);
}
static std::string ler(const std::string& c) {
  std::vector<uint8_t> d;
  std::string e;
  return existe(c) && ler_arquivo(c, d, e) ? std::string(d.begin(), d.end()) : "-";
}
static bool ate(const std::function<bool()>& f, double s = 15) {
  for (int k = 0; k < s * 200; k++) {
    if (f()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return false;
}

struct Console {
  std::string raiz;
  falso::Google& g;
  std::unique_ptr<Nuvem> n;
  Cliente emb;   // o "embutido no build" deste console (vazio = o build não tinha os secrets)
  Console(const std::string& r, falso::Google& go, const std::string& ini = "") : raiz(r), g(go) {
    fs::remove_all(r);
    fs::create_directories(r);
    por(r + "/nuvem.ini", ini.empty() ? "identificador = " + go.id + "\nsegredo=" + go.segredo + "\n" : ini);
    ligar();
  }
  void ligar() {
    Enderecos e;
    e.embutido = &emb;
    n.reset(), n = std::make_unique<Nuvem>(raiz, std::make_unique<falso::HttpFalso>(g), e);
  }
  std::string log() {
    std::string t;
    for (const auto& l : n->pegar_log()) t += l + "\n";
    return t;
  }
  bool entrar() {
    n->entrar();
    return ate([&] { return n->situacao().fase == Fase::EmDia; });
  }
  Nuvem::Abrir abrir(const LocalJogo& j) {
    n->antes_de_abrir(j);
    ate([&] { return n->abrir() != Nuvem::Abrir::Buscando; });
    return n->abrir();
  }
  Nuvem::Abrir escolher(bool console) {
    n->escolher(console);
    ate([&] { return n->abrir() != Nuvem::Abrir::Buscando; });
    return n->abrir();
  }
  void fechar(const LocalJogo& j) {
    n->jogando(true), n->jogando(false);
    n->depois_de_fechar(j);
    CONFERE(ate([&] { return n->parada(); }), "a fila não terminou: %s", n->situacao().texto.c_str());
  }
  LocalJogo jogo(const char* sis, const char* nome) const { return {raiz, sis, nome}; }
  void mostrar() { for (const auto& l : n->pegar_log()) std::printf("   %s\n", l.c_str()); }
};

static void configuracao(const std::string& tmp) {
  std::printf("== nuvem.ini ==\n");
  falso::Google g;
  Console c(tmp + "/ini", g);
  fs::remove(c.raiz + "/nuvem.ini");
  c.ligar();
  CONFERE(c.n->situacao().fase == Fase::SemConfig && c.n->situacao().texto == "Nuvem desligada: falta configurar", "sem o arquivo: %s", c.n->situacao().texto.c_str());
  CONFERE(ler(c.raiz + "/nuvem.ini").find("identificador=") != std::string::npos, "não criou o modelo do nuvem.ini");
  c.ligar();
  CONFERE(c.n->situacao().texto == "Nuvem desligada: falta configurar", "o modelo vazio: %s", c.n->situacao().texto.c_str());
  c.n->entrar(), c.n->antes_de_abrir(c.jogo("gba", "x")), c.n->depois_de_fechar(c.jogo("gba", "x"));
  CONFERE(c.n->abrir() == Nuvem::Abrir::Nada && g.pedidos.empty(), "falou com o Google sem configuração");
  Cliente cl;
  std::string aviso;
  por(c.raiz + "/nuvem.ini", "identificador=abc\nsegredo=x\n");
  CONFERE(!ler_cliente(c.raiz, cl, aviso) && aviso.find("terminar em") != std::string::npos, "identificador errado: %s", aviso.c_str());
  por(c.raiz + "/nuvem.ini", "\xEF\xBB\xBF{\"installed\":{\"client_id\":\"9.apps.googleusercontent.com\",\"client_secret\":\"s\"}}\r\n");
  CONFERE(ler_cliente(c.raiz, cl, aviso) && cl.id == "9.apps.googleusercontent.com" && cl.segredo == "s", "o .json do Google colado");
  por(c.raiz + "/nuvem.ini", "Client_ID = \"9.apps.googleusercontent.com\"\r\nclient_secret = s \r\n");
  CONFERE(ler_cliente(c.raiz, cl, aviso) && cl.id == "9.apps.googleusercontent.com" && cl.segredo == "s", "com aspas e nomes em inglês");

  std::printf("== cliente embutido (Prompt N) ==\n");
  // O embaralhamento do CMake e o do app são o mesmo, e o texto não fica legível no binário.
  CONFERE(revelar(kClienteId, kClienteIdN) == g.id && revelar(kClienteSegredo, kClienteSegredoN) == g.segredo, "o embaralhamento não volta");
  CONFERE(std::string(reinterpret_cast<const char*>(kClienteId), kClienteIdN).find("googleusercontent") == std::string::npos &&
          std::string(reinterpret_cast<const char*>(kClienteSegredo), kClienteSegredoN).find("segredo") == std::string::npos, "legível no binário");
  // Sem nuvem.ini e com o embutido: entra sem configurar nada, e o modelo do nuvem.ini não é criado.
  fs::remove(c.raiz + "/nuvem.ini");
  c.emb = {g.id, g.segredo};
  c.ligar();
  std::string lg = c.log();
  CONFERE(c.n->situacao().fase == Fase::Desligada && !existe(c.raiz + "/nuvem.ini") && c.n->cliente() == "o cliente embutido", "com o embutido: %s", c.n->situacao().texto.c_str());
  CONFERE(lg.find("embutido") != std::string::npos && lg.find(g.segredo) == std::string::npos && lg.find("123-abc") == std::string::npos, "o log do cliente: %s", lg.c_str());
  CONFERE(c.entrar(), "login com o embutido: %s", c.n->situacao().texto.c_str());
  // O nuvem.ini do cartão vale mais (troca o cliente): com ele errado, o Google recusa, mesmo com o embutido certo.
  por(c.raiz + "/nuvem.ini", "identificador=outro.apps.googleusercontent.com\nsegredo=x\n");
  c.ligar();
  CONFERE(c.n->cliente() == "o nuvem.ini do cartão" && c.log().find("nuvem.ini do cartão") != std::string::npos, "o nuvem.ini primeiro");
  CONFERE(ate([&] { return c.n->situacao().fase == Fase::Erro; }) && c.n->situacao().texto.find("Em produção") != std::string::npos, "cliente recusado: %s", c.n->situacao().texto.c_str());
  // O nuvem.ini com defeito fica de fora e vale o embutido (o log diz por quê).
  por(c.raiz + "/nuvem.ini", "identificador=abc\nsegredo=x\n");
  c.ligar();
  lg = c.log();
  CONFERE(c.n->cliente() == "o cliente embutido" && lg.find("ficou de fora") != std::string::npos, "nuvem.ini com defeito: %s", lg.c_str());
  CONFERE(ate([&] { return c.n->situacao().texto == "Nuvem em dia"; }), "com o embutido de novo: %s", c.n->situacao().texto.c_str());
  // O modelo vazio do nuvem.ini também não atrapalha.
  por(c.raiz + "/nuvem.ini", "identificador=\nsegredo=\n");
  c.ligar();
  CONFERE(c.n->cliente() == "o cliente embutido", "o modelo vazio com o embutido");
  // Embutido com defeito e sem nuvem.ini: como antes.
  fs::remove(c.raiz + "/nuvem.ini");
  c.emb = {"x", "y"};
  c.ligar();
  CONFERE(c.n->situacao().fase == Fase::SemConfig && c.n->cliente().empty(), "embutido com defeito: %s", c.n->situacao().texto.c_str());
}

static void entrada(const std::string& tmp) {
  std::printf("== login ==\n");
  falso::Google g;
  Console c(tmp + "/login", g);
  CONFERE(c.n->situacao().fase == Fase::Desligada, "antes: %s", c.n->situacao().texto.c_str());
  g.pendentes = 2;
  c.n->entrar();
  CONFERE(ate([&] { return !c.n->situacao().codigo.empty(); }), "não veio o código");
  CONFERE(c.n->situacao().codigo == "GQVQ-JKEC" && c.n->situacao().url == "https://www.google.com/device" && c.n->situacao().fase == Fase::Entrando, "o código");
  CONFERE(ate([&] { return c.n->situacao().fase == Fase::EmDia; }), "não entrou: %s", c.n->situacao().texto.c_str());
  CONFERE(ler(c.raiz + "/nuvem/conta.txt") == "renovar=renovar-1\n", "conta.txt");
  std::string log;
  for (const auto& l : c.n->pegar_log()) log += l + "\n";
  CONFERE(log.find("renovar-1") == std::string::npos && log.find("acesso-") == std::string::npos && log.find("GQVQ") == std::string::npos && log.find(g.segredo) == std::string::npos, "segredo no log: %s", log.c_str());
  c.ligar();   // o app fechou e abriu: segue ligado, com um acesso novo
  CONFERE(ate([&] { return c.n->situacao().texto == "Nuvem em dia"; }) && g.trocas_de_token == 1, "ao abrir de novo: %s", c.n->situacao().texto.c_str());
  c.n->sair_da_conta();
  CONFERE(ate([&] { return g.revogado; }) && !existe(c.raiz + "/nuvem/conta.txt") && c.n->situacao().fase == Fase::Desligada, "sair da conta");

  g.recusar = true;
  c.n->entrar();
  CONFERE(ate([&] { return c.n->situacao().texto.find("recusado") != std::string::npos; }) && c.n->situacao().fase == Fase::Desligada &&
          c.n->situacao().texto.find("Em produção") != std::string::npos, "recusado: %s", c.n->situacao().texto.c_str());
  g.recusar = false, g.pendentes = 0, g.sem_permissao = true;
  c.n->entrar();
  CONFERE(ate([&] { return c.n->situacao().texto.find("permissão") != std::string::npos; }), "sem a permissão: %s", c.n->situacao().texto.c_str());
  g.sem_permissao = false, g.pendentes = 1000;
  c.n->entrar();
  ate([&] { return !c.n->situacao().codigo.empty(); });
  c.n->desistir_de_entrar();
  CONFERE(c.n->situacao().fase == Fase::Desligada && ate([&] { return c.n->parada(); }, 3), "desistir do login");
  g.pendentes = 0;
  CONFERE(c.entrar(), "entrar depois de desistir");
  g.revogado = true;   // a conta foi desligada pelo site do Google
  c.ligar();
  CONFERE(ate([&] { return c.n->situacao().fase == Fase::Desligada; }) && c.n->situacao().texto.find("entre de novo") != std::string::npos && !existe(c.raiz + "/nuvem/conta.txt"),
          "acesso encerrado: %s", c.n->situacao().texto.c_str());
  por(c.raiz + "/nuvem.ini", "identificador=outro.apps.googleusercontent.com\nsegredo=x\n");
  c.ligar();
  c.n->entrar();
  CONFERE(ate([&] { return c.n->situacao().texto.find("não reconheceu") != std::string::npos; }) && c.n->situacao().texto.find("Em produção") != std::string::npos,
          "cliente errado: %s", c.n->situacao().texto.c_str());
  for (const auto& p : g.problemas) CONFERE(false, "o Google recusaria: %s", p.c_str());
}

static void sincronia(const std::string& tmp) {
  std::printf("== dois consoles ==\n");
  falso::Google g;
  g.pendentes = 0;
  Console a(tmp + "/a", g), b(tmp + "/b", g);
  CONFERE(a.entrar() && b.entrar(), "login dos dois");
  const LocalJogo ja = a.jogo("gba", "Pokémon \"Açaí\" (Brasil)"), jb = b.jogo("gba", ja.jogo.c_str());
  const std::string sa = caminho_save(ja), sb = caminho_save(jb), ea = caminho_estado(ja, SlotAuto), eb = caminho_estado(jb, SlotAuto);

  por(sa, "save 1"), por(ea, "estado 1"), por(a.raiz + "/config/geral.conf", "filtro = fsr\n"), por(caminho_estado(ja, 2), "slot 2");
  a.fechar(ja);
  a.mostrar();
  CONFERE(g.arquivos.size() == 4 + 3, "no Drive: %zu", g.arquivos.size());   // RH-Emu, saves, estados, ajustes + 3 arquivos
  CONFERE(!g.achar("RH-Emu").empty() && !g.achar("gba/Pokémon \"Açaí\" (Brasil).srm").empty() && g.achar("gba/Pokémon \"Açaí\" (Brasil).2.state").empty(), "nomes no Drive");

  // Primeira vez no outro console: chega tudo. E a primeira subida não pode parecer conflito (defeito do RhOS).
  CONFERE(b.abrir(jb) == Nuvem::Abrir::Pronto && ler(sb) == "save 1" && ler(eb) == "estado 1" && ler(b.raiz + "/config/geral.conf") == "filtro = fsr\n", "a primeira busca");
  CONFERE(b.n->aviso_ao_abrir().rfind("Save da nuvem: ", 0) == 0 && b.n->tem_na_nuvem("estados/gba/" + ja.jogo + ".auto.state"), "aviso: %s", b.n->aviso_ao_abrir().c_str());
  CONFERE(!b.n->pode_desfazer(jb), "nada foi trocado, não há o que desfazer");
  const size_t subidas = g.contar("PATCH /upload/drive/v3/files/id2");
  b.fechar(jb);
  CONFERE(g.contar("PATCH /upload/drive/v3/files/id2") == subidas && g.arquivos.size() == 7, "subiu sem ter mudado");

  // B joga e grava; A abre: vem o de B, e o Desfazer volta o de antes (que então sobe).
  por(sb, "save 2 maior"), por(eb, "estado 2");
  b.fechar(jb);
  CONFERE(a.abrir(ja) == Nuvem::Abrir::Pronto && ler(sa) == "save 2 maior" && ler(ea) == "estado 2", "a volta: %s", ler(sa).c_str());
  CONFERE(a.n->pode_desfazer(ja), "faltou a cópia");
  std::string erro;
  CONFERE(a.n->desfazer(ja, erro) && ler(sa) == "save 1" && ler(ea) == "estado 1", "desfazer: %s", erro.c_str());
  CONFERE(ate([&] { return a.n->parada(); }) && g.arquivos[g.achar("gba/" + ja.jogo + ".srm")].dados == "save 1", "o desfeito não subiu");
  CONFERE(a.n->desfazer(ja, erro) && ler(sa) == "save 2 maior" && ate([&] { return a.n->parada(); }), "refazer");

  // O Desfazer durante a subida do mesmo jogo: o save novo já foi lido, e o desfeito tem de subir em seguida.
  {
    bool uma = true;
    std::string na_nuvem;
    por(sa, "save 3");
    g.antes_de_responder = [&](const std::string& p) {
      if (!uma || p.rfind("PATCH /upload/", 0) != 0) return;
      uma = false;
      CONFERE(a.n->desfazer(ja, erro), "desfazer durante a subida: %s", erro.c_str());
    };
    a.n->depois_de_fechar(ja);
    CONFERE(ate([&] { return a.n->parada(); }), "não acabou");
    g.antes_de_responder = {};
    na_nuvem = g.arquivos[g.achar("gba/" + ja.jogo + ".srm")].dados;
    CONFERE(!uma && ler(sa) == "save 1" && na_nuvem == "save 1" && a.n->situacao().na_fila == 0, "na nuvem: %s; aqui: %s", na_nuvem.c_str(), ler(sa).c_str());
    CONFERE(a.n->desfazer(ja, erro) && ler(sa) == "save 3" && ate([&] { return a.n->parada(); }), "refazer depois da corrida");
    por(sa, "save 2 maior"), a.fechar(ja);   // como estava, para o que vem depois
  }

  // Os dois mudaram: conflito, com as duas respostas possíveis.
  por(sa, "A3"), por(sb, "B3");
  b.fechar(jb);
  a.fechar(ja);
  CONFERE(a.n->situacao().fase == Fase::Conflito && a.n->situacao().texto.find("abra o jogo") != std::string::npos, "o aviso do conflito ao fechar: %s", a.n->situacao().texto.c_str());
  CONFERE(b.abrir(jb) == Nuvem::Abrir::Escolher || a.abrir(ja) == Nuvem::Abrir::Escolher, "não viu o conflito");
  Console& x = b.n->abrir() == Nuvem::Abrir::Escolher ? b : a;   // quem subiu por último viu o conflito
  Console& y = &x == &a ? b : a;
  const LocalJogo jx = &x == &a ? ja : jb, jy = &x == &a ? jb : ja;
  const std::string meu = ler(caminho_save(jx)), dele = ler(caminho_save(jy));
  const auto cs = x.n->conflitos();
  CONFERE(!cs.empty() && cs[0].o_que == "save" && cs[0].console > 0 && cs[0].nuvem > 1700000000 && cs[0].bytes_nuvem == 2, "os dados do conflito");
  CONFERE(x.escolher(true) == Nuvem::Abrir::Pronto && ler(caminho_save(jx)) == meu, "ficar com o do console");
  x.fechar(jx);
  CONFERE(g.arquivos[g.achar("gba/" + ja.jogo + ".srm")].dados == meu, "o escolhido não subiu");
  CONFERE(x.n->desfazer(jx, erro) && ler(caminho_save(jx)) == dele && ate([&] { return x.n->parada(); }), "desfazer a escolha: %s", erro.c_str());
  por(caminho_save(jx), "X4"), x.fechar(jx);
  por(caminho_save(jy), "Y4");
  CONFERE(y.abrir(jy) == Nuvem::Abrir::Escolher && y.escolher(false) == Nuvem::Abrir::Pronto && ler(caminho_save(jy)) == "X4", "ficar com o da nuvem");
  CONFERE(y.n->desfazer(jy, erro) && ler(caminho_save(jy)) == "Y4" && ate([&] { return y.n->parada(); }), "desfazer a troca");

  // Ajustes: o console vence, sem pergunta.
  por(x.raiz + "/config/geral.conf", "filtro = suave\n"), x.fechar(jx);
  por(y.raiz + "/config/geral.conf", "filtro = nitido\n");
  y.abrir(jy);
  CONFERE(y.n->abrir() == Nuvem::Abrir::Pronto || y.escolher(true) == Nuvem::Abrir::Pronto, "ajustes não perguntam");
  y.fechar(jy);
  CONFERE(g.arquivos[g.achar("geral.conf")].dados == "filtro = nitido\n" && ler(y.raiz + "/config/geral.conf") == "filtro = nitido\n", "ajuste do console");

  // Apagado no Drive: volta a ser criado. Estados dos slots: só com a opção.
  g.arquivos[g.achar("gba/" + ja.jogo + ".srm")].lixo = true;
  por(caminho_save(jy), "Y5");
  y.n->opcoes({true, true, true});
  por(caminho_estado(jy, 3), "slot 3");
  y.fechar(jy);
  CONFERE(!g.achar("gba/" + ja.jogo + ".srm").empty() && !g.achar("gba/" + ja.jogo + ".3.state").empty(), "apagado no Drive");
  // Mais de uma página na lista.
  g.por_pagina = 2;
  fs::remove(caminho_save(jx));
  CONFERE(x.abrir(jx) != Nuvem::Abrir::Buscando && (x.n->abrir() == Nuvem::Abrir::Pronto || x.escolher(false) == Nuvem::Abrir::Pronto) && ler(caminho_save(jx)) == "Y5", "lista em páginas");
  for (const auto& p : g.problemas) CONFERE(false, "o Google recusaria: %s", p.c_str());
}

static void quedas(const std::string& tmp) {
  std::printf("== sem internet, no meio e cheio ==\n");
  falso::Google g;
  g.pendentes = 0;
  Console a(tmp + "/q", g);
  CONFERE(a.entrar(), "login");
  const LocalJogo j = a.jogo("snes", "Jogo");
  g.sem_internet = true;
  por(caminho_save(j), "um");
  a.fechar(j);
  CONFERE(a.n->situacao().fase == Fase::SemInternet && a.n->situacao().na_fila == 1 && ler(a.raiz + "/nuvem/fila.txt") == "snes\tJogo\n", "a fila: %s", a.n->situacao().texto.c_str());
  CONFERE(a.abrir(j) == Nuvem::Abrir::Pronto && a.n->aviso_ao_abrir().find("Vale o save do console") != std::string::npos && ler(caminho_save(j)) == "um", "abrir sem internet: %s", a.n->aviso_ao_abrir().c_str());
  a.n->jogando(true);
  const size_t antes = g.pedidos.size();
  g.sem_internet = false;
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  CONFERE(g.pedidos.size() == antes, "usou a internet durante o jogo");
  a.ligar();   // fechou o app com a fila cheia: na próxima vez ela sobe sozinha
  CONFERE(ate([&] { return !g.achar("snes/Jogo.srm").empty() && a.n->parada(); }) && a.n->situacao().na_fila == 0, "a fila não subiu depois");

  g.vencer_acesso();   // o acesso venceu antes da hora
  por(caminho_save(j), "dois");
  a.fechar(j);
  CONFERE(g.arquivos[g.achar("snes/Jogo.srm")].dados == "dois", "acesso vencido no meio");

  g.arquivos[g.achar("snes/Jogo.srm")].dados = "tres, de outro console";
  g.cair_no_meio = true;
  CONFERE(a.abrir(j) == Nuvem::Abrir::Pronto && ler(caminho_save(j)) == "dois" && a.n->aviso_ao_abrir().find("incompleto") != std::string::npos, "download cortado: %s", a.n->aviso_ao_abrir().c_str());
  g.cair_no_meio = false;
  CONFERE(a.abrir(j) == Nuvem::Abrir::Pronto && ler(caminho_save(j)) == "tres, de outro console", "depois do corte");

  g.cheio = true;
  por(caminho_save(j), "quatro");
  a.fechar(j);
  CONFERE(a.n->situacao().fase == Fase::Erro && a.n->situacao().texto.find("cheio") != std::string::npos && a.n->situacao().na_fila == 1, "Drive cheio: %s", a.n->situacao().texto.c_str());
  g.cheio = false;

  // "Jogar sem esperar": nada muda depois de desistir.
  a.ligar();
  ate([&] { return a.n->parada(); });
  g.arquivos[g.achar("snes/Jogo.srm")].dados = "da nuvem";
  a.n->antes_de_abrir(j), a.n->desistir_de_abrir();
  const std::string agora = ler(caminho_save(j));
  a.n->jogando(true);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CONFERE(ler(caminho_save(j)) == agora && a.n->abrir() == Nuvem::Abrir::Nada, "trocou o save durante o jogo");
  a.n->jogando(false);

  // Arquivo grande (envio em duas etapas) e estado que passa do limite.
  a.n->opcoes({true, true, true});
  por(caminho_save(j), std::string((6u << 20) + 7, 'g')), por(caminho_estado(j, SlotAuto), std::string(9u << 20, 'e'));
  a.n->antes_de_abrir(j);
  ate([&] { return a.n->abrir() != Nuvem::Abrir::Buscando; });
  if (a.n->abrir() == Nuvem::Abrir::Escolher) a.escolher(true);
  a.fechar(j);
  CONFERE(g.arquivos[g.achar("snes/Jogo.srm")].dados.size() == (6u << 20) + 7 && g.achar("snes/Jogo.auto.state").empty(), "arquivo grande");
  a.mostrar();
  for (const auto& p : g.problemas) CONFERE(false, "o Google recusaria: %s", p.c_str());
}

static void pastas(const std::string& tmp) {
  std::printf("== cartão do PS2 e dados do PSP ==\n");
  falso::Google g;
  g.pendentes = 0;
  Console a(tmp + "/pa", g), b(tmp + "/pb", g);
  CONFERE(a.entrar() && b.entrar(), "login");
  const LocalJogo ja = a.jogo("ps2", "God"), jb = b.jogo("ps2", "God");
  const std::string ca = a.raiz + "/saves/ps2/cartao/", cb = b.raiz + "/saves/ps2/cartao/";
  por(ca + "BASCUS-97399/icon.sys", "icone"), por(ca + "BASCUS-97399/sub/dados", std::string("\0\1\n\2", 4));
  a.fechar(ja);
  CONFERE(b.abrir(jb) == Nuvem::Abrir::Pronto && ler(cb + "BASCUS-97399/sub/dados") == std::string("\0\1\n\2", 4), "a pasta não chegou");
  fs::remove(cb + "BASCUS-97399/icon.sys"), por(cb + "BASCUS-97399/novo", "n");
  b.fechar(jb);
  CONFERE(a.abrir(ja) == Nuvem::Abrir::Pronto && !existe(ca + "BASCUS-97399/icon.sys") && ler(ca + "BASCUS-97399/novo") == "n", "a pasta trocada");
  std::string erro;
  CONFERE(a.n->desfazer(ja, erro) && ler(ca + "BASCUS-97399/icon.sys") == "icone" && !existe(ca + "BASCUS-97399/novo"), "desfazer a pasta: %s", erro.c_str());
  const std::string pp = a.raiz + "/dados/psp/ms/PSP/SAVEDATA/ULUS00000/";
  por(pp + "DATA.BIN", "psp");
  a.fechar(a.jogo("psp", "X"));
  CONFERE(b.abrir(b.jogo("psp", "X")) == Nuvem::Abrir::Pronto && ler(b.raiz + "/dados/psp/ms/PSP/SAVEDATA/ULUS00000/DATA.BIN") == "psp", "PSP");
  for (const char* ruim : {"../fora", "/fora", "a/../../fora", "c:fora", "a\\b", ""}) {
    const std::string t = std::string("RHPASTA1\n") + ruim + "\n1\nx";
    CONFERE(!abrir_pasta({t.begin(), t.end()}, tmp + "/pa/alvo", erro) && !existe(tmp + "/pa/fora") && !existe(tmp + "/fora"), "aceitou o nome \"%s\"", ruim);
  }
  for (const auto& p : g.problemas) CONFERE(false, "o Google recusaria: %s", p.c_str());
}

// Prompt N (D-583): a página Arquivos. Enviar, apagar do cartão, baixar de volta, trocar, apagar da nuvem.
static void arquivos(const std::string& tmp) {
  std::printf("== arquivos ==\n");
  falso::Google g;
  g.pendentes = 0;
  Console a(tmp + "/arq", g);
  CONFERE(a.entrar(), "login");
  const auto pedir = [&](Nuvem::Acao ac, const std::string& rel = "") {
    a.n->pedir(ac, rel);
    CONFERE(ate([&] { return !a.n->listando(); }), "o pedido não terminou: %s", a.n->situacao().texto.c_str());
  };
  const auto achar = [&](const std::string& rel) {
    for (const Arquivo& x : a.n->arquivos()) if (x.rel == rel) return x;
    return Arquivo{};
  };
  const std::string save = a.raiz + "/saves/snes/Jogo.srm", rel = "saves/snes/Jogo.srm";
  por(save, "save-1");
  por(a.raiz + "/estados/snes/Jogo.auto.state", "auto");
  por(a.raiz + "/saves/ps2/cartao/BASCUS-1/icon.sys", "ic");
  por(a.raiz + "/saves/snes/nota.txt", "não é save");
  pedir(Nuvem::Acao::Listar);
  Arquivo x = achar(rel);
  CONFERE(x.no_cartao && !x.na_nuvem && x.bytes_cartao == 6, "lista: só no cartão");
  CONFERE(achar("estados/snes/Jogo.auto.state").no_cartao && achar("saves/ps2/cartao/BASCUS-1.pasta").pasta, "lista: o estado e o cartão do PS2");
  CONFERE(a.n->arquivos().size() == 3, "a lista tem %zu (o .txt não entra)", a.n->arquivos().size());
  pedir(Nuvem::Acao::Enviar, rel);
  x = achar(rel);
  CONFERE(x.na_nuvem && x.iguais && !g.achar("snes/Jogo.srm").empty(), "enviar: %s", a.n->situacao().texto.c_str());
  pedir(Nuvem::Acao::Enviar, "saves/ps2/cartao/BASCUS-1.pasta");
  CONFERE(achar("saves/ps2/cartao/BASCUS-1.pasta").iguais, "enviar a pasta do PS2");
  pedir(Nuvem::Acao::ApagarCartao, rel);
  x = achar(rel);
  CONFERE(!existe(save) && !x.no_cartao && x.na_nuvem && ler(a.raiz + "/nuvem/antes/" + rel) == "save-1", "apagar do cartão: %s", a.n->situacao().texto.c_str());
  pedir(Nuvem::Acao::Baixar, rel);
  CONFERE(ler(save) == "save-1" && achar(rel).iguais, "baixar de volta: %s", a.n->situacao().texto.c_str());
  // Trocar (editar): o do cartão mudou e vai no lugar do da nuvem; depois a nuvem mudou e vem no lugar do do cartão.
  por(save, "save-2");
  pedir(Nuvem::Acao::Listar);
  CONFERE(!achar(rel).iguais && achar(rel).no_cartao && achar(rel).na_nuvem, "diferentes");
  pedir(Nuvem::Acao::Enviar, rel);
  CONFERE(g.arquivos[g.achar("snes/Jogo.srm")].dados == "save-2" && achar(rel).iguais, "trocar o da nuvem");
  g.arquivos[g.achar("snes/Jogo.srm")].dados = "save-3";
  pedir(Nuvem::Acao::Baixar, rel);
  CONFERE(ler(save) == "save-3" && ler(a.raiz + "/nuvem/antes/" + rel) == "save-2", "trocar o do cartão");
  pedir(Nuvem::Acao::ApagarNuvem, rel);
  x = achar(rel);
  CONFERE(!x.na_nuvem && x.no_cartao && g.achar("snes/Jogo.srm").empty() && ler(save) == "save-3", "apagar da nuvem: %s", a.n->situacao().texto.c_str());
  for (const char* ruim : {"saves/../fora.srm", "saves/snes/../../x.srm", "ajustes/geral.conf", "saves/snes/a\\b.srm", "x", "saves/ps2/cartao/...pasta"}) {
    pedir(Nuvem::Acao::Enviar, ruim);
    CONFERE(a.n->situacao().texto.find("recusado") != std::string::npos, "aceitou %s: %s", ruim, a.n->situacao().texto.c_str());
  }
  // Com um jogo aberto, nada da página corre; ao fechar, corre.
  a.n->jogando(true);
  a.n->pedir(Nuvem::Acao::Enviar, rel);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CONFERE(a.n->listando() && g.achar("snes/Jogo.srm").empty(), "correu com o jogo aberto");
  a.n->jogando(false);
  CONFERE(ate([&] { return !a.n->listando(); }) && !g.achar("snes/Jogo.srm").empty(), "não correu depois do jogo");
  // Sair da conta: o token some; a lista também.
  a.n->sair_da_conta();
  CONFERE(ate([&] { return a.n->situacao().fase == Fase::Desligada; }) && !existe(a.raiz + "/nuvem/conta.txt") && a.n->arquivos().empty(), "sair da conta");
  for (const auto& p : g.problemas) CONFERE(false, "o Google recusaria: %s", p.c_str());
}

// Prompt 4 (D-511): os ajustes novos (jogador 2, vibração, trapaças e patches ligados) sobem com os outros ajustes; os
// arquivos .cht e de patch não sobem.
static void ajustes_novos(const std::string& tmp) {
  std::printf("== ajustes do Prompt 4 ==\n");
  falso::Google g;
  g.pendentes = 0;
  Console a(tmp + "/p4a", g), b(tmp + "/p4b", g);
  CONFERE(a.entrar() && b.entrar(), "login dos dois");
  const LocalJogo ja = a.jogo("snes", "Jogo (Japan)"), jb = b.jogo("snes", "Jogo (Japan)");
  const std::string conf = "botao2.a = b\nvibracao = forte\ntrapacas_ligadas = 0,2\npatches_ligados = traducao.ips|correcao.bps\n";
  por(caminho_save(ja), "save"), por(a.raiz + "/config/snes/Jogo (Japan).conf", conf), por(a.raiz + "/config/geral.conf", "vibracao = fraca\n");
  por(a.raiz + "/cheats/snes/Jogo (Japan).cht", "cheats = 0\n"), por(a.raiz + "/patches/snes/Jogo (Japan)/traducao.ips", "PATCHEOF");
  a.fechar(ja);
  bool cht = false;
  for (const auto& [id, x] : g.arquivos) cht |= x.nome.ends_with(".cht") || x.nome.ends_with(".ips") || x.nome.find("traducao") != std::string::npos;
  CONFERE(!cht, "um .cht ou patch subiu");
  CONFERE(!g.achar("snes/Jogo (Japan).conf").empty() && g.arquivos[g.achar("snes/Jogo (Japan).conf")].dados == conf, "os ajustes do jogo");
  CONFERE(b.abrir(jb) == Nuvem::Abrir::Pronto && ler(b.raiz + "/config/snes/Jogo (Japan).conf") == conf && ler(b.raiz + "/config/geral.conf") == "vibracao = fraca\n", "chegaram no outro");
  CONFERE(!fs::exists(b.raiz + "/cheats/snes/Jogo (Japan).cht") && !fs::exists(b.raiz + "/patches/snes"), "o .cht e o patch não descem");
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const std::string tmp = argv[1];
  fs::create_directories(tmp);
  CONFERE(rede::md5({}) == "d41d8cd98f00b204e9800998ecf8427e", "md5 vazio");
  const std::string t80 = "12345678901234567890123456789012345678901234567890123456789012345678901234567890";
  CONFERE(rede::md5({reinterpret_cast<const uint8_t*>(t80.data()), 80}) == "57edf4a22be3c955ac49da2e2107b67a", "md5 de 80 letras");
  rede::Json j;
  CONFERE(rede::Json::ler(R"( {"a":[1,-2.5e1,true,null,"\u00e7\ud83c\udfae\n"],"b":{"c":{}}} )", j) && j["a"].lista()[1].numero() == -25 && j["a"].lista()[4].texto() == "ç🎮\n" && j["x"]["y"].texto().empty(), "JSON");
  for (const char* r : {"", "{", "{\"a\":}", "[1,]", "[1 2]", "{\"a\" 1}", "\"\\u12", "nul", "{}x"}) CONFERE(!rede::Json::ler(r, j), "JSON ruim aceito: %s", r);
  configuracao(tmp);
  entrada(tmp);
  sincronia(tmp);
  quedas(tmp);
  pastas(tmp);
  arquivos(tmp);
  ajustes_novos(tmp);
  std::printf("nuvem: %s\n", falhas ? "FALHOU" : "ok");
  return falhas ? 1 : 0;
}
