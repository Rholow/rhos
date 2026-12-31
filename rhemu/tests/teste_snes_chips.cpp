// D-393: os chips especiais dos cartuchos de SNES, sem nenhum jogo. O SuperFX fica com os programas do PeterLemon/SNES
// (snes-programas); aqui, cartuchos montados pelo teste:
//   * SA-1: programa de verdade nas duas CPUs (contas, bits de tamanho variável, DMA, IRQ nos dois sentidos), com o
//     interpretador e com o tradutor, e o estado salvo no meio;
//   * S-DD1 e SPC7110: descompressão de dados sorteados; o hash é o da mesma conta feita com o código original do ares;
//   * OBC1, S-RTC, o relógio da Epson, DSP-1, DSP-2, DSP-4 e ST-0010: comandos com resposta conhecida;
//   * SA-1 e SuperFX trabalhando sem parar (D-420), para o tools/medir-desempenho.sh e o modo de comparação;
//   * um cartucho que pede um chip que não temos abre assim mesmo, com aviso.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "core/snes/chips.hpp"
#include "rhemu/core.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
using namespace rhemu::snes_chips;

static int falhas = 0;
#define CONFERE(c)                                                         \
  do {                                                                     \
    if (!(c)) {                                                            \
      std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c);  \
      falhas++;                                                            \
    }                                                                      \
  } while (0)

// Cartucho com cabeçalho certo; `prog` vai para $00:8000.
static std::vector<uint8_t> cartucho(size_t tam, bool hirom, uint8_t mapa, uint8_t tipo, uint8_t ram, uint8_t sub,
                                     const std::vector<uint8_t>& prog, const char* titulo = "RHEMU TESTE CHIP",
                                     bool sortear = false) {
  std::vector<uint8_t> r(tam, 0xFF);
  if (sortear) {
    uint32_t x = 0x12345678;
    for (uint8_t& b : r) {
      x ^= x << 13, x ^= x >> 17, x ^= x << 5;
      b = (uint8_t)(x >> 11);
    }
  }
  const size_t base = hirom ? 0x8000 : 0, c = hirom ? 0xFFC0 : 0x7FC0;
  std::copy(prog.begin(), prog.end(), r.begin() + (long)base);
  std::memset(&r[c - 0x10], 0, 0x50);
  std::memset(&r[c], ' ', 21);
  std::memcpy(&r[c], titulo, std::strlen(titulo));
  r[c - 1] = sub;
  r[c + 0x15] = mapa, r[c + 0x16] = tipo, r[c + 0x18] = ram, r[c + 0x19] = 1;
  for (r[c + 0x17] = 0; (0x400u << r[c + 0x17]) < tam;) r[c + 0x17]++;
  r[c + 0x3D] = 0x80;  // reset em $8000
  unsigned soma = 0x1FE;
  for (size_t i = 0; i < tam; i++)
    if (i < c + 0x1C || i > c + 0x1F) soma += r[i];
  r[c + 0x1E] = (uint8_t)soma, r[c + 0x1F] = (uint8_t)(soma >> 8);
  r[c + 0x1C] = (uint8_t)~soma, r[c + 0x1D] = (uint8_t)(~soma >> 8);
  return r;
}

struct Bancada {  // o LakeSnes com o chip, sem CPU
  Snes* s = snes_init();
  std::unique_ptr<Chip> c;
  std::string falta;
  explicit Bancada(const std::vector<uint8_t>& rom) {
    CONFERE(snes_loadRom(s, rom.data(), (int)rom.size()));
    c = criar(s, (uint32_t)rom.size(), falta);
    if (c) c->ligar();
  }
  ~Bancada() { snes_free(s); }
  bool e(const char* nome) const { return c && std::string(c->nome()) == nome; }
  uint8_t ler(uint32_t a) { return (uint8_t)c->ler(a); }
  uint16_t ler16(uint32_t a) { const uint8_t b = ler(a); return (uint16_t)(b | ler(a) << 8); }
  void esc(uint32_t a, unsigned v) { c->esc(a, (uint8_t)v); }
  void esc16(uint32_t a, unsigned v) { esc(a, v), esc(a, v >> 8); }
  // Guarda o estado do chip, faz `f` e volta.
  void com_estado(const std::function<void()>& f) {
    StateHandler* g = sh_init(true, nullptr, 0);
    c->estado(g);
    std::vector<uint8_t> d(g->data, g->data + g->offset);
    sh_free(g);
    f();
    StateHandler* l = sh_init(false, d.data(), (int)d.size());
    c->estado(l);
    sh_free(l);
  }
};

