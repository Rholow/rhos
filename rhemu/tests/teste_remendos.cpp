// Prompt 4 (D-508 a D-510): os patches de fã na memória, com patches feitos aqui (remendos_teste.hpp).
//   1. IPS, BPS, UPS, xdelta e PPF dão o jogo esperado (conferido pelo CRC); o BPS e o UPS de outra versão são recusados e a
//      ROM fica como estava; a ROM de SNES com os 512 bytes da copiadora aceita o BPS da ROM sem eles.
//   2. Nos discos, xdelta e PPF por cima de uma fonte lida aos pedaços (leituras soltas batem com o patch aplicado inteiro).
//   3. ler_rom e a imagem do disco pelo registro: só o jogo preparado recebe os patches, na ordem; o que não bate avisa e
//      o jogo abre sem ele; o arquivo do jogo não muda.
//   4. Se o xdelta3 está instalado (na sessão da nuvem, não no Actions): patches dele, sem e com compressão secundária.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "../src/core/leitor/imagem.hpp"
#include "remendos_teste.hpp"
#include "rhemu/remendos.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
namespace rt = remendo_teste;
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
std::vector<uint8_t> jogo(size_t n, uint32_t semente) {
  std::vector<uint8_t> v(n);
  uint32_t x = semente;
  for (auto& b : v) x = x * 1103515245u + 12345u, b = static_cast<uint8_t>(x >> 16);
  return v;
}
// Uma "tradução": textos trocados, um bloco movido, uma tabela de zeros e 3 KB a mais no fim.
std::vector<uint8_t> traduzir(const std::vector<uint8_t>& a) {
  std::vector<uint8_t> b = a;
  const char* t = "TRADUZIDO PELO FA CLUBE";
  for (size_t o = 0x100; o + 40 < b.size(); o += 0x1733) std::memcpy(&b[o], t, std::strlen(t));
  std::copy(a.begin() + 0x2000, a.begin() + 0x2400, b.begin() + 0x5000);
  std::fill(b.begin() + 0x6000, b.begin() + 0x6300, 0);
  for (int k = 0; k < 3072; k++) b.push_back(static_cast<uint8_t>(k * 13));
  return b;
}
class DeVetor final : public remendos::Leitura {
 public:
  explicit DeVetor(std::vector<uint8_t> v) : v_(std::move(v)) {}
  uint64_t tamanho() const override { return v_.size(); }
  size_t ler(uint64_t pos, uint8_t* d, size_t n) const override {
    if (pos >= v_.size()) return 0;
    n = std::min<size_t>(n, v_.size() - pos);
    std::memcpy(d, v_.data() + pos, n);
    return n;
  }

 private:
  std::vector<uint8_t> v_;
};
std::vector<uint8_t> tudo(const remendos::Leitura& l, size_t passo) {
  std::vector<uint8_t> v(l.tamanho());
  for (size_t o = 0; o < v.size(); o += passo) l.ler(o, v.data() + o, std::min(passo, v.size() - o));
  return v;
}
void gravar(const std::string& a, const std::vector<uint8_t>& d) {
  std::string e;
  criar_pastas(fs::path(a).parent_path().string());
  CONFERE(gravar_atomico(a, d, e));
}
std::vector<uint8_t> ler(const std::string& a) {
  std::vector<uint8_t> d;
  std::string e;
  ler_arquivo(a, d, e);
  return d;
}
}  // namespace

