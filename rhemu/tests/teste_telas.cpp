// RH-Emu — Prompt V, item 3 (D-458): cada tela do app, no portátil (1280×720) e na TV (1920×1080), com o texto mais longo
// de cada item. Falha se algum texto sair da área segura da tela (a margem de Tela::kMargemX e kMargemY) ou passar por cima
// de outro texto. Confere todos os quadros apresentados, pelo diário da Tela (o que foi escrito, com a caixa de cada texto).
//
// Com RHEMU_FOTOS=<pasta>, grava uma foto (.ppm) de cada tela nova, para olhar.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "../src/app/app.hpp"
#include "../src/app/tela.hpp"
#include "../src/app/registro.hpp"
#include "rhemu/util.hpp"
#include "plataforma_falsa.hpp"

namespace fs = std::filesystem;
using namespace rhemu;
using namespace rhemu::app;
using namespace falsa;

namespace {
int falhas = 0;
#define CONFERE(x) do { if (!(x)) { std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #x); falhas++; } } while (0)

// O nome mais longo que um jogo costuma ter (com as etiquetas do No-Intro), e acentos.
const char* kNomeLongo = "Nome Muito Comprido de Um Jogo de Aventura com Subtítulo Também Comprido - Edição Especial de Aniversário (Brasil) (Rev 1) [!]";

struct Conferencia {
  std::set<std::string> erros;   // uma vez cada
  long quadros = 0, textos = 0;
  std::set<std::string> vistas;  // as telas vistas (pelo primeiro texto), para as fotos
  std::string fotos;
  int n_foto = 0;
  std::string tamanho;

  void conferir(Falsa& f, const Tela& t) {
    quadros++;
    const auto& e = f.escritos;
    textos += static_cast<long>(e.size());
    const float x0 = Tela::kMargemX - 0.05f, x1 = Tela::kLogL - Tela::kMargemX + 0.05f;
    const float y0 = Tela::kMargemY - 0.05f, y1 = Tela::kLogA - Tela::kMargemY + 0.05f;
    std::string tela = e.empty() ? "(sem texto)" : e.front().texto.substr(0, 40);
    for (size_t i = 0; i < e.size(); i++) {
      const auto& a = e[i];
      if (a.texto.empty() || a.l <= 0) continue;
      if (a.xf < x0 || a.xf + a.l > x1 || a.yf < y0 || a.yf + a.a > y1) {
        char b[160];
        std::snprintf(b, sizeof b, " fora da tela: x %.1f a %.1f, y %.1f a %.1f", a.xf, a.xf + a.l, a.yf, a.yf + a.a);
        erros.insert(tamanho + " [" + tela + "] \"" + a.texto.substr(0, 60) + "\"" + b);
      }
      for (size_t j = i + 1; j < e.size(); j++) {
        const auto& c = e[j];
        if (c.texto.empty() || c.l <= 0) continue;
        const float sx = std::min(a.xf + a.l, c.xf + c.l) - std::max(a.xf, c.xf);
        const float sy = std::min(a.yf + a.a, c.yf + c.a) - std::max(a.yf, c.yf);
        if (sx > 0.5f && sy > 0.5f)
          erros.insert(tamanho + " [" + tela + "] \"" + a.texto.substr(0, 50) + "\" por cima de \"" + c.texto.substr(0, 50) + "\"");
      }
    }
    std::string chave = tela;
    for (size_t i = 1; i < std::min<size_t>(e.size(), 3); i++) chave += "|" + e[i].texto.substr(0, 20);
    if (!fotos.empty() && vistas.insert(chave).second && n_foto < 60) {
      char nome[64];
      std::snprintf(nome, sizeof nome, "/%s-%02d.ppm", tamanho.c_str(), n_foto++);
      if (FILE* a = std::fopen((fotos + nome).c_str(), "wb")) {
        std::fprintf(a, "P6 %u %u 255\n", t.largura(), t.altura());
        for (unsigned k = 0; k < t.largura() * t.altura(); k++)
          for (int s = 16; s >= 0; s -= 8) std::fputc(static_cast<int>(t.pixels()[k] >> s & 255), a);
        std::fclose(a);
      }
    }
  }
};

void gravar(const std::string& c, const std::string& t) {
  std::string erro;
  CONFERE(gravar_atomico(c, std::vector<uint8_t>(t.begin(), t.end()), erro));
}

// Um app inteiro, do começo ao "+", com o robô andando pelas telas.
void rodar(Conferencia& cf, unsigned l, unsigned a, const std::string& raiz, Robo& r, bool applet = false) {
  Falsa f;
  f.tela_l = l, f.tela_a = a;
  f.applet = applet;
  f.robo = &r;
  f.limite = 30000;
  f.ao_apresentar = [&cf](Falsa& p, const Tela& t) { cf.conferir(p, t); };
  f.digitar = {kNomeLongo};
  ConfigApp c;
  c.raiz = raiz;
  c.fundo_animado = false;
  c.quadros_velocidade = 4;
  rodar_app(f, c);
  if (!r.falha.empty()) {
    std::fprintf(stderr, "robô perdido: %s\n", r.falha.c_str());
    falhas++;
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "uso: teste_telas <cartucho.sfc> <pasta temporária>\n");
    return 2;
  }
  const std::string cartucho = argv[1], raiz = argv[2];
  std::error_code ec;
  fs::remove_all(raiz, ec);
  CONFERE(preparar_pastas(raiz));
  CONFERE(registro().abrir(raiz + "/log.txt"));
  // Jogos de vários consoles (os que não são o SNES só aparecem na lista), um deles com o nome mais longo, um "onde parou" e
  // um tempo de jogo enorme (a linha de baixo do nome no comprimento máximo).
  fs::copy_file(cartucho, fs::path(raiz) / "jogos/snes" / (std::string(kNomeLongo) + ".sfc"), ec);
  fs::copy_file(cartucho, fs::path(raiz) / "jogos/snes/Aventura.sfc", ec);
  for (const char* p : {"jogos/nes/Corrida (Japão).nes", "jogos/gba/Ação Total (Europa) (En,Fr,De,Es,It).gba", "jogos/md/Zumbis.md"}) {
    fs::create_directories((fs::path(raiz) / p).parent_path(), ec);
    gravar(raiz + "/" + p, std::string(4096, '\0'));
  }
  fs::create_directories(fs::path(raiz) / "estados/snes", ec);
  gravar(raiz + "/estados/snes/" + kNomeLongo + ".auto.state", "x");
  gravar(raiz + "/jogados.txt", std::string("snes/") + kNomeLongo + "\t3599999\t2026-12-31 23:59\n");