static void sdd1() {
  Bancada b(cartucho(0x100000, false, 0x32, 0x43, 0, 0, {}, "RHEMU TESTE SDD1", true));
  CONFERE(b.e("S-DD1"));
  if (!b.c) return;
  std::vector<uint8_t> tudo;
  for (unsigned m = 0; m < 16; m++) {
    // um começo com cada combinação de planos e contexto
    uint32_t a = 0x10000 + m * 0x5000;
    while (b.s->cart->rom[a] >> 4 != m) a++;
    const uint32_t end = 0xC00000 | a;
    b.esc(0x4800, 4), b.esc(0x4801, 4);
    for (unsigned i = 0; i < 3; i++) b.c->reg_dma(0x4322 + i, (uint8_t)(end >> (i * 8)));
    b.c->reg_dma(0x4325, 0x00), b.c->reg_dma(0x4326, 0x08);
    for (unsigned i = 0; i < 0x300; i++) tudo.push_back(b.ler(end));
    uint8_t antes[8], depois[8];
    b.com_estado([&] { for (uint8_t& v : antes) v = b.ler(end); });
    for (uint8_t& v : depois) v = b.ler(end);
    CONFERE(!std::memcmp(antes, depois, 8));
    tudo.insert(tudo.end(), depois, depois + 8);
    for (unsigned i = 0x308; i < 0x800; i++) tudo.push_back(b.ler(end));
    CONFERE(b.ler(0x4801) == 0);                     // acabou: volta a ler a ROM
    CONFERE(b.ler(end) == b.s->cart->rom[a]);
  }
  const std::string h = hex64(xxh3(tudo.data(), tudo.size()));
  std::printf("S-DD1: %s\n", h.c_str());
  CONFERE(h == "1918a5462e99357c");
  b.c->mapa_mudou = false;
  b.esc(0x4804, 3);
  const uint8_t* p = nullptr;
  CONFERE(b.c->mapa_mudou && b.c->pagina(0xC01000, p) && p == b.s->cart->rom + (0x301000 & (b.s->cart->romSize - 1)));
}

static void spc7110() {
  auto rom = cartucho(0x300000, true, 0x3A, 0xF9, 3, 0, {}, "RHEMU TESTE 7110", true);
  // a tabela dos blocos no começo da ROM de dados
  for (unsigned i = 0; i < 12; i++) {
    const uint32_t a = 0x2000 + i * 0x4321;
    const uint8_t t[4] = {(uint8_t)(i % 3), (uint8_t)(a >> 16), (uint8_t)(a >> 8), (uint8_t)a};
    std::memcpy(&rom[0x100000 + i * 4], t, 4);
  }
  Bancada b(rom);
  CONFERE(b.e("SPC7110 com relógio"));
  if (!b.c) return;
  b.esc(0x4834, 1);  // 2 MB de dados
  std::vector<uint8_t> tudo;
  for (unsigned i = 0; i < 12; i++) {
    for (unsigned r = 1; r < 4; r++) b.esc(0x4800 + r, 0);
    b.esc(0x4804, i);
    b.esc(0x4805, i * 5), b.esc(0x4807, 3), b.esc(0x480B, i / 3);
    b.esc(0x4809, 0x00), b.esc(0x480A, 0x08);
    b.esc(0x4806, 0);
    CONFERE(b.ler(0x480C) & 0x80);
    for (unsigned n = 0; n < 0x3FF; n++) tudo.push_back(b.ler(0x4800));
    uint8_t v = 0;
    b.com_estado([&] { v = b.ler(0x500000); });
    tudo.push_back(b.ler(0x4800));
    CONFERE(v == tudo.back());
    CONFERE(b.ler(0x4809) == 0 && b.ler(0x480A) == 4);
  }
  const std::string h = hex64(xxh3(tudo.data(), tudo.size()));
  std::printf("SPC7110: %s\n", h.c_str());
  CONFERE(h == "27f427edafab46f0");
  // porta de dados: passo de 1 e passo de 3 com o ajuste
  const uint8_t* d = rom.data() + 0x100000;
  b.esc(0x4818, 0), b.esc(0x4811, 0x34), b.esc(0x4812, 0x12), b.esc(0x4813, 1);
  CONFERE(b.ler(0x4810) == d[0x11234] && b.ler(0x4810) == d[0x11235]);
  b.esc(0x4814, 0x10), b.esc(0x4815, 0), b.esc(0x4816, 3), b.esc(0x4817, 0), b.esc(0x4818, 3);
  CONFERE(b.ler(0x4810) == d[0x11246] && b.ler(0x4810) == d[0x11249]);
  // contas
  b.esc(0x482E, 1);
  b.esc(0x4820, 0xFE), b.esc(0x4821, 0xFF), b.esc(0x4824, 0x23), b.esc(0x4825, 0x01);  // -2 x 291
  CONFERE(b.ler(0x4828) == 0xBA && b.ler(0x4829) == 0xFD && b.ler(0x482B) == 0xFF);
  b.esc(0x482E, 0);
  b.esc(0x4820, 0x40), b.esc(0x4821, 0x42), b.esc(0x4822, 0x0F), b.esc(0x4823, 0), b.esc(0x4826, 7), b.esc(0x4827, 0);
  CONFERE((b.ler(0x4828) | b.ler(0x4829) << 8 | b.ler(0x482A) << 16) == 142857 && b.ler(0x482C) == 1);  // 1000000 / 7
  // bancos e RAM
  const uint8_t* p = nullptr;
  CONFERE(b.c->pagina(0xC01000, p) && p == b.s->cart->rom + 0x1000);
  b.c->mapa_mudou = false;
  b.esc(0x4831, 1);
  CONFERE(b.c->mapa_mudou && b.c->pagina(0xD01000, p) && p == b.s->cart->rom + 0x201000);
  b.esc(0x6000, 0x55);
  CONFERE(b.ler(0x6000) == 0);
  b.esc(0x4830, 0x80), b.esc(0x6000, 0x55);
  CONFERE(b.ler(0x6000) == 0x55);
  // relógio da Epson: escreve 23:59:58, espera 3 segundos e lê 00:00:01
  uint64_t t = 1000;
  const auto rtc_esc = [&](uint32_t a, unsigned v) { b.s->cycles = t += 200, b.esc(a, v); };
  const auto rtc_ler = [&] { b.s->cycles = t += 200; return b.ler(0x4841) & 15; };
  rtc_esc(0x4840, 1), rtc_esc(0x4841, 3), rtc_esc(0x4841, 0);
  for (unsigned v : {8, 5, 9, 5, 3, 2}) rtc_esc(0x4841, v);
  rtc_esc(0x4840, 0);
  t += 3ull * 21477272;
  rtc_esc(0x4840, 1), rtc_esc(0x4841, 12), rtc_esc(0x4841, 0);
  unsigned lido[6];
  for (unsigned& v : lido) v = rtc_ler() & 7;
  CONFERE(lido[0] == 1 && !lido[1] && !lido[2] && !lido[3] && !lido[4] && !lido[5]);
}