int main(int argc, char** argv) {
  const std::string raiz = argc > 1 ? argv[1] : "teste-remendos";
  std::error_code ec;
  fs::remove_all(raiz, ec);
  const std::vector<uint8_t> a = jogo(0x10000 + 0x9320, 7), b = traduzir(a);
  const uint32_t crc_b = rt::crc32(b);

  // 1. Os cinco formatos.
  {
    const std::vector<std::vector<uint8_t>> ps = {rt::ips(a, b), rt::bps(a, b), rt::ups(a, b), rt::xdelta(a, b), rt::ppf3(a, b)};
    const remendos::Formato fs_[] = {remendos::Formato::Ips, remendos::Formato::Bps, remendos::Formato::Ups, remendos::Formato::Xdelta, remendos::Formato::Ppf};
    for (size_t k = 0; k < ps.size(); k++) {
      std::vector<uint8_t> d = a;
      std::string e;
      CONFERE(remendos::formato(ps[k]) == fs_[k]);
      const bool ok = remendos::aplicar(d, ps[k], e);
      if (!ok) std::fprintf(stderr, "%s: %s\n", remendos::nome(fs_[k]), e.c_str());
      CONFERE(ok && rt::crc32(d) == crc_b);
    }
    // Menor que a origem (o IPS com o tamanho final, o BPS e o UPS).
    const std::vector<uint8_t> c(a.begin(), a.begin() + 30000);
    for (const auto& p : {rt::ips(a, c), rt::bps(a, c), rt::ups(a, c), rt::xdelta(a, c)}) {
      std::vector<uint8_t> d = a;
      std::string e;
      CONFERE(remendos::aplicar(d, p, e) && d == c);
    }
    // De outra versão: recusado, a ROM igual.
    const std::vector<uint8_t> outra = jogo(a.size(), 8);
    for (const auto& p : {rt::bps(outra, b), rt::ups(outra, b)}) {
      std::vector<uint8_t> d = a;
      std::string e;
      CONFERE(!remendos::aplicar(d, p, e) && d == a && e.find("outra versão") != std::string::npos);
    }
    {   // xdelta de outra versão: a soma da janela não bate
      std::vector<uint8_t> d = outra;
      std::string e;
      CONFERE(!remendos::aplicar(d, rt::xdelta(a, b), e) && d == outra && e.find("outra versão") != std::string::npos);
    }
    {   // PPF com o bloco de conferência de outra versão
      std::vector<uint8_t> d = outra;
      std::string e;
      CONFERE(!remendos::aplicar(d, rt::ppf3(a, b), e) && d == outra);
    }
    {   // cortado ou lixo: recusado
      std::vector<uint8_t> p = rt::bps(a, b), d = a;
      p.resize(p.size() / 2);
      std::string e;
      CONFERE(!remendos::aplicar(d, p, e) && d == a);
      CONFERE(!remendos::aplicar(d, std::vector<uint8_t>(100, 0x55), e) && d == a);
    }
    {   // SNES com cabeçalho de copiadora: o BPS da ROM sem cabeçalho entra (e o resultado sai sem ele)
      const std::vector<uint8_t> sem = jogo(0x8000, 9);
      std::vector<uint8_t> com(512, 0);
      com.insert(com.end(), sem.begin(), sem.end());
      std::vector<uint8_t> alvo = sem;
      alvo[0x7FC0] = 'R';
      std::string e;
      CONFERE(remendos::aplicar(com, rt::bps(sem, alvo), e) && com == alvo);
    }
  }

  // 2. Por cima de uma fonte aos pedaços (os discos), e um patch sobre o outro.
  {
    auto fonte = std::make_shared<DeVetor>(a);
    std::string e;
    for (const auto& p : {rt::xdelta(a, b), rt::ppf3(a, b)}) {
      auto l = remendos::remendar(fonte, p, e);
      CONFERE(l && l->tamanho() == b.size());
      if (l) CONFERE(tudo(*l, 2352) == b && tudo(*l, 7) == b && tudo(*l, 1 << 20) == b);
    }
    const std::vector<uint8_t> c = traduzir(b);
    auto l1 = remendos::remendar(fonte, rt::xdelta(a, b), e);
    auto l2 = l1 ? remendos::remendar(l1, rt::ppf3(b, c), e) : nullptr;
    CONFERE(l2 && tudo(*l2, 4096) == c);
    CONFERE(!remendos::remendar(fonte, rt::ips(a, b), e) && e.find("xdelta e PPF") != std::string::npos);
    CONFERE(!remendos::remendar(std::make_shared<DeVetor>(jogo(a.size(), 8)), rt::xdelta(a, b), e));
  }

  // 3. Pelo registro: ler_rom (cartuchos) e a imagem (discos).
  {
    const std::string rom = raiz + "/jogos/gba/Jogo.gba", pasta = raiz + "/patches/gba/Jogo/";
    gravar(rom, a);
    const std::vector<uint8_t> c = traduzir(b);
    gravar(pasta + "1-traducao.ips", rt::ips(a, b));
    gravar(pasta + "2-outro.bps", rt::bps(jogo(a.size(), 8), b));   // de outra versão: não entra
    gravar(pasta + "3-correcao.bps", rt::bps(b, c));
    std::vector<uint8_t> visto;
    remendos::preparar(rom, {pasta + "1-traducao.ips", pasta + "2-outro.bps", pasta + "3-correcao.bps"});
    remendos::ao_ler_rom([&visto](const std::vector<uint8_t>& d) { visto = d; });
    std::vector<uint8_t> d;
    std::string e;
    CONFERE(remendos::ler_rom(raiz + "/jogos/gba/Outro.gba", d, e) == false);   // não existe: erro de sempre
    CONFERE(remendos::ler_rom(rom, d, e) && d == c && visto == c);
    const auto ok = remendos::aplicados();
    const auto av = remendos::avisos();
    CONFERE(ok.size() == 2 && ok[0] == "1-traducao.ips" && ok[1] == "3-correcao.bps");
    CONFERE(av.size() == 1 && av[0].find("2-outro.bps") == 0 && av[0].find("outra versão") != std::string::npos);
    CONFERE(ler(rom) == a);   // o arquivo não muda
    remendos::esquecer();
    CONFERE(remendos::ler_rom(rom, d, e) && d == a);   // depois de esquecer, sem patch

    // Disco: o .cue prepara; a imagem da mesma pasta recebe o xdelta; outra imagem não.
    const std::string bin = raiz + "/jogos/ps1/Disco/Disco.bin", cue = raiz + "/jogos/ps1/Disco/Disco.cue";
    gravar(bin, a);
    gravar(cue, std::vector<uint8_t>{'F', 'I', 'L', 'E'});
    gravar(raiz + "/jogos/ps1/Outro.bin", a);
    gravar(raiz + "/patches/ps1/Disco/t.xdelta", rt::xdelta(a, b));
    gravar(raiz + "/patches/ps1/Disco/u.ppf", rt::ppf3(b, c));
    remendos::preparar(cue, {raiz + "/patches/ps1/Disco/t.xdelta", raiz + "/patches/ps1/Disco/u.ppf"});
    auto im = leitor::Imagem::abrir(bin, e);
    CONFERE(im && im->tam == c.size());
    if (im) {
      std::vector<uint8_t> v(c.size());
      for (size_t o = 0; o < v.size(); o += 2352) im->ler(o, v.data() + o, std::min<size_t>(2352, v.size() - o));
      CONFERE(v == c);
    }
    CONFERE(remendos::aplicados().size() == 2);
    auto de_novo = leitor::Imagem::abrir(bin, e);   // o mesmo arquivo aberto de novo (o hash das conquistas): com patch
    CONFERE(de_novo && de_novo->tam == c.size());
    auto outra = leitor::Imagem::abrir(raiz + "/jogos/ps1/Outro.bin", e);
    CONFERE(outra && outra->tam == a.size());
    im.reset(), de_novo.reset();
    remendos::esquecer();
    CONFERE(ler(bin) == a);
  }

  // 4. O xdelta3 de verdade, quando existe nesta máquina.
  if (std::system("xdelta3 -V >/dev/null 2>&1") == 0) {
    const std::string x = raiz + "/xd/";
    const std::vector<uint8_t> c = traduzir(b);
    gravar(x + "a", a), gravar(x + "c", c);
    int n = 0;
    for (const char* op : {"-S none -9", "-S none -1", "-S none -0", "-S none -n", "-S none -B 524288 -W 16384"}) {
      const std::string cmd = std::string("xdelta3 -f -e ") + op + " -s " + x + "a " + x + "c " + x + "p.xd";
      if (std::system(cmd.c_str())) continue;
      std::vector<uint8_t> d = a;
      std::string e;
      const bool ok = remendos::aplicar(d, ler(x + "p.xd"), e);
      if (!ok) std::fprintf(stderr, "xdelta3 %s: %s\n", op, e.c_str());
      CONFERE(ok && d == c);
      auto l = remendos::remendar(std::make_shared<DeVetor>(a), ler(x + "p.xd"), e);
      CONFERE(l && tudo(*l, 2352) == c);
      n++;
    }
    if (std::system((std::string("xdelta3 -f -e -s ") + x + "a " + x + "c " + x + "p.xd").c_str()) == 0) {
      std::vector<uint8_t> d = a;
      std::string e;
      const bool ok = remendos::aplicar(d, ler(x + "p.xd"), e);   // o padrão dele pode ter compressão secundária
      CONFERE(ok ? d == c : (d == a && e.find("-S none") != std::string::npos));
    }
    std::printf("xdelta3: %d patch(es) de verdade conferidos\n", n);
  }

  if (falhas) {
    std::fprintf(stderr, "%d falha(s)\n", falhas);
    return 1;
  }
  std::printf("remendos ok\n");
  return 0;
}
