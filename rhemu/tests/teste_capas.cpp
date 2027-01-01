// RH-Emu — Prompt V, itens 4, 5 e 8 (D-460 a D-463): as capas dos jogos com o GitHub da Libretro de mentira
// (tests/site_falso.hpp). A ordem de busca (a imagem do dono, o nome pelo .dat, o nome do arquivo, o nome sem as etiquetas
// pela lista, nada achado, sem internet), a escolha por nome parecido, "Apagar capa", capas=0, e a tela da lista com e sem
// capas, por hash (o mesmo no PC e no ARM64).
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "../src/app/app.hpp"
#include "../src/app/capas.hpp"
#include "../src/app/imagem.hpp"
#include "../src/app/registro.hpp"
#include "../src/app/tela.hpp"
#include "plataforma_falsa.hpp"
#include "rhemu/util.hpp"
#include "site_falso.hpp"

namespace fs = std::filesystem;
using namespace rhemu;
using namespace rhemu::app;
namespace cp = rhemu::app::capas;

namespace {
int falhas = 0;
#define CONFERE(x) do { if (!(x)) { std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #x); falhas++; } } while (0)

void gravar(const std::string& c, const std::string& t) {
  std::string erro;
  fs::create_directories(fs::path(c).parent_path());
  CONFERE(gravar_atomico(c, std::vector<uint8_t>(t.begin(), t.end()), erro));
}

// Uma "capa" de l × a com uma cor por jogo (um degradê, para a redução ter o que misturar).
std::string capa_png(int l, int a, uint32_t cor) {
  Imagem i;
  i.l = l, i.a = a;
  i.px.resize(static_cast<size_t>(l) * a);
  for (int y = 0; y < a; y++)
    for (int x = 0; x < l; x++) {
      const uint32_t v = static_cast<uint32_t>((x * 255) / l);
      i.px[static_cast<size_t>(y) * l + x] = 0xFF000000u | (cor & 0xFFFF00u) | v;
    }
  const auto p = png(i);
  return std::string(p.begin(), p.end());
}

std::string dat_snes() {
  return "clrmamepro (\n\tname \"Nintendo - Super Nintendo Entertainment System\"\n)\n\n"
         "game (\n\tname \"Jogo Oficial (USA)\"\n\tregion \"USA\"\n"
         "\trom ( name \"Jogo Oficial (USA).sfc\" size 4096 crc " + std::string("%CRC%") + " md5 00 sha1 00 )\n)\n"
         "game (\n\tname \"Outro do Dat (Japan)\"\n\trom ( name \"Outro do Dat (Japan).sfc\" size 1 crc 12345678 md5 00 )\n)\n";
}

std::string arvore(const std::vector<std::string>& nomes) {
  std::string s = "{\"sha\":\"abc\",\"tree\":[";
  for (size_t i = 0; i < nomes.size(); i++) s += (i ? "," : "") + std::string("{\"path\":\"") + nomes[i] + ".png\",\"type\":\"blob\",\"sha\":\"x\"}";
  return s + "],\"truncated\":false}";
}

const std::string kApi = "https://api.github.com/repos/libretro-thumbnails/Nintendo_-_Super_Nintendo_Entertainment_System/git/trees/";

void servir(falso::Libretro& site, const std::string& crc) {
  std::string d = dat_snes();
  d.replace(d.find("%CRC%"), 5, crc);
  site.arquivos[cp::url_dat("snes")] = d;
  site.arquivos[cp::url_imagem("snes", "caixa", "Jogo Oficial (USA)")] = capa_png(512, 448, 0xFF2040);
  site.arquivos[cp::url_imagem("snes", "caixa", "Outro Jogo (Europe)")] = capa_png(300, 420, 0x40FF20);
  site.arquivos[cp::url_imagem("snes", "caixa", "Terceiro (USA)")] = capa_png(200, 200, 0x2040FF);
  site.arquivos[cp::url_imagem("snes", "caixa", "Super Coisa: Edição/Final (USA)")] = capa_png(64, 64, 0xFFFF00);
  site.arquivos[kApi + "master"] = "{\"sha\":\"m\",\"tree\":[{\"path\":\"Named_Boxarts\",\"type\":\"tree\",\"sha\":\"caixas\"},"
                                   "{\"path\":\"Named_Titles\",\"type\":\"tree\",\"sha\":\"titulos\"}]}";
  site.arquivos[kApi + "caixas"] = arvore({"Jogo Oficial (USA)", "Outro Jogo (Europe)", "Terceiro (Japan)", "Terceiro (USA)",
                                           "Super Coisa_ Edição_Final (USA)", "Nada a Ver (USA)", "Aventura Nada (Europe)"});
}

const Imagem* esperar_capa(cp::Capas& c, const std::string& sis, const std::string& cam, int lado) {
  for (int i = 0; i < 400; i++) {
    if (const Imagem* im = c.capa(sis, cam, lado)) return im;
    c.esperar(0.05);
  }
  return nullptr;
}

void funcoes() {
  CONFERE(cp::crc32(reinterpret_cast<const uint8_t*>("123456789"), 9) == 0xCBF43926u);
  CONFERE(cp::nome_libretro("A&B*C/D:E`F<G>H?I\\J|K\"L") == "A_B_C_D_E_F_G_H_I_J_K_L");
  CONFERE(cp::sem_etiquetas("Super Mario World (USA) [!]") == "Super Mario World");
  CONFERE(cp::sem_etiquetas("Zelda (Europe) (En,Fr,De) (Rev 1)") == "Zelda");
  CONFERE(cp::sem_etiquetas("(Só etiqueta)") == "(Só etiqueta)");
  CONFERE(cp::pasta_tipo("caixa") == "Named_Boxarts" && cp::pasta_tipo("titulo") == "Named_Titles" && cp::pasta_tipo("jogo") == "Named_Snaps");
  CONFERE(cp::url_imagem("snes", "caixa", "Super Mario World (USA)") ==
          "https://raw.githubusercontent.com/libretro-thumbnails/Nintendo_-_Super_Nintendo_Entertainment_System/master/Named_Boxarts/Super%20Mario%20World%20%28USA%29.png");
  CONFERE(cp::url_dat("ps1") == "https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/redump/Sony%20-%20PlayStation.dat");
  CONFERE(cp::url_dat("md") == "https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/no-intro/Sega%20-%20Mega%20Drive%20-%20Genesis.dat");
  CONFERE(cp::repositorio("3ds").empty() && !cp::repositorio("saturn").empty());
  // O índice do .dat: o CRC e o código do disco (vários, separados por vírgula), só letras e números.
  const std::string ind = cp::indice_do_dat(
      "clrmamepro (\n\tname \"x\"\n)\n\ngame (\n\tname \"Jogo de Disco (USA)\"\n\tserial \"SLUS-00001, SLUS-00002\"\n"
      "\trom ( name \"a.bin\" size 1 crc abcdef01 md5 00 serial \"SLUS-00001\" )\n)\n");
  CONFERE(ind.find("crc:ABCDEF01\tJogo de Disco (USA)\n") != std::string::npos);
  CONFERE(ind.find("serial:SLUS00001\tJogo de Disco (USA)\n") != std::string::npos);
  CONFERE(ind.find("serial:SLUS00002\tJogo de Disco (USA)\n") != std::string::npos);
  // Os parecidos: o mesmo jogo primeiro, com a região do arquivo; sem repetir; no máximo n.
  const std::vector<std::string> lista = {"Super Mario World (Japan)", "Super Mario World (USA)", "Super Mario World (Europe)",
                                          "Super Mario Kart (USA)", "Mario Paint (USA)", "Donkey Kong Country (USA)",
                                          "Super Mario World (USA)", "Super Mário World 2 (USA)"};
  auto p = cp::parecidos("Super Mario World (Europe) [!]", lista, 3);
  CONFERE(p.size() == 3 && p[0] == "Super Mario World (Europe)");
  p = cp::parecidos("super mario world", lista, 10);
  CONFERE(!p.empty() && p[0] == "Super Mario World (USA)");
  CONFERE(std::count(p.begin(), p.end(), "Super Mario World (USA)") == 1);
  CONFERE(std::find(p.begin(), p.end(), "Donkey Kong Country (USA)") == p.end());
  p = cp::parecidos("mario world 2", lista, 1);
  CONFERE(p.size() == 1 && p[0] == "Super Mário World 2 (USA)");
}

// A ordem de busca, na classe Capas.
void busca(const std::string& raiz) {
  const std::string jogos = raiz + "/jogos/snes/";
  const std::string rom(4096, '\x5A');
  gravar(jogos + "Dono.sfc", rom + "1");
  gravar(jogos + "jogo-b.sfc", rom);   // o CRC está no .dat: "Jogo Oficial (USA)"
  gravar(jogos + "Outro Jogo (Europe).sfc", rom + "22");
  gravar(jogos + "Terceiro (Brasil) [!].sfc", rom + "333");
  gravar(jogos + "Nada Aqui.sfc", rom + "4444");
  gravar(jogos + "Sem Rede.sfc", rom + "55555");
  char crc[16];
  std::snprintf(crc, sizeof crc, "%08X", cp::crc32(reinterpret_cast<const uint8_t*>(rom.data()), rom.size()));
  // A imagem do dono (JPG não precisa: o stb_image lê os dois; aqui um PNG grande, que fica do tamanho do cartão).
  gravar(raiz + "/capas/snes/Dono.png", capa_png(600, 300, 0x808080));

  falso::Libretro site;
  servir(site, crc);
  {
    cp::Capas c(raiz, "caixa", true, [&] { return std::make_unique<falso::HttpLibretro>(site); });
    // 1. a do dono, sem internet nenhuma
    const Imagem* im = esperar_capa(c, "snes", jogos + "Dono.sfc", 48);
    CONFERE(im && im->l == 48 && im->a == 24);
    CONFERE(c.do_dono("snes", jogos + "Dono.sfc"));
    CONFERE(site.quantos("https://") == 0);
    // 2. pelo CRC no .dat
    im = esperar_capa(c, "snes", jogos + "jogo-b.sfc", 72);
    CONFERE(im && im->l == 72 && im->a == 63);   // 512 × 448 cabendo em 72 × 72
    CONFERE(site.quantos(cp::url_dat("snes")) == 1);
    CONFERE(site.quantos(cp::url_imagem("snes", "caixa", "Jogo Oficial (USA)")) == 1);
    CONFERE(fs::exists(raiz + "/capas/snes/baixadas-caixa/jogo-b.sfc.png"));
    CONFERE(fs::exists(raiz + "/capas/snes/libretro-indice.txt"));
    {
      std::vector<uint8_t> d;
      std::string e;
      Imagem g;
      CONFERE(ler_arquivo(raiz + "/capas/snes/baixadas-caixa/jogo-b.sfc.png", d, e) && ler_imagem(d, g));
      CONFERE(g.l == cp::kLadoCartao && g.a == 140);   // reduzida para a lista antes de ir para o cartão
    }
    // 3. pelo nome do arquivo
    im = esperar_capa(c, "snes", jogos + "Outro Jogo (Europe).sfc", 48);
    CONFERE(im && im->a == 48 && im->l == 34);
    // 4. sem as etiquetas, pela lista da Libretro: a região mais parecida (não há "Brasil": fica a dos EUA)
    im = esperar_capa(c, "snes", jogos + "Terceiro (Brasil) [!].sfc", 48);
    CONFERE(im && im->l == 48);
    CONFERE(site.quantos(cp::url_imagem("snes", "caixa", "Terceiro (USA)")) == 1);
    CONFERE(site.quantos(kApi) == 2);   // a lista, uma vez: a raiz e a pasta
    CONFERE(fs::exists(raiz + "/capas/snes/libretro-caixa.txt"));
    // 5. nada achado: o quadro do console, e anota para não tentar de novo
    for (int i = 0; i < 50 && !c.capa("snes", jogos + "Nada Aqui.sfc", 48); i++) c.esperar(0.05);
    CONFERE(!c.capa("snes", jogos + "Nada Aqui.sfc", 48));
    CONFERE(!c.tem_capa("snes", jogos + "Nada Aqui.sfc"));
    // 6. sem internet: nada de "não achou"
    site.fora = true;
    c.capa("snes", jogos + "Sem Rede.sfc", 48);
    c.esperar(5);
    CONFERE(!c.capa("snes", jogos + "Sem Rede.sfc", 48));
    site.fora = false;
    CONFERE(site.problemas.empty());
  }
  {
    std::vector<uint8_t> d;
    std::string e;
    CONFERE(ler_arquivo(raiz + "/capas/snes/nao-achou-caixa.txt", d, e));
    const std::string s(d.begin(), d.end());
    CONFERE(s.find("Nada Aqui.sfc\t") != std::string::npos);
    CONFERE(s.find("Sem Rede.sfc") == std::string::npos);
  }
  {  // Outra vez (o app aberto de novo): as baixadas vêm do cartão, o "não achou" não pede nada, o "sem internet" tenta.
    const int antes = site.quantos("https://");
    cp::Capas c(raiz, "caixa", true, [&] { return std::make_unique<falso::HttpLibretro>(site); });
    CONFERE(esperar_capa(c, "snes", jogos + "jogo-b.sfc", 48) != nullptr);
    c.capa("snes", jogos + "Nada Aqui.sfc", 48);
    c.esperar(5);
    CONFERE(site.quantos("https://") == antes);
    const Imagem* im = esperar_capa(c, "snes", jogos + "Sem Rede.sfc", 48);
    CONFERE(!im);   // não existe na Libretro
    CONFERE(site.quantos(cp::url_imagem("snes", "caixa", "Sem Rede")) == 1);

    // 7. "Escolher capa": os parecidos da lista (já no cartão) e a escolha guardada
    c.pedir_parecidos("snes", jogos + "Nada Aqui.sfc");
    std::vector<std::string> nomes;
    std::string erro;
    for (int i = 0; i < 200 && !c.parecidos_prontos(nomes, erro); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CONFERE(!nomes.empty() && nomes.size() <= 10);
    CONFERE(!nomes.empty() && (nomes[0] == "Nada a Ver (USA)" || nomes[0] == "Aventura Nada (Europe)"));
    CONFERE(site.quantos(kApi) == 2);   // a lista não foi baixada de novo
    c.escolher("snes", jogos + "Nada Aqui.sfc", "Super Coisa: Edição/Final (USA)");
    im = esperar_capa(c, "snes", jogos + "Nada Aqui.sfc", 48);
    CONFERE(im && im->l == 48);
    CONFERE(site.quantos(cp::url_imagem("snes", "caixa", "Super Coisa: Edição/Final (USA)")) == 1);
    CONFERE(cp::url_imagem("snes", "caixa", "Super Coisa: Edição/Final (USA)").find("Super%20Coisa_%20Edi%C3%A7%C3%A3o_Final") != std::string::npos);
    // "Buscar pelo nome": o que a pessoa digitou
    c.pedir_parecidos("snes", jogos + "Nada Aqui.sfc", "terceiro");
    nomes.clear();
    for (int i = 0; i < 200 && !c.parecidos_prontos(nomes, erro); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CONFERE(nomes.size() >= 2 && nomes[0].rfind("Terceiro (", 0) == 0);
    // 8. "Apagar capa": fica sem e não baixa de novo
    c.apagar("snes", jogos + "jogo-b.sfc");
    c.capa("snes", jogos + "jogo-b.sfc", 48);
    c.esperar(5);
    CONFERE(!c.capa("snes", jogos + "jogo-b.sfc", 48));
    CONFERE(!fs::exists(raiz + "/capas/snes/baixadas-caixa/jogo-b.sfc.png"));
    CONFERE(site.quantos(cp::url_imagem("snes", "caixa", "Jogo Oficial (USA)")) == 1);
  }
  {  // A escolha e o "apagar" ficam guardados por jogo.
    std::vector<uint8_t> d;
    std::string e;
    CONFERE(ler_arquivo(raiz + "/capas/snes/escolhas.txt", d, e));
    const std::string s(d.begin(), d.end());
    CONFERE(s.find("Nada Aqui.sfc\tSuper Coisa: Edição/Final (USA)\n") != std::string::npos);
    CONFERE(s.find("jogo-b.sfc\t-\n") != std::string::npos);
  }
  {  // 9. capas=0: só o cartão; a internet só com "Baixar capas de todos"
    fs::remove_all(raiz + "/capas/snes/baixadas-caixa");
    fs::remove(raiz + "/capas/snes/escolhas.txt");
    fs::remove(raiz + "/capas/snes/nao-achou-caixa.txt");
    const int antes = site.quantos("https://");
    cp::Capas c(raiz, "caixa", false, [&] { return std::make_unique<falso::HttpLibretro>(site); });
    CONFERE(esperar_capa(c, "snes", jogos + "Dono.sfc", 48) != nullptr);
    c.capa("snes", jogos + "jogo-b.sfc", 48);
    c.esperar(5);
    CONFERE(!c.capa("snes", jogos + "jogo-b.sfc", 48));
    CONFERE(site.quantos("https://") == antes);
    c.baixar_todos({{"snes", jogos + "jogo-b.sfc"}, {"snes", jogos + "Dono.sfc"}, {"3ds", "x.3ds"}});
    c.esperar(5);
    CONFERE(c.capa("snes", jogos + "jogo-b.sfc", 48) != nullptr);
    CONFERE(site.quantos("https://") == antes + 1);
  }
  {  // 10. sem internet nenhuma (o aparelho não tem): só o cartão, sem travar
    cp::Capas c(raiz, "caixa", true, [] { return std::unique_ptr<rede::Http>(); });
    c.capa("snes", jogos + "jogo-b.sfc", 48);
    c.capa("snes", jogos + "Sem Rede.sfc", 48);
    CONFERE(c.esperar(5));
    CONFERE(c.capa("snes", jogos + "jogo-b.sfc", 48) != nullptr);
    CONFERE(!c.capa("snes", jogos + "Sem Rede.sfc", 48));
  }
}

// Prompt L (D-591 a D-594): o fundo da lista com a cena do jogo (Named_Snaps), a tela de título como reserva (Named_Titles), a
// imagem do dono primeiro (e nunca apagada), sem internet, o pronto guardado no cartão no tamanho da tela e só três na memória.
cp::Opcoes opcoes_cenas(const std::string& fundo_jogo = "cena") {
  cp::Opcoes o;
  o.sub = "cenas";
  o.tipos = cp::tipos_do_fundo(fundo_jogo);
  o.max_l = 640, o.max_a = 480;
  o.fundo = true;
  o.rotulo = "Baixando cenas: ";
  return o;
}

const Imagem* esperar_fundo(cp::Capas& c, const std::string& sis, const std::string& cam, int l, int a, cp::Capas::Situacao* sit = nullptr) {
  cp::Capas::Situacao s = cp::Capas::Situacao::Vindo;
  for (int i = 0; i < 400; i++) {
    if (const Imagem* im = c.fundo(sis, cam, l, a, &s)) {
      if (sit) *sit = s;
      return im;
    }
    if (s == cp::Capas::Situacao::Nenhum) break;
    c.esperar(0.05);
  }
  if (sit) *sit = s;
  return nullptr;
}

// O brilho médio (0 a 255) e se é todo opaco.
double brilho(const Imagem& im, bool* opaco = nullptr) {
  double s = 0;
  bool op = true;
  for (const uint32_t v : im.px) {
    s += ((v >> 16) & 255) + ((v >> 8) & 255) + (v & 255);
    op &= (v >> 24) == 255;
  }
  if (opaco) *opaco = op;
  return s / (3.0 * static_cast<double>(im.px.size()));
}

std::string ler_texto(const std::string& c) {
  std::vector<uint8_t> d;
  std::string e;
  if (!ler_arquivo(c, d, e)) return {};
  return std::string(d.begin(), d.end());
}

void cenas(const std::string& raiz) {
  std::error_code ec;
  fs::remove_all(raiz, ec);
  CONFERE(preparar_pastas(raiz));
  const std::string jogos = raiz + "/jogos/snes/";
  const std::string rom(4096, '\x5A');
  gravar(jogos + "Dono.sfc", rom + "1");
  gravar(jogos + "jogo-b.sfc", rom);                       // pelo CRC: "Jogo Oficial (USA)", que tem cena
  gravar(jogos + "Outro Jogo (Europe).sfc", rom + "22");   // sem cena, com tela de título
  gravar(jogos + "Nada Aqui.sfc", rom + "4444");           // sem nenhuma das duas
  gravar(jogos + "Sem Rede.sfc", rom + "55555");
  for (int i = 0; i < 5; i++) gravar(jogos + "Rolar " + std::to_string(i) + ".sfc", rom + std::string(static_cast<size_t>(10 + i), 'r'));
  char crc[16];
  std::snprintf(crc, sizeof crc, "%08X", cp::crc32(reinterpret_cast<const uint8_t*>(rom.data()), rom.size()));
  // A imagem do dono: um PNG grande e claro (o fundo fica escuro do mesmo jeito).
  gravar(raiz + "/capas/snes/cenas/Dono.png", capa_png(800, 600, 0xFFFFFF));
  falso::Libretro site;
  servir(site, crc);
  site.arquivos[cp::url_imagem("snes", "jogo", "Jogo Oficial (USA)")] = capa_png(256, 224, 0xFF8040);
  site.arquivos[cp::url_imagem("snes", "titulo", "Outro Jogo (Europe)")] = capa_png(320, 240, 0x40FF80);
  for (int i = 0; i < 5; i++) site.arquivos[cp::url_imagem("snes", "jogo", "Rolar " + std::to_string(i))] = capa_png(64, 56, 0x102030u * static_cast<uint32_t>(i + 1));
  // A lista das cenas (Named_Snaps) para "Escolher fundo".
  site.arquivos[kApi + "master"] = "{\"sha\":\"m\",\"tree\":[{\"path\":\"Named_Boxarts\",\"type\":\"tree\",\"sha\":\"caixas\"},"
                                   "{\"path\":\"Named_Snaps\",\"type\":\"tree\",\"sha\":\"cenas\"},"
                                   "{\"path\":\"Named_Titles\",\"type\":\"tree\",\"sha\":\"titulos\"}]}";
  site.arquivos[kApi + "cenas"] = arvore({"Jogo Oficial (USA)", "Rolar 0", "Rolar 1", "Rolar 2", "Rolar 3", "Rolar 4"});
  const int L = 320, A = 180;   // pequeno para o teste andar (o app pede o tamanho da tela)
  {
    cp::Capas c(raiz, opcoes_cenas(), true, [&] { return std::make_unique<falso::HttpLibretro>(site); });
    // 1. a do dono, sem pedir nada, pronta no tamanho pedido, opaca e escurecida
    cp::Capas::Situacao sit;
    const Imagem* im = esperar_fundo(c, "snes", jogos + "Dono.sfc", L, A, &sit);
    CONFERE(im && im->l == L && im->a == A && sit == cp::Capas::Situacao::Pronto);
    bool opaco = false;
    if (im) {
      const double b = brilho(*im, &opaco);
      CONFERE(opaco && b > 40 && b < 120);   // a imagem quase branca fica escura (o texto continua legível)
    }
    CONFERE(c.do_dono("snes", jogos + "Dono.sfc"));
    CONFERE(site.quantos("https://") == 0);
    c.esperar(5);
    CONFERE(fs::exists(raiz + "/capas/snes/cenas/prontas-320x180/Dono.sfc.png"));
    // 2. a cena pelo CRC (Named_Snaps), guardada em cenas/baixadas-jogo/ e pronta em prontas-320x180/
    im = esperar_fundo(c, "snes", jogos + "jogo-b.sfc", L, A, &sit);
    CONFERE(im && im->l == L && im->a == A);
    CONFERE(site.quantos(cp::url_imagem("snes", "jogo", "Jogo Oficial (USA)")) == 1);
    CONFERE(site.quantos(cp::url_imagem("snes", "titulo", "Jogo Oficial (USA)")) == 0);   // achou a cena: nem procura o título
    c.esperar(5);   // o pronto vai para o cartão depois de aparecer
    CONFERE(fs::exists(raiz + "/capas/snes/cenas/baixadas-jogo/jogo-b.sfc.png"));
    CONFERE(fs::exists(raiz + "/capas/snes/cenas/prontas-320x180/jogo-b.sfc.png"));
    CONFERE(ler_texto(raiz + "/capas/snes/cenas/prontas-320x180/prontas.txt").find("jogo-b.sfc\t") != std::string::npos);
    CONFERE(!fs::exists(raiz + "/capas/snes/baixadas-caixa"));   // as capas não foram mexidas
    // A cena desfocada: nenhum salto grande entre dois pontos vizinhos (a imagem de teste tem um degradê com saltos de 255).
    if (im) {
      int salto = 0;
      for (int y = 0; y < A; y++)
        for (int x = 1; x < L; x++) salto = std::max(salto, std::abs(static_cast<int>(im->px[static_cast<size_t>(y) * L + x] & 255) -
                                                                        static_cast<int>(im->px[static_cast<size_t>(y) * L + x - 1] & 255)));
      CONFERE(salto < 24);
    }
    // 3. sem cena, a tela de título (Named_Titles), pelo nome do arquivo
    im = esperar_fundo(c, "snes", jogos + "Outro Jogo (Europe).sfc", L, A);
    CONFERE(im != nullptr);
    CONFERE(site.quantos(cp::url_imagem("snes", "jogo", "Outro Jogo (Europe)")) == 1);
    CONFERE(site.quantos(cp::url_imagem("snes", "titulo", "Outro Jogo (Europe)")) == 1);
    CONFERE(fs::exists(raiz + "/capas/snes/cenas/baixadas-titulo/Outro Jogo (Europe).sfc.png"));
    // 4. nenhuma das duas: o fundo do console (Nenhum), anotado nos dois tipos
    im = esperar_fundo(c, "snes", jogos + "Nada Aqui.sfc", L, A, &sit);
    CONFERE(!im && sit == cp::Capas::Situacao::Nenhum);
    CONFERE(ler_texto(raiz + "/capas/snes/cenas/nao-achou-jogo.txt").find("Nada Aqui.sfc\t") != std::string::npos);
    CONFERE(ler_texto(raiz + "/capas/snes/cenas/nao-achou-titulo.txt").find("Nada Aqui.sfc\t") != std::string::npos);
    // 6. rolar: só o escolhido e os vizinhos ficam na memória; os outros saem (e voltam do cartão quando pedidos)
    for (int i = 0; i < 5; i++) {
      std::vector<std::pair<std::string, std::string>> v;
      for (int d : {0, -1, 1})
        if (i + d >= 0 && i + d < 5) v.push_back({"snes", jogos + "Rolar " + std::to_string(i + d) + ".sfc"});
      c.perto(v, L, A);
      CONFERE(esperar_fundo(c, "snes", v[0].second, L, A) != nullptr);
      c.esperar(5);
      CONFERE(c.na_memoria() <= 3);
    }
    CONFERE(c.na_memoria() == 2);   // o último e o vizinho
    c.soltar();
    CONFERE(c.na_memoria() == 0);
    // "Apagar fundo" na do dono: a imagem dele continua no cartão e continua valendo
    c.apagar("snes", jogos + "Dono.sfc");
    CONFERE(fs::exists(raiz + "/capas/snes/cenas/Dono.png"));
    CONFERE(esperar_fundo(c, "snes", jogos + "Dono.sfc", L, A) != nullptr);
    // 5. sem internet: Nenhum por enquanto, sem anotar "não achou" (tenta de novo depois)
    site.fora = true;
    im = esperar_fundo(c, "snes", jogos + "Sem Rede.sfc", L, A, &sit);
    CONFERE(!im && sit == cp::Capas::Situacao::Nenhum);
    site.fora = false;
    CONFERE(ler_texto(raiz + "/capas/snes/cenas/nao-achou-jogo.txt").find("Sem Rede") == std::string::npos);
    CONFERE(site.problemas.empty());
  }
  {  // 7. outra vez (o app aberto de novo): tudo do cartão, já pronto: nenhum pedido, nenhum pronto refeito; a sem rede tenta
    const int antes = site.quantos("https://");
    const auto quando = fs::last_write_time(raiz + "/capas/snes/cenas/prontas-320x180/jogo-b.sfc.png");
    cp::Capas c(raiz, opcoes_cenas(), true, [&] { return std::make_unique<falso::HttpLibretro>(site); });
    CONFERE(esperar_fundo(c, "snes", jogos + "jogo-b.sfc", L, A) != nullptr);
    CONFERE(esperar_fundo(c, "snes", jogos + "Outro Jogo (Europe).sfc", L, A) != nullptr);
    cp::Capas::Situacao sit;
    CONFERE(!esperar_fundo(c, "snes", jogos + "Nada Aqui.sfc", L, A, &sit) && sit == cp::Capas::Situacao::Nenhum);
    CONFERE(site.quantos("https://") == antes);
    CONFERE(fs::last_write_time(raiz + "/capas/snes/cenas/prontas-320x180/jogo-b.sfc.png") == quando);
    // outro tamanho de tela (a TV): outro pronto, da mesma imagem do cartão, sem internet
    const Imagem* im = esperar_fundo(c, "snes", jogos + "jogo-b.sfc", 480, 270);
    CONFERE(im && im->l == 480 && im->a == 270);
    c.esperar(5);
    CONFERE(fs::exists(raiz + "/capas/snes/cenas/prontas-480x270/jogo-b.sfc.png"));
    CONFERE(site.quantos("https://") == antes);
    // o dono trocou a imagem dele: o pronto é refeito
    const Imagem* velho = esperar_fundo(c, "snes", jogos + "Dono.sfc", L, A);
    const std::vector<uint32_t> era = velho ? velho->px : std::vector<uint32_t>();
    gravar(raiz + "/capas/snes/cenas/Dono.png", capa_png(800, 600, 0x2040FF));
    c.soltar();
    const Imagem* novo = esperar_fundo(c, "snes", jogos + "Dono.sfc", L, A);
    CONFERE(novo && novo->px != era);
    // 8. "Escolher fundo": os nomes parecidos da lista de cenas (Named_Snaps) e a escolha guardada em cenas/escolhas.txt
    c.pedir_parecidos("snes", jogos + "Nada Aqui.sfc", "rolar");
    std::vector<std::string> nomes;
    std::string erro;
    for (int i = 0; i < 200 && !c.parecidos_prontos(nomes, erro); i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CONFERE(!nomes.empty() && nomes[0].rfind("Rolar ", 0) == 0);
    c.escolher("snes", jogos + "Nada Aqui.sfc", "Rolar 3");
    CONFERE(esperar_fundo(c, "snes", jogos + "Nada Aqui.sfc", L, A) != nullptr);
    CONFERE(ler_texto(raiz + "/capas/snes/cenas/escolhas.txt").find("Nada Aqui.sfc\tRolar 3\n") != std::string::npos);
    CONFERE(!fs::exists(raiz + "/capas/snes/escolhas.txt"));   // a escolha da capa é outra
    // a sem rede, com a internet de volta (a instância nova não tem a espera de 2 minutos)
    CONFERE(!esperar_fundo(c, "snes", jogos + "Sem Rede.sfc", L, A, &sit) && sit == cp::Capas::Situacao::Nenhum);
    CONFERE(site.quantos(cp::url_imagem("snes", "jogo", "Sem Rede")) == 1);
  }
  {  // 9. fundo_jogo=titulo: a tela de título primeiro; a cena é a reserva
    CONFERE((cp::tipos_do_fundo("titulo") == std::vector<std::string>{"titulo", "jogo"}));
    CONFERE((cp::tipos_do_fundo("cena") == std::vector<std::string>{"jogo", "titulo"}));
    fs::remove_all(raiz + "/capas/snes/cenas/baixadas-jogo", ec);
    fs::remove_all(raiz + "/capas/snes/cenas/baixadas-titulo", ec);
    cp::Capas c(raiz, opcoes_cenas("titulo"), true, [&] { return std::make_unique<falso::HttpLibretro>(site); });
    CONFERE(esperar_fundo(c, "snes", jogos + "jogo-b.sfc", L, A) != nullptr);   // não há título: a cena
    CONFERE(site.quantos(cp::url_imagem("snes", "titulo", "Jogo Oficial (USA)")) == 1);
    CONFERE(fs::exists(raiz + "/capas/snes/cenas/baixadas-jogo/jogo-b.sfc.png"));
  }
  {  // 10. sem internet nenhuma (o aparelho não tem) e capas=0: só o cartão, sem travar
    fs::remove_all(raiz + "/capas/snes/cenas/prontas-320x180", ec);
    cp::Capas c(raiz, opcoes_cenas(), false, [] { return std::unique_ptr<rede::Http>(); });
    CONFERE(esperar_fundo(c, "snes", jogos + "Dono.sfc", L, A) != nullptr);
    CONFERE(esperar_fundo(c, "snes", jogos + "jogo-b.sfc", L, A) != nullptr);   // a baixada antes, do cartão
    cp::Capas::Situacao sit;
    CONFERE(!esperar_fundo(c, "snes", jogos + "Rolar 0.sfc", L, A, &sit) && sit == cp::Capas::Situacao::Nenhum);   // capas=0: não baixa
    CONFERE(c.esperar(5));
  }
}

// A tela da lista com e sem capas, no portátil e na TV: o hash do último quadro (o mesmo no PC e no ARM64).
uint64_t tela_da_lista(const std::string& raiz, unsigned l, unsigned a, falso::Libretro* site) {
  falsa::Falsa f;
  f.tela_l = l, f.tela_a = a;
  falsa::Robo r;
  r.esperar(150).apertar(TBaixo);
  int quietos = 0;
  // Prompt L: com a internet, espera a cena do escolhido ficar pronta (e as filas das duas threads esvaziarem).
  if (site) {
    const std::string tab = raiz + "/capas/snes/cenas/prontas-" + std::to_string(l) + "x" + std::to_string(a) + "/prontas.txt";
    r.ate([tab, &quietos](falsa::Falsa& p) {
      quietos = fs::exists(tab) && !p.na_tela("Baixando") ? quietos + 1 : 0;
      return quietos > 30;
    }, "a cena do escolhido", 1500);
  }
  r.esperar(60).apertar(TMais);
  f.robo = &r;
  f.limite = 4000;
  if (site) f.internet_capas = [site] { return std::make_unique<falso::HttpLibretro>(*site); };
  uint64_t h = 0;
  int n = 0;
  bool baixando = false;
  f.ao_apresentar = [&](falsa::Falsa& p, const Tela& t) {
    if (n++ < 150) std::this_thread::sleep_for(std::chrono::milliseconds(8));   // tempo para a thread das capas
    h = xxh3(t.pixels(), static_cast<size_t>(t.largura()) * t.altura() * 4);
    baixando = p.na_tela("Baixando capas");
  };
  ConfigApp c;
  c.raiz = raiz;
  c.fundo_animado = false;
  std::vector<uint32_t> ultimo;
  const auto antes = f.ao_apresentar;
  f.ao_apresentar = [&](falsa::Falsa& p, const Tela& t) {
    antes(p, t);
    ultimo.assign(t.pixels(), t.pixels() + static_cast<size_t>(t.largura()) * t.altura());
  };
  rodar_app(f, c);
  CONFERE(r.falha.empty());
  CONFERE(!baixando);
  if (const char* d = std::getenv("RHEMU_FOTOS")) {   // a foto do último quadro, para olhar
    char nome[128];
    std::snprintf(nome, sizeof nome, "%s/lista-%ux%u-%s.ppm", d, l, a, site ? "com" : "sem");
    if (FILE* q = std::fopen(nome, "wb")) {
      std::fprintf(q, "P6 %u %u 255\n", l, a);
      for (const uint32_t v : ultimo)
        for (int s = 16; s >= 0; s -= 8) std::fputc(static_cast<int>(v >> s & 255), q);
      std::fclose(q);
    }
  }
  return h;
}

// Prompt L (D-590, D-594): o desenho da lista com o item escolhido destacado, no portátil e na TV: a faixa clara de ponta a
// ponta (mais clara que a mesma coluna numa linha de fora dela, nas duas pontas), a borda mais clara que o miolo, o nome dele
// em letra forte e maior, branco, e os outros menores e mais apagados. E, depois de descer um, a faixa no outro jogo.
void destaque(const std::string& raiz, unsigned l, unsigned a) {
  falsa::Falsa f;
  f.tela_l = l, f.tela_a = a;
  falsa::Robo r;
  struct Visto {
    std::vector<uint32_t> px;
    std::vector<Tela::Escrito> escritos;
  };
  Visto v1, v2;
  const auto guardar = [](Visto& v) {
    return [&v](falsa::Falsa& p) { v.escritos = p.escritos; };
  };
  r.esperar(20).ver(guardar(v1)).apertar(TBaixo).esperar(20).ver(guardar(v2)).apertar(TMais);
  f.robo = &r;
  f.limite = 500;
  Visto* agora = nullptr;
  int n = 0;
  f.ao_apresentar = [&](falsa::Falsa&, const Tela& t) {
    n++;
    agora = v1.escritos.empty() ? &v1 : &v2;
    if (agora->escritos.empty()) agora->px.assign(t.pixels(), t.pixels() + static_cast<size_t>(t.largura()) * t.altura());
  };
  ConfigApp c;
  c.raiz = raiz;
  c.fundo_animado = false;   // sem passagem: o quadro guardado é o do fim
  rodar_app(f, c);
  CONFERE(r.falha.empty());
  const float k = static_cast<float>(a) / 360.0f;
  const auto px = [&](const Visto& v, float x, float y) {
    const uint32_t c2 = v.px[static_cast<size_t>(y * k) * l + static_cast<size_t>(x * k)];
    return static_cast<int>(((c2 >> 16) & 255) + ((c2 >> 8) & 255) + (c2 & 255));
  };
  for (const Visto* v : {&v1, &v2}) {
    CONFERE(v->px.size() == static_cast<size_t>(l) * a);
    if (v->px.size() != static_cast<size_t>(l) * a) return;
    // A faixa vai de ponta a ponta: perto da borda da esquerda e da direita, mais clara que logo abaixo dela.
    for (const float x : {22.0f, 340.0f, 615.0f}) {
      CONFERE(px(*v, x, 150) > px(*v, x, 178) + 40);
      CONFERE(px(*v, x, 150) > px(*v, x, 101) + 40);
    }
    // A borda (no alto da faixa) mais clara que o miolo.
    CONFERE(px(*v, 340, 110.4f) > px(*v, 340, 130) + 120);
    // O nome escolhido: forte, branco e maior; os outros menores e apagados.
    const Tela::Escrito* sel = nullptr;
    std::vector<const Tela::Escrito*> outros;
    for (const auto& e : v->escritos) {
      if (e.x < 90 || e.y < 95 || e.y > 260) continue;
      if (e.texto != "Corrida" && e.texto != "Nada Aqui" && e.texto != "Outro Jogo (Europe)" && e.texto != "jogo-b") continue;
      if (e.argb == 0xFFFFFFFFu) sel = &e;
      else outros.push_back(&e);
    }
    CONFERE(sel && sel->tam >= 16.5f && sel->y >= 110 && sel->y + sel->a <= 170);
    CONFERE(!outros.empty());
    for (const auto* o : outros) CONFERE(o->tam <= 12 && ((o->argb >> 16) & 255) < 0xB0 && (o->y < 110 || o->y > 168));
    if (v == &v1) CONFERE(sel && sel->texto == "Corrida");
    if (v == &v2) CONFERE(sel && sel->texto == "Nada Aqui");
  }
  (void)n;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "uso: teste_capas <pasta temporária>\n");
    return 2;
  }
  const std::string raiz = argv[1];
  std::error_code ec;
  fs::remove_all(raiz, ec);
  CONFERE(preparar_pastas(raiz));
  CONFERE(registro().abrir(raiz + "/log.txt"));
  funcoes();
  busca(raiz);
  cenas(raiz + "-cenas");

  // A lista: três jogos do SNES (dois acham capa, um não) e um do NES sem capa na Libretro de mentira.
  const std::string lista = raiz + "-lista";
  fs::remove_all(lista, ec);
  CONFERE(preparar_pastas(lista));
  const std::string rom(4096, '\x5A');
  gravar(lista + "/jogos/snes/jogo-b.sfc", rom);
  gravar(lista + "/jogos/snes/Outro Jogo (Europe).sfc", rom + "22");
  gravar(lista + "/jogos/snes/Nada Aqui.sfc", rom + "4444");
  gravar(lista + "/jogos/nes/Corrida.nes", std::string(4096, '\0'));
  falso::Libretro site;
  char crc[16];
  std::snprintf(crc, sizeof crc, "%08X", cp::crc32(reinterpret_cast<const uint8_t*>(rom.data()), rom.size()));
  servir(site, crc);
  // Prompt L: a cena do "Nada Aqui" (o escolhido depois de descer um) e a tela de título do "Outro Jogo" (o vizinho).
  site.arquivos[cp::url_imagem("snes", "jogo", "Nada Aqui")] = capa_png(256, 224, 0xC08020);
  site.arquivos[cp::url_imagem("snes", "titulo", "Outro Jogo (Europe)")] = capa_png(320, 240, 0x40FF80);
  for (const auto& [l, a] : {std::pair{1280u, 720u}, std::pair{1920u, 1080u}}) {
    fs::remove_all(lista + "/capas", ec);
    destaque(lista, l, a);
  }
  struct Caso { unsigned l, a; bool com; uint64_t esperado; };
  // Os hashes esperados (D-463): gravados na primeira medida; o mesmo no PC (x86-64) e no ARM64 (qemu).
  const Caso casos[] = {{1280, 720, false, 0xdbc58d7f2eea523aull}, {1280, 720, true, 0xf8bb3599cbca731full},
                        {1920, 1080, false, 0x6e19c432e87983efull}, {1920, 1080, true, 0x47e1df358bc03e85ull}};
  uint64_t visto[4] = {};
  for (int i = 0; i < 4; i++) {
    const Caso& k = casos[i];
    fs::remove_all(lista + "/capas", ec);
    visto[i] = tela_da_lista(lista, k.l, k.a, k.com ? &site : nullptr);
    std::printf("lista %ux%u %s capas: %016llx\n", k.l, k.a, k.com ? "com" : "sem", static_cast<unsigned long long>(visto[i]));
    if (k.esperado) CONFERE(visto[i] == k.esperado);
  }
  CONFERE(visto[0] != visto[1] && visto[2] != visto[3]);
  CONFERE(fs::exists(lista + "/capas/snes/baixadas-caixa/jogo-b.sfc.png"));
  CONFERE(fs::exists(lista + "/capas/snes/cenas/prontas-1920x1080/Nada Aqui.sfc.png"));
  CONFERE(fs::exists(lista + "/capas/snes/cenas/baixadas-titulo/Outro Jogo (Europe).sfc.png"));
  CONFERE(site.problemas.empty());
  std::printf(falhas ? "%d falha(s)\n" : "tudo certo\n", falhas);
  return falhas ? 1 : 0;
}