static void outros() {
  {
    Bancada b(cartucho(0x100000, false, 0x30, 0x25, 3, 0, {}));
    CONFERE(b.e("OBC1"));
    b.esc(0x7FF5, 0), b.esc(0x7FF6, 5);  // tabela em $1C00, sprite 5
    for (unsigned i = 0; i < 4; i++) b.esc(0x7FF0 + i, 0x10 + i);
    b.esc(0x7FF4, 2);
    CONFERE(b.ler(0x7C14) == 0x10 && b.ler(0x7C17) == 0x13 && b.ler(0x7FF2) == 0x12);
    CONFERE((b.ler(0x7E01) >> 2 & 3) == 2);
  }
  {
    Bancada b(cartucho(0x100000, true, 0x35, 0x55, 5, 0, {}));
    CONFERE(b.e("S-RTC"));
    b.esc(0x2801, 0xE), b.esc(0x2801, 0);
    for (unsigned v : {8, 5, 9, 5, 3, 2, 8, 2, 2, 4, 2, 10}) b.esc(0x2801, v);  // 28/2/2024, 23:59:58
    b.c->andar(3ull * 21477272);
    b.esc(0x2801, 0xD);
    CONFERE(b.ler(0x2800) == 15);
    unsigned l[13];
    for (unsigned& v : l) v = b.ler(0x2800);
    const unsigned certo[13] = {1, 0, 0, 0, 0, 0, 9, 2, 2, 4, 2, 10, 4};  // 29/2/2024, quinta
    CONFERE(!std::memcmp(l, certo, sizeof l));
    CONFERE(b.ler(0x2800) == 15);
  }
  {
    Bancada b(cartucho(0x80000, false, 0x20, 0x03, 0, 0, {}));
    CONFERE(b.e("DSP-1"));
    const uint32_t dr = 0x308000, sr = 0x30C000;
    CONFERE(b.ler(sr) == 0 && (b.ler(sr) & 0x80));  // a porta de estado dá um byte de cada vez
    b.esc(dr, 0x00), b.esc16(dr, 0x4000), b.esc16(dr, 0x2000);  // 0,5 x 0,25
    CONFERE(b.ler16(dr) == 0x1000);
    b.esc(dr, 0x04), b.esc16(dr, 0x4000), b.esc16(dr, 0x4000);  // seno e cosseno de 90 graus, raio 0,5
    const uint16_t seno = b.ler16(dr), cosseno = b.ler16(dr);
    CONFERE(seno >= 0x3FFE && seno <= 0x4000 && (int16_t)cosseno >= -2 && (int16_t)cosseno <= 2);
  }
  {
    Bancada b(cartucho(0x100000, true, 0x21, 0x05, 1, 0, {}));
    CONFERE(b.e("DSP-1"));
    b.esc(0x006000, 0x00), b.esc16(0x006000, 0x4000), b.esc16(0x006000, 0x4000);
    CONFERE(b.ler16(0x006000) == 0x2000);
    CONFERE(b.c->ler(0x206000) == -1);  // ali é a RAM do cartucho
  }
  {
    Bancada b(cartucho(0x100000, false, 0x20, 0x05, 1, 0, {}, "DUNGEON MASTER"));
    CONFERE(b.e("DSP-2"));
    b.esc(0x208000, 0x09), b.esc16(0x208000, 1000), b.esc16(0x208000, 3000);
    const uint32_t lo = b.ler16(0x208000), v = lo | (uint32_t)b.ler16(0x208000) << 16;
    CONFERE(v == 3000000);
  }
  {
    Bancada b(cartucho(0x100000, false, 0x20, 0x03, 0, 0, {}, "TOP GEAR 3000"));
    CONFERE(b.e("DSP-4"));
    b.esc16(0x308000, 0x0000), b.esc16(0x308000, 1000), b.esc16(0x308000, 3000);
    const uint32_t lo = b.ler16(0x308000), v = lo | (uint32_t)b.ler16(0x308000) << 16;
    CONFERE(v == 3000000);
  }
  {
    Bancada b(cartucho(0x100000, false, 0x30, 0xF6, 0, 1, {}, "EXHAUST HEAT2"));
    CONFERE(b.e("ST-0010"));
    b.esc(0x680000, 0xE8), b.esc(0x680001, 0x03), b.esc(0x680002, 0xB8), b.esc(0x680003, 0x0B);
    b.esc(0x680020, 0x06), b.esc(0x680021, 0x80);
    const uint32_t v = b.ler(0x680010) | b.ler(0x680011) << 8 | b.ler(0x680012) << 16 | b.ler(0x680013) << 24;
    CONFERE(v == 6000000);  // 1000 x 3000 x 2
    CONFERE(!(b.ler(0x680021) & 0x80));
  }
  for (const auto& [t, tipo, sub, nome] : {std::tuple{"2DAN MORITA SHOUGI", 0xF6, 1, "ST-0011"},
                                          std::tuple{"HAYAZASHI NIDAN 2", 0xF5, 2, "ST-0018"},
                                          std::tuple{"SD\xB6\xDE\xDD\xC0\xDE\xD1GX", 0x05, 0, "DSP-3"}}) {
    Bancada b(cartucho(0x100000, false, 0x20, (uint8_t)tipo, 1, (uint8_t)sub, {}, t));
    CONFERE(!b.c && b.falta == nome);
  }
}

