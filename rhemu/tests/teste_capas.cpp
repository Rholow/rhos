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

// A tela da lista com e sem capas, no portátil e na TV: o hash do último quadro (o mesmo no PC e no ARM64).
uint64_t tela_da_lista(const std::string& raiz, unsigned l, unsigned a, falso::Libretro* site) {
  falsa::Falsa f;
  f.tela_l = l, f.tela_a = a;
  falsa::Robo r;
  r.esperar(150).apertar(TBaixo).esperar(60).apertar(TMais);
  f.robo = &r;
  f.limite = 2000;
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
  struct Caso { unsigned l, a; bool com; uint64_t esperado; };
  // Os hashes esperados (D-463): gravados na primeira medida; o mesmo no PC (x86-64) e no ARM64 (qemu).
  const Caso casos[] = {{1280, 720, false, 0xdbc58d7f2eea523aull}, {1280, 720, true, 0xdb58c85c52e66d9eull},
                        {1920, 1080, false, 0x6e19c432e87983efull}, {1920, 1080, true, 0xe72a40ae3d85f91dull}};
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
  CONFERE(site.problemas.empty());
  std::printf(falhas ? "%d falha(s)\n" : "tudo certo\n", falhas);
  return falhas ? 1 : 0;
}
