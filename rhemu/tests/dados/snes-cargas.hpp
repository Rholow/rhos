// Os nossos cartuchos de SNES com SA-1 e SuperFX, montados na hora: teste snes-chips, medição e "Teste de velocidade" (D-420).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace snes_cargas {
// Cartucho com cabeçalho certo; `prog` vai para $00:8000.
inline std::vector<uint8_t> cartucho(size_t tam, bool hirom, uint8_t mapa, uint8_t tipo, uint8_t ram, uint8_t sub,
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

struct Prog {
  std::vector<uint8_t> b;
  void o(std::initializer_list<int> v) { for (int x : v) b.push_back((uint8_t)x); }
  void a8(uint16_t end, int v) { o({0xA9, v, 0x8D, end & 0xFF, end >> 8}); }                          // LDA #v ; STA end
  void x16(uint16_t end, int v) { o({0xA2, v & 0xFF, v >> 8 & 0xFF, 0x8E, end & 0xFF, end >> 8}); }    // LDX #v ; STX end
  void copia(uint16_t de, uint16_t para) { o({0xAE, de & 0xFF, de >> 8, 0x8E, para & 0xFF, para >> 8}); }
  void nops(int n) { while (n--) o({0xEA}); }
};

// D-420: o SA-1 sem descanso: ROM, I-RAM, BW-RAM, multiplicação, pilha e chamadas; o console só mostra a conta no fundo.
inline std::vector<uint8_t> carga_sa1() {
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
inline std::vector<uint8_t> carga_gsu(uint32_t semente = 0) {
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
}  // namespace snes_cargas