// ---- SA-1
struct Prog {
  std::vector<uint8_t> b;
  void o(std::initializer_list<int> v) { for (int x : v) b.push_back((uint8_t)x); }
  void a8(uint16_t end, int v) { o({0xA9, v, 0x8D, end & 0xFF, end >> 8}); }                          // LDA #v ; STA end
  void x16(uint16_t end, int v) { o({0xA2, v & 0xFF, v >> 8 & 0xFF, 0x8E, end & 0xFF, end >> 8}); }    // LDX #v ; STX end
  void copia(uint16_t de, uint16_t para) { o({0xAE, de & 0xFF, de >> 8, 0x8E, para & 0xFF, para >> 8}); }
  void nops(int n) { while (n--) o({0xEA}); }
};

static std::vector<uint8_t> cartucho_sa1() {
  constexpr uint16_t kSa1 = 0x8800, kIrqSnes = 0x8400, kIrqSa1 = 0x8C00, kDados = 0x9000;
  Prog s;
  s.o({0x78, 0x18, 0xFB, 0xC2, 0x10, 0xE2, 0x20, 0xA2, 0xFF, 0x1F, 0x9A, 0x64, 0x10, 0x64, 0x11});
  s.a8(0x2226, 0x80), s.a8(0x2229, 0xFF), s.a8(0x2201, 0x80);
  s.x16(0x2203, kSa1), s.x16(0x2207, kIrqSa1);
  s.a8(0x2200, 0x00);
  s.o({0x58, 0xA5, 0x10, 0xF0, 0xFC});  // CLI ; espera a IRQ do SA-1
  s.a8(0x2200, 0x85);                   // IRQ para o SA-1, recado 5
  const int laco = (int)s.b.size();
  s.o({0xA5, 0x11, 0x8F, 0x22, 0x30, 0x00});                    // o recado do SA-1 em $3022
  s.o({0xA2, 0x3F, 0x00, 0xBD, 0x00, 0x30, 0x9F, 0x00, 0x00, 0x40, 0xCA, 0x10, 0xF6});  // I-RAM para a BW-RAM
  s.o({0xE6, 0x12, 0x9C, 0x21, 0x21, 0xAF, 0x30, 0x30, 0x00, 0x8D, 0x22, 0x21, 0x8D, 0x22, 0x21, 0xA9, 0x0F, 0x8D, 0x00, 0x21});
  s.o({0x80, laco - (int)s.b.size() - 2});
  s.b.resize(kIrqSnes - 0x8000, 0xEA);
  s.o({0xC2, 0x20, 0x48, 0xE2, 0x20, 0xAF, 0x00, 0x23, 0x00, 0x85, 0x11, 0xA9, 0x80, 0x8F, 0x02, 0x22, 0x00, 0xE6, 0x10,
       0xC2, 0x20, 0x68, 0x40});
  s.b.resize(kSa1 - 0x8000, 0xEA);
  s.o({0x78, 0x18, 0xFB, 0xC2, 0x10, 0xE2, 0x20, 0xA2, 0xFF, 0x07, 0x9A});
  s.a8(0x2227, 0x80), s.a8(0x222A, 0xFF);
  s.a8(0x2250, 0), s.x16(0x2251, -2), s.x16(0x2253, 0x123), s.nops(6);  // vezes
  s.copia(0x2306, 0x3000), s.copia(0x2308, 0x3002);
  s.a8(0x2250, 1), s.x16(0x2251, -32477), s.x16(0x2253, 17), s.nops(6);  // dividir: o resto é sempre positivo
  s.copia(0x2306, 0x3004), s.copia(0x2308, 0x3006);
  s.a8(0x2250, 2);  // soma de produtos, 40 bits
  for (int i = 0; i < 3; i++) s.x16(0x2251, 0x7FFF), s.x16(0x2253, 0x7FFF), s.nops(6);
  s.copia(0x2306, 0x3008), s.copia(0x2308, 0x300A);
  s.a8(0x2258, 0x84);  // bits de tamanho variável: 4 por leitura, andando sozinho
  s.x16(0x2259, kDados), s.a8(0x225B, 0);
  for (int i = 0; i < 4; i++) s.copia(0x230C, (uint16_t)(0x3010 + i * 2));
  s.a8(0x2230, 0x84);  // DMA da ROM para a BW-RAM, 64 bytes em $40:0100
  s.x16(0x2232, kDados), s.a8(0x2234, 0), s.x16(0x2238, 64), s.x16(0x2235, 0x100), s.a8(0x2237, 0);
  s.nops(80);
  s.a8(0x220A, 0x80);
  s.o({0x58});
  s.a8(0x2209, 0x87);  // IRQ para o SNES, recado 7
  s.o({0xEE, 0x30, 0x30, 0xD0, 0xFB, 0xEE, 0x31, 0x30, 0x80, 0xF6});  // conta para sempre em $3030
  s.b.resize(kIrqSa1 - 0x8000, 0xEA);
  s.o({0x48, 0xAD, 0x01, 0x23, 0x8D, 0x20, 0x30});
  s.a8(0x220B, 0x80);
  s.o({0xEE, 0x21, 0x30, 0x68, 0x40});
  s.b.resize(kDados - 0x8000, 0xEA);
  for (int i = 0; i < 64; i++) s.o({i * 37 + 0x21});
  auto r = cartucho(0x80000, false, 0x23, 0x35, 5, 0, s.b);
  r[0x7FEE] = kIrqSnes & 0xFF, r[0x7FEF] = kIrqSnes >> 8;
  return r;
}