  Conferencia cf;
  if (const char* f = std::getenv("RHEMU_FOTOS")) cf.fotos = f;
  for (const auto& [l, a, nome] : {std::tuple{1280u, 720u, "portatil"}, std::tuple{1920u, 1080u, "tv"}}) {
    cf.tamanho = nome;
    cf.vistas.clear();
    cf.n_foto = 0;
    {  // A lista, cada console, o menu do jogo, os ajustes (cada item) e o Teste de som.
      Robo r;
      r.esperar(20);
      for (int i = 0; i < 6; i++) r.apertar(TDireita).esperar(12);
      for (int i = 0; i < 6; i++) r.apertar(TEsquerda).esperar(4);
      r.apertar(TBaixo).esperar(12).apertar(TR).esperar(12).apertar(TL).esperar(12);
      r.apertar(TY).esperar(4).apertar(TBaixo).esperar(4).apertar(TB).esperar(4);
      // O de nome mais longo (com "onde parou" e o tempo de jogo enorme) e o menu dele.
      for (int i = 0; i < 4; i++) r.apertar(TL).esperar(2);   // o primeiro da lista (Aventura); o de nome longo é o 4º
      r.apertar(TBaixo).esperar(2).apertar(TBaixo).esperar(2).apertar(TBaixo).esperar(12).apertar(TY).esperar(4).apertar(TBaixo).esperar(4);
      // Prompt V (D-462): "Escolher capa" sem internet (a ajuda mais longa) e o "Buscar pelo nome" com o nome longo digitado.
      r.escolher("Escolher capa").ate([](Falsa& f) { return f.na_tela("Nenhum nome parecido"); }, "a página Escolher capa", 600).esperar(4).apertar(TB).esperar(4);
      r.escolher("Buscar pelo nome").ate([](Falsa& f) { return f.na_tela("Parecidos com"); }, "a busca pelo nome", 600).esperar(8).apertar(TB).esperar(4).apertar(TB).esperar(4);
      for (int i = 0; i < 4; i++) r.apertar(TL).esperar(2);
      r.apertar(TX).esperar(20).apertar(TB).esperar(6);   // o Pré-converter
      r.apertar(TMenos).escolher("Teste de velocidade").ate([](Falsa& f) { return f.na_tela("Pronto:") || f.na_tela("Cancelado"); }, "o fim do teste de velocidade", 20000)
          .esperar(4).apertar(TB).esperar(8);
      r.apertar(TMenos).esperar(4);
      for (int i = 0; i < 40; i++) r.apertar(TBaixo);
      r.escolher("Teste de som").ate([](Falsa& f) { return f.na_tela("Resultado"); }, "o fim do teste de som", 3000).esperar(4).apertar(TB).esperar(8);
      r.apertar(TMenos).escolher("Controles").esperar(2);
      for (int i = 0; i < 30; i++) r.apertar(TBaixo);
      r.apertar(TB).esperar(2).apertar(TB).esperar(4);
      // O jogo: o aviso de cima, o FPS, a barra lateral com cada item, e a volta.
      r.apertar(TA).ate([](Falsa& f) { return f.quadros_jogo > 90; }, "abrir o jogo e ver o FPS", 2000);
      r.apertar(TMais | TMenos).esperar(4);
      for (int i = 0; i < 40; i++) r.apertar(TBaixo);
      r.escolher("Voltar à biblioteca").esperar(10).apertar(TMais);
      rodar(cf, l, a, raiz, r);
    }
    {  // A lista vazia (o texto de ajuda mais longo).
      const std::string vazia = raiz + "-vazia";
      fs::remove_all(vazia, ec);
      CONFERE(preparar_pastas(vazia));
      Robo r;
      r.esperar(10).apertar(TMais);
      rodar(cf, l, a, vazia, r);
    }
    {  // O aviso do modo applet.
      Robo r;
      r.esperar(10).apertar(TMais);
      rodar(cf, l, a, raiz, r, true);
    }
  }
  std::printf("%ld quadros, %ld textos conferidos\n", cf.quadros, cf.textos);
  for (const auto& e : cf.erros) std::fprintf(stderr, "%s\n", e.c_str());
  CONFERE(cf.erros.empty());
  CONFERE(cf.quadros > 400);
  std::printf(falhas ? "%d falha(s)\n" : "tudo certo\n", falhas);
  return falhas ? 1 : 0;
}