// D-420: o SA-1 sem descanso: ROM, I-RAM, BW-RAM, multiplicação, pilha e chamadas; o console só mostra a conta no fundo.
static std::vector<uint8_t> carga_sa1() {
  constexpr uint16_t kSa1 = 0x8800, kSub = 0x8900, kDados = 0x9000;
  Prog s;
  s.o({0x78, 0x18, 0xFB, 0xC2, 0x10, 0xE2, 0x20, 0xA2, 0xFF, 0x1F, 0x9A});
  s.a8(0x2226, 0x80), s.a8(0x2229, 0xFF), s.x16(0x2203, kSa1), s.a8(0x2200, 0x00), s.a8(0x2100, 0x0F);
  const int laco = (int)s.b.size();
  s.nops(200);
  s.o({0x9C, 0x21, 0x21, 0xAD, 0x30, 0x30, 0x8D, 0x22, 0x21, 0x8D, 0x22, 0x21});  // a conta do SA-1 na cor do fundo
  s.o({0x4C, laco & 0xFF, 0x80 + (laco >> 8)});
  s.b.resize(kSa1 - 0x8000, 0xEA);
  s.o({0x78, 0x18, 0xFB, 0xC2, 0x10, 0xE2, 0x20, 0xA2, 0xFF, 0x07, 0x9A});
  s.a8(0x2227, 0x80), s.a8(0x222A, 0xFF), s.a8(0x2250, 0), s.o({0xC2, 0x30});
  const int fora = (int)s.b.size();
  s.o({0xA2, 0xFE, 0x01});
  const int dentro = (int)s.b.size();
  s.o({0xBD, 0x00, 0x90, 0x18, 0x6D, 0x30, 0x30, 0x8D, 0x51, 0x22, 0xBD, 0x01, 0x90, 0x8D, 0x53, 0x22, 0xEA, 0xEA});
  s.o({0xAD, 0x06, 0x23, 0x4D, 0x40, 0x30, 0x8D, 0x40, 0x30, 0x9D, 0x00, 0x60});
  s.o({0x20, kSub & 0xFF, kSub >> 8, 0xCA, 0xCA});
  s.o({0x10, dentro - (int)s.b.size() - 2});
  s.o({0xEE, 0x30, 0x30});
  s.o({0x80, fora - (int)s.b.size() - 2});
  s.b.resize(kSub - 0x8000, 0xEA);
  s.o({0x48, 0x0A, 0x26, 0x50, 0x68, 0x29, 0xFF, 0x00, 0xA8, 0xB9, 0x00, 0x90, 0x65, 0x52, 0x85, 0x52, 0x60});
  s.b.resize(kDados - 0x8000, 0xEA);
  for (int i = 0; i < 0x210; i++) s.o({(i * 37 + (i >> 3)) & 0xFF});
  return cartucho(0x80000, false, 0x23, 0x35, 5, 0, s.b);
}

// D-420: o GSU sem descanso a 21 MHz, com o código na cache: 256x128 pontos de 4 bits com uma conta por ponto, depois 4000
// voltas de contas com escrita na RAM; quando para, o console mostra a conta no fundo e começa de novo.
// Com `semente`, o programa do GSU é sorteado: instruções, prefixos, desvios, cache, trocas de banco (D-421).
static std::vector<uint8_t> carga_gsu(uint32_t semente = 0) {
  constexpr uint16_t kWram = 0x8100, kGsu = 0x8800;
  Prog s;
  s.o({0x78, 0x18, 0xFB, 0xC2, 0x10, 0xE2, 0x20, 0xA2, 0xFF, 0x1F, 0x9A});
  s.o({0xA2, 0x7F, 0x00, 0xBD, kWram & 0xFF, kWram >> 8, 0x9D, 0x00, 0x02, 0xCA, 0x10, 0xF7, 0x4C, 0x00, 0x02});
  s.b.resize(kWram - 0x8000, 0xEA);
  const int w = (int)s.b.size();   // na WRAM, porque a ROM é do chip enquanto ele roda
  s.a8(0x3039, semente % 4 != 1), s.a8(0x3037, semente % 3 == 1 ? 0x80 : 0xA0), s.a8(0x3038, 8), s.a8(0x3034, 0), s.a8(0x2100, 0x0F);
  const int laco = 0x200 + (int)s.b.size() - w;
  s.a8(0x303A, semente ? 0x18 | (semente * 7 & 0x27) : 0x1D);
  s.x16(0x301E, kGsu);
  s.o({0xAD, 0x30, 0x30, 0x29, 0x20, 0xD0, 0xF9});
  s.a8(0x303A, 0);
  s.o({0x9C, 0x21, 0x21, 0xAF, 0x00, 0x10, 0x70, 0x8D, 0x22, 0x21, 0x8D, 0x22, 0x21, 0x4C, laco & 0xFF, laco >> 8});
  s.b.resize(kGsu - 0x8000, 0xEA);
  if (semente) {
    uint32_t x = semente * 0x9E3779B9u;
    const auto sorte = [&](uint32_t n) { x ^= x << 13, x ^= x >> 17, x ^= x << 5; return (int)((x >> 8) % n); };
    s.o({0x02, 0xFD, 0x20, 0x88});                               // cache ; R13 no meio do programa
    for (int k = 0; k < 13; k++) s.o({0xF0 | k, sorte(256), sorte(256)});
    while (s.b.size() < 0xC00) {
      static constexpr uint8_t prefixo[] = {0x10, 0x20, 0xB0, 0x3D, 0x3E, 0x3F};
      for (int q = sorte(3); q > 0; q--) {
        const int p = prefixo[sorte(6)];
        s.o({p < 0x3D || p == 0xB0 ? p | sorte(sorte(9) ? 14 : 16) : p});
      }
      switch (sorte(16)) {
        case 0: s.o({5 + sorte(11), sorte(40) ? sorte(24) : -sorte(60)}); break;  // desvio, quase sempre para a frente: o programa chega ao fim
        case 1: s.o({sorte(12) ? 0x01 : sorte(4) ? 0x3C : 0x98 + sorte(6)}); break;  // nop, loop, jmp, ljmp
        case 2: s.o({0xA0 | sorte(15), sorte(256)}); break;
        case 3: s.o({0xF0 | (sorte(30) ? sorte(15) : 15), sorte(256), 0x88 + sorte(4)}); break;
        case 4: s.o({0x4C}); break;
        case 5: s.o({0xDF}); break;
        case 6: s.o({0xEF}); break;
        case 7: s.o({sorte(9) ? 0x4E : sorte(12) ? 2 : 0}); break;                        // cor; às vezes stop, nop, cache
        case 8: s.o({(sorte(2) ? 0x30 : 0x40) + sorte(12)}); break;
        case 9: s.o({0x90 + sorte(8)}); break;
        default: {
          static constexpr uint8_t alto[] = {0x40, 0x50, 0x60, 0x70, 0x80, 0x90, 0xC0, 0xD0, 0xE0, 0x00};
          int v = alto[sorte(10)] | sorte(16);
          if (v < 0x10) v = 3 + (v & 1);
          s.o({v});
        }
      }
    }
    s.o({0x01, 0x01, 0x01, 0x00, 0x01});
    auto rom = cartucho(0x80000, false, 0x20, 0x15, 5, 0, s.b);
    for (size_t k = 0x10000; k < 0x20000; k++) rom[k] = (uint8_t)sorte(256);
    return rom;
  }
  s.o({0x02, 0xFA, 0x00, 0x10, 0x19, 0x4A, 0xD9, 0xB9, 0x3A});               // conta as voltas em $70:1000
  s.o({0xA2, 0x00, 0xF8, 0x80, 0x00, 0xF4, 0x23, 0x01, 0xF6, 0x5A, 0x5A});
  const int linha = (int)s.b.size();
  s.o({0xA1, 0x00, 0xFC, 0x00, 0x01, 0xB2, 0x13, 0x59, 0x2F, 0x1D});
  s.o({0x23, 0x54, 0xB3, 0x15, 0x9F, 0xB5, 0x4E, 0x3C, 0x4C});               // um ponto
  s.o({0xD2, 0xB2, 0x3F, 0x68, 0x08, 0});
  s.b.back() = (uint8_t)(linha - (int)s.b.size());
  s.o({0x01, 0xFC, 0xA0, 0x0F, 0xF7, 0x00, 0x11, 0x2F, 0x1D});
  s.o({0x23, 0x54, 0xB3, 0x15, 0x9F, 0x25, 0x63, 0x25, 0xC4, 0x25, 0x03, 0xB5, 0x37, 0xD7, 0xD7, 0x3C, 0x01});
  s.o({0x00, 0x01});
  return cartucho(0x80000, false, 0x20, 0x15, 5, 0, s.b);
}

struct Hash final : Saida {
  uint64_t h = 0;
  void video(const Quadro& q) override { h = xxh3(q.pixels, q.passo * q.altura) ^ h * 31; }
  void audio(const int16_t*, size_t) override {}
};

static void sa1(const std::string& pasta, uint32_t sorteados, uint32_t primeiro) {
  std::string erro;
  const std::string arq = pasta + "/sa1.sfc";
  CONFERE(gravar_atomico(arq, cartucho_sa1(), erro));
  Pastas pastas;
  for (int m = 0; m < 2; m++) {
    auto n = abrir_nucleo("snes", pastas, erro);
    n->definir_opcao("cpu", m ? "tradutor" : "interpretador");
    CONFERE(n->carregar_jogo(arq, erro));
    CONFERE(n->status().find("SA-1") != std::string::npos);
    Hash c;
    for (int i = 0; i < 20; i++) n->rodar_quadro(c);
    const auto r = n->memoria_save();
    CONFERE(r.size() == 0x8000);
    if (r.size() != 0x8000) return;
    const auto w16 = [&](int i) { return (unsigned)(r[i] | r[i + 1] << 8); };
    const auto w32 = [&](int i) { return w16(i) | w16(i + 2) << 16; };
    CONFERE(w32(0) == (uint32_t)(-2 * 0x123));
    CONFERE(w16(4) == (uint16_t)-1911 && w16(6) == 10);
    CONFERE(w32(8) == (uint32_t)(3ll * 0x7FFF * 0x7FFF));
    const uint8_t d[4] = {0x21, 0x21 + 37, 0x21 + 74, 0x21 + 111};
    const uint32_t bits = (uint32_t)(d[0] | d[1] << 8 | d[2] << 16 | d[3] << 24);
    for (int i = 0; i < 4; i++) CONFERE(w16(0x10 + i * 2) == (uint16_t)(bits >> (4 * i)));
    CONFERE((r[0x20] & 0x8F) == 0x85 || (r[0x20] & 0x0F) == 5);  // o recado do SNES e a IRQ
    CONFERE(r[0x21] == 1);
    CONFERE((r[0x22] & 0x0F) == 7);                              // o recado do SA-1
    for (int i = 0; i < 64; i++) CONFERE(r[0x100 + i] == (uint8_t)(i * 37 + 0x21));
    CONFERE(w16(0x30) > 1000);  // o SA-1 anda junto
    std::vector<uint8_t> e;
    CONFERE(n->salvar_estado(e));
    Hash a, b;
    for (int i = 0; i < 20; i++) n->rodar_quadro(a);
    CONFERE(n->carregar_estado(e));
    for (int i = 0; i < 20; i++) n->rodar_quadro(b);
    CONFERE(a.h == b.h);
    n->reiniciar();
    for (int i = 0; i < 5; i++) n->rodar_quadro(b);
    CONFERE(w32(0) == (uint32_t)(-2 * 0x123));
  }
  // Carga sem parar: o modo de comparação não acha diferença nem muda nada. (O interpretador para em outro ponto da fatia,
  // então a memória no fim do quadro não é a mesma: aqui só se confere que ele roda.)
  for (const auto& [rom, nome, onde] : {std::tuple{carga_sa1(), "/sa1-carga.sfc", 0x1FC}, std::tuple{carga_gsu(), "/gsu-carga.sfc", 0x1000}}) {
    CONFERE(gravar_atomico(pasta + nome, rom, erro));
    uint64_t h[3] = {};
    for (int m = 0; m < 3; m++) {
      auto n = abrir_nucleo("snes", pastas, erro);
      n->definir_opcao("cpu", m ? "tradutor" : "interpretador");
      if (m == 2) n->definir_opcao("comparar", "1");
      CONFERE(n->carregar_jogo(pasta + nome, erro));
      Hash c;
      for (int i = 0; i < 30; i++) n->rodar_quadro(c);
      const auto r = n->memoria_save();
      CONFERE(r.size() == 0x8000 && (r[(size_t)onde] | r[(size_t)onde + 1]));
      h[m] = xxh3(r.data(), r.size()) ^ c.h;
      if (n->parada().size()) std::fprintf(stderr, "%s\n", n->parada().c_str()), falhas++;
    }
    std::printf("%s: %s %s %s\n", nome + 1, hex64(h[0]).c_str(), hex64(h[1]).c_str(), hex64(h[2]).c_str());
    CONFERE(h[1] == h[2]);
  }
  // Programas de GSU sorteados no modo de comparação.
  uint64_t instrucoes = 0;
  for (uint32_t k = 1; k <= sorteados; k++) {
    const std::string onde = pasta + "/gsu-sorteado.sfc";
    CONFERE(gravar_atomico(onde, carga_gsu(primeiro + k), erro));
    auto n = abrir_nucleo("snes", pastas, erro);
    n->definir_opcao("cpu", "tradutor"), n->definir_opcao("comparar", "1");
    CONFERE(n->carregar_jogo(onde, erro));
    Hash c;
    for (int i = 0; i < 6; i++) n->rodar_quadro(c);
    const std::string st = n->status();
    const size_t p = st.find("fatias comparadas", st.find("SuperFX"));
    if (p != std::string::npos) instrucoes += std::strtoull(st.c_str() + st.find('(', p) + 1, nullptr, 10);
    if (n->parada().empty()) continue;
    std::fprintf(stderr, "GSU sorteado %u:\n%s\n", primeiro + k, n->parada().substr(0, 6000).c_str()), falhas++;
    break;
  }
  std::printf("GSU: %u programas sorteados, %llu instruções comparadas\n", sorteados, (unsigned long long)instrucoes);
  // Um cartucho que pede um chip que não temos abre, com aviso na tela.
  tomar_aviso();
  const std::string sem = pasta + "/st018.sfc";
  CONFERE(gravar_atomico(sem, cartucho(0x80000, false, 0x20, 0xF5, 1, 2, {0x80, 0xFE}), erro));
  auto n = abrir_nucleo("snes", pastas, erro);
  CONFERE(n->carregar_jogo(sem, erro));
  CONFERE(tomar_aviso().find("ST-0018") != std::string::npos);
}

int main(int argc, char** argv) {
  const std::string pasta = argc > 1 ? argv[1] : ".";
  criar_pastas(pasta);
  sdd1();
  spc7110();
  outros();
  sa1(pasta, argc > 2 ? (uint32_t)std::atoi(argv[2]) : 40, argc > 3 ? (uint32_t)std::atoi(argv[3]) : 0);
  if (falhas) return std::fprintf(stderr, "%d falha(s)\n", falhas), 1;
  std::printf("chips do SNES: PASSOU\n");
  return 0;
}
