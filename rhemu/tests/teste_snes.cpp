// Teste do núcleo de SNES (LakeSnes atrás do rhemu::Core).
//
// Não há jogo de SNES no repositório (nem pode haver). O teste monta um cartucho mínimo próprio, de
// 32 KB, LoROM com 2 KB de SRAM com bateria, cujo programa:
//   * liga a tela e, a cada vblank, soma 1 num contador da WRAM;
//   * pinta a cor de fundo com o contador e com o byte alto do controle 1;
//   * grava o byte alto do controle 1 no começo da SRAM.
// Confere: carga, quadros 256×224 (D-177), som a 48 kHz, determinismo, estado salvo/carregado reproduzindo os
// mesmos quadros, entrada chegando ao jogo e SRAM com bateria. Grava o cartucho em argv[1] para o
// teste do headless usar.
#include "externos.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "rhemu/core.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;

static int falhas = 0;
#define CONFERE(c)                                                         \
  do {                                                                     \
    if (!(c)) {                                                            \
      std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c);  \
      falhas++;                                                            \
    }                                                                      \
  } while (0)

static std::vector<uint8_t> montar_cartucho() {
  std::vector<uint8_t> rom(0x8000, 0xFF);
  std::vector<uint8_t> p = {
      0x78,                    // SEI
      0x18, 0xFB,              // CLC ; XCE  (modo nativo)
      0xE2, 0x20,              // SEP #$20 (A de 8 bits)
      0xC2, 0x10,              // REP #$10 (X/Y de 16 bits)
      0xA9, 0x80, 0x8D, 0x00, 0x21,  // LDA #$80 ; STA $2100 (tela apagada)
      0x9C, 0x21, 0x21,        // STZ $2121
      0xA9, 0x1F, 0x8D, 0x22, 0x21,  // LDA #$1F ; STA $2122
      0x9C, 0x22, 0x21,        // STZ $2122
      0xA9, 0x0F, 0x8D, 0x00, 0x21,  // LDA #$0F ; STA $2100 (tela ligada)
      0xA9, 0x01, 0x8D, 0x00, 0x42,  // LDA #$01 ; STA $4200 (leitura automática do controle)
      0x64, 0x00,              // STZ $00
      // laco (+0x23):
      0xAD, 0x12, 0x42, 0x29, 0x80, 0xF0, 0xF9,  // LDA $4212 ; AND #$80 ; BEQ laco (espera o vblank)
      0xE6, 0x00,              // INC $00
      0x9C, 0x21, 0x21,        // STZ $2121
      0xA5, 0x00, 0x8D, 0x22, 0x21,  // LDA $00 ; STA $2122
      0xAD, 0x19, 0x42, 0x8D, 0x22, 0x21,  // LDA $4219 ; STA $2122
      0x8F, 0x00, 0x00, 0x70,  // STA $700000 (SRAM)
      // espera o fim do vblank:
      0xAD, 0x12, 0x42, 0x29, 0x80, 0xD0, 0xF9,  // LDA $4212 ; AND #$80 ; BNE -7
      0x80, 0x00,              // BRA laco (deslocamento acertado abaixo)
  };
  size_t laco = 0x23;
  CONFERE(p[laco] == 0xAD);
  p.back() = static_cast<uint8_t>(static_cast<int>(laco) - static_cast<int>(p.size()));
  std::memcpy(rom.data(), p.data(), p.size());
  // Rotina de interrupção vazia (RTI) e cabeçalho em $7FC0.
  rom[0x7000] = 0x40;
  const char titulo[] = "RHEMU TESTE SNES     ";
  std::memcpy(&rom[0x7FC0], titulo, 21);
  rom[0x7FD5] = 0x20;  // LoROM, lento
  rom[0x7FD6] = 0x02;  // ROM + RAM + bateria
  rom[0x7FD7] = 0x05;  // 32 KB
  rom[0x7FD8] = 0x01;  // 2 KB de SRAM
  rom[0x7FD9] = 0x01;  // América do Norte (NTSC)
  rom[0x7FDA] = 0x00;
  rom[0x7FDB] = 0x00;
  for (int v = 0x7FE4; v < 0x7FFC; v += 2) {  // vetores: tudo no RTI
    rom[v] = 0x00;
    rom[v + 1] = 0xF0;
  }
  rom[0x7FFC] = 0x00;  // reset -> $8000
  rom[0x7FFD] = 0x80;
  // Soma de verificação.
  rom[0x7FDC] = rom[0x7FDD] = rom[0x7FDE] = rom[0x7FDF] = 0;
  unsigned soma = 0;
  rom[0x7FDC] = 0xFF;
  rom[0x7FDD] = 0xFF;
  for (uint8_t b : rom) soma += b;
  soma &= 0xFFFF;
  unsigned compl_ = soma ^ 0xFFFF;
  rom[0x7FDC] = compl_ & 0xFF;
  rom[0x7FDD] = compl_ >> 8;
  rom[0x7FDE] = soma & 0xFF;
  rom[0x7FDF] = soma >> 8;
  return rom;
}


// S4: cartucho "misto", também próprio, para a CPU pelo tradutor junto com o resto do LakeSnes (D-74): NMI e
// IRQ por linha (V-IRQ na linha 100) acordando um WAI, MVN, DMA da ROM para a WRAM pela porta $2180, HDMA no
// brilho ($2100), contas de 16 bits e decimais, e uma rotina copiada para a WRAM ($7E:1000) que se modifica a
// cada chamada e é trocada por outra (por DMA) a cada 64 quadros. A cor de fundo mostra o contador e a conta.
struct Asm {
  std::vector<uint8_t> b;
  void o(std::initializer_list<int> v) {
    for (int x : v) b.push_back(static_cast<uint8_t>(x));
  }
  uint16_t aqui() const { return static_cast<uint16_t>(0x8000 + b.size()); }
  void w16(size_t pos, uint16_t v) {
    b[pos] = v & 0xFF;
    b[pos + 1] = v >> 8;
  }
  void rel(size_t pos, uint16_t alvo) { b[pos] = static_cast<uint8_t>(alvo - (0x8000 + pos + 1)); }
};

static std::vector<uint8_t> rotina_wram(bool segunda) {
  auto se = [&](int x, int y) { return static_cast<uint8_t>(segunda ? x : y); };
  // Roda em $7E:1000 com A de 8 bits e X/Y de 16, DB = 0, D = 0.
  return {
      0x08,                          // PHP
      0xC2, 0x20,                    // REP #$20
      0xAF, 0x10, 0x00, 0x7E,        // LDA $7E0010
      0x18,                          // CLC
      0x69, se(0x21, 0x34), se(0x43, 0x12),  // ADC #$1234 / #$4321 (o byte baixo muda: INC $1009)
      0x8F, 0x10, 0x00, 0x7E,        // STA $7E0010
      0xE2, 0x20,                    // SEP #$20
      0xF8,                          // SED
      0xA5, 0x03,                    // LDA $03
      se(0x38, 0x18),                // SEC / CLC
      se(0xE9, 0x69), 0x01,          // SBC #1 / ADC #1 (decimal)
      0x85, 0x03,                    // STA $03
      0xD8,                          // CLD
      0xEE, 0x09, 0x10,              // INC $1009 (o imediato do ADC acima, pelo espelho da WRAM no banco 0)
      0xAF, 0x00, 0x20, 0x7E,        // LDA $7E2000 (a tabela que veio por DMA)
      0x65, 0x01,                    // ADC $01 (contador do IRQ)
      0x85, 0x04,                    // STA $04
      0x28,                          // PLP
      0x6B,                          // RTL
  };
}

static std::vector<uint8_t> montar_cartucho_misto() {
  Asm a;
  // reset
  a.o({0x78, 0x18, 0xFB, 0xC2, 0x30, 0xA2, 0xFF, 0x1F, 0x9A, 0xE2, 0x20});  // SEI CLC XCE REP#30 LDX#1FFF TXS SEP#20
  a.o({0xA9, 0x80, 0x8D, 0x00, 0x21});                                    // tela apagada
  const auto r1 = rotina_wram(false), r2 = rotina_wram(true);
  // MVN: rotina 1 para $7E:1000
  a.o({0xC2, 0x20, 0xA9, static_cast<int>(r1.size() - 1), 0x00});
  const size_t p_rot_mvn = a.b.size() + 1;
  a.o({0xA2, 0, 0, 0xA0, 0x00, 0x10, 0x54, 0x7E, 0x00, 0xE2, 0x20});
  a.o({0xA9, 0x00, 0x48, 0xAB});  // DB = 0 de novo (o MVN deixa 7E)
  // DMA canal 0: tabela da ROM para a WRAM $7E:2000 pela porta $2180
  a.o({0x9C, 0x81, 0x21, 0xA9, 0x20, 0x8D, 0x82, 0x21, 0x9C, 0x83, 0x21, 0x9C, 0x00, 0x43, 0xA9, 0x80, 0x8D, 0x01, 0x43});
  const size_t p_tab = a.b.size() + 1;
  a.o({0xA2, 0, 0, 0x8E, 0x02, 0x43, 0x9C, 0x04, 0x43, 0xA2, 0x40, 0x00, 0x8E, 0x05, 0x43, 0xA9, 0x01, 0x8D, 0x0B, 0x42});
  // HDMA canal 1: modo 0 no $2100 (brilho por faixa de linhas)
  a.o({0x9C, 0x10, 0x43, 0x9C, 0x11, 0x43});
  const size_t p_hdma = a.b.size() + 1;
  a.o({0xA2, 0, 0, 0x8E, 0x12, 0x43, 0x9C, 0x14, 0x43});
  // V-IRQ na linha 100, NMI, leitura automática do controle
  a.o({0xA9, 0x64, 0x8D, 0x09, 0x42, 0x9C, 0x0A, 0x42, 0xA9, 0x0F, 0x8D, 0x00, 0x21, 0xA9, 0xA1, 0x8D, 0x00, 0x42, 0x58});
  // laço principal
  const uint16_t laco = a.aqui();
  a.o({0xCB, 0x22, 0x00, 0x10, 0x7E});  // WAI ; JSL $7E1000
  a.o({0xA5, 0x00, 0x29, 0x3F, 0xD0, 0x00});
  const size_t p_bne = a.b.size() - 1;
  a.rel(p_bne, laco);
  // a cada 64 quadros: a rotina 1 ou a 2 (bit 6 do contador) vai por DMA para $7E:1000
  a.o({0x9C, 0x81, 0x21, 0xA9, 0x10, 0x8D, 0x82, 0x21, 0x9C, 0x83, 0x21});
  const size_t p_r1 = a.b.size() + 1;
  a.o({0xA2, 0, 0, 0xA5, 0x00, 0x29, 0x40, 0xF0, 0x03});
  const size_t p_r2 = a.b.size() + 1;
  a.o({0xA2, 0, 0, 0x8E, 0x02, 0x43, 0xA2, static_cast<int>(r1.size()), 0x00, 0x8E, 0x05, 0x43, 0xA9, 0x01, 0x8D,
       0x0B, 0x42, 0x80, 0x00});
  a.rel(a.b.size() - 1, laco);
  // NMI
  const uint16_t nmi = a.aqui();
  a.o({0xC2, 0x30, 0x48, 0xDA, 0x5A, 0xE2, 0x20, 0xAD, 0x10, 0x42, 0xE6, 0x00, 0x9C, 0x21, 0x21, 0xA5, 0x00, 0x8D,
       0x22, 0x21, 0xAF, 0x10, 0x00, 0x7E, 0x29, 0x7F, 0x8D, 0x22, 0x21, 0xA9, 0x02, 0x8D, 0x0C, 0x42, 0xC2, 0x30,
       0x7A, 0xFA, 0x68, 0x40});
  // IRQ
  const uint16_t irq = a.aqui();
  a.o({0xC2, 0x20, 0x48, 0xE2, 0x20, 0xAD, 0x11, 0x42, 0xE6, 0x01, 0xC2, 0x20, 0x68, 0x40});
  const uint16_t rti = a.aqui();
  a.o({0x40});
  // dados
  const uint16_t rot1 = a.aqui();
  a.b.insert(a.b.end(), r1.begin(), r1.end());
  const uint16_t rot2 = a.aqui();
  a.b.insert(a.b.end(), r2.begin(), r2.end());
  const uint16_t tab = a.aqui();
  for (int i = 0; i < 64; i++) a.b.push_back(static_cast<uint8_t>(i * 7 + 3));
  const uint16_t hdma = a.aqui();
  a.o({0x20, 0x0F, 0x20, 0x0C, 0x20, 0x08, 0x20, 0x0F, 0x00});
  a.w16(p_rot_mvn, rot1);
  a.w16(p_tab, tab);
  a.w16(p_hdma, hdma);
  a.w16(p_r1, rot1);
  a.w16(p_r2, rot2);

  std::vector<uint8_t> rom(0x8000, 0xFF);
  std::memcpy(rom.data(), a.b.data(), a.b.size());
  const char titulo[] = "RHEMU TESTE MISTO    ";
  std::memcpy(&rom[0x7FC0], titulo, 21);
  rom[0x7FD5] = 0x20;
  rom[0x7FD6] = 0x00;
  rom[0x7FD7] = 0x05;
  rom[0x7FD8] = 0x00;
  rom[0x7FD9] = 0x01;
  rom[0x7FDA] = rom[0x7FDB] = 0x00;
  for (int v = 0x7FE4; v < 0x7FFC; v += 2) {
    rom[v] = rti & 0xFF;
    rom[v + 1] = rti >> 8;
  }
  rom[0x7FEA] = nmi & 0xFF;
  rom[0x7FEB] = nmi >> 8;
  rom[0x7FEE] = irq & 0xFF;
  rom[0x7FEF] = irq >> 8;
  rom[0x7FFC] = 0x00;
  rom[0x7FFD] = 0x80;
  unsigned soma = 0;
  rom[0x7FDC] = rom[0x7FDD] = 0xFF;
  rom[0x7FDE] = rom[0x7FDF] = 0;
  for (uint8_t x : rom) soma += x;
  soma &= 0xFFFF;
  rom[0x7FDC] = (soma ^ 0xFFFF) & 0xFF;
  rom[0x7FDD] = (soma ^ 0xFFFF) >> 8;
  rom[0x7FDE] = soma & 0xFF;
  rom[0x7FDF] = soma >> 8;
  return rom;
}

struct Coleta : Saida {
  uint64_t hash = 0;
  unsigned largura = 0, altura = 0;
  size_t amostras = 0;
  uint32_t pixel_meio = 0;
  void video(const Quadro& q) override {
    largura = q.largura;
    altura = q.altura;
    hash = xxh3(q.pixels, q.passo * q.altura) ^ (hash * 31);
    pixel_meio = static_cast<const uint32_t*>(q.pixels)[(q.altura / 2) * (q.passo / 4) + q.largura / 2];
  }
  void audio(const int16_t*, size_t n) override { amostras += n; }
};

// Prompt 9B (D-177): os programas do PeterLemon/SNES da lista tests/dados/snes.txt, com a saída fixa 512x480 (a de
// antes) e a nova. "?" no hash só mostra o valor (para gerar a lista).
static int rodar_lista(const std::string& pasta, const std::string& lista) {
  std::FILE* f = std::fopen(lista.c_str(), "r");
  if (!f) {
    std::fprintf(stderr, "não abri %s\n", lista.c_str());
    return 1;
  }
  char linha[512];
  int erros = 0, feitos = 0;
  Pastas pastas;
  while (std::fgets(linha, sizeof linha, f)) {
    if (linha[0] == '#' || linha[0] == '\n') continue;
    int quadros = 0;
    char hf[32], hv[32], arq[400];
    if (std::sscanf(linha, "%d %31s %31s %399[^\n]", &quadros, hf, hv, arq) != 4) continue;
    const std::string caminho = pasta + "/" + arq;
    uint64_t h[2] = {};
    unsigned w[2] = {}, a[2] = {};
    for (int m = 0; m < 2; m++) {
      std::string erro;
      auto n = abrir_nucleo("snes", pastas, erro);
      if (!n) return 1;
      if (m == 0) n->definir_opcao("saida", "fixa");
      if (!n->carregar_jogo(caminho, erro)) {
        std::fprintf(stderr, "%s: %s\n", arq, erro.c_str());
        erros++;
        break;
      }
      Coleta c;
      for (int i = 0; i < quadros; i++) n->rodar_quadro(c);
      h[m] = c.hash;
      w[m] = c.largura;
      a[m] = c.altura;
    }
    const bool ok_f = std::string(hf) == "?" || std::string(hf) == hex64(h[0]);
    const bool ok_v = std::string(hv) == "?" || std::string(hv) == hex64(h[1]);
    std::printf("%d %s %s %s   (%ux%u; nova %ux%u)%s\n", quadros, hex64(h[0]).c_str(), hex64(h[1]).c_str(), arq, w[0], a[0],
                w[1], a[1], ok_f && ok_v ? "" : "  <- DIFERENTE");
    if (!ok_f || !ok_v) erros++;
    feitos++;
  }
  std::fclose(f);
  std::printf("SNES lista: %d programa(s), %d diferença(s)\n", feitos, erros);
  return erros ? 1 : 0;
}

int main(int argc, char** argv) {
  if (argc > 3 && std::string(argv[1]) == "lista") {
    pular_sem_externo(argv[2]);
    return rodar_lista(argv[2], argv[3]);
  }
  std::string arquivo = argc > 1 ? argv[1] : "teste-snes.sfc";
  auto rom = montar_cartucho();
  std::string erro;
  {
    std::string pasta = arquivo.substr(0, arquivo.find_last_of("/\\") == std::string::npos ? 0 : arquivo.find_last_of("/\\"));
    if (!pasta.empty()) criar_pastas(pasta);
  }
  CONFERE(gravar_atomico(arquivo, rom, erro));

  // O LakeSnes só aceita um núcleo aberto por vez (third_party/lakesnes/ORIGEM.md): o determinismo é
  // conferido rodando o mesmo jogo duas vezes, uma depois da outra.
  Pastas pastas;
  uint64_t hash_primeira = 0;
  {
    auto b = abrir_nucleo("snes", pastas, erro);
    CONFERE(b && b->carregar_jogo(arquivo, erro));
    if (!b) return 1;
    Coleta cb;
    for (int i = 0; i < 60; i++) b->rodar_quadro(cb);
    hash_primeira = cb.hash;
  }

  // S4: o cartucho misto com a CPU do LakeSnes (instrução por instrução), com o tradutor e com a comparação
  // ligada: os mesmos quadros nos três, e nenhuma diferença entre tradutor e referência.
  uint64_t hash_misto = 0;
  {
    const std::string misto = arquivo + ".misto.sfc";
    CONFERE(gravar_atomico(misto, montar_cartucho_misto(), erro));
    uint64_t h[3] = {};
    std::string parada;
    const char* modos[3] = {"interpretador", "tradutor", "tradutor"};
    for (int m = 0; m < 3; m++) {
      auto n = abrir_nucleo("snes", pastas, erro);
      CONFERE(n);
      if (!n) break;
      n->definir_opcao("cpu", modos[m]);
      if (m == 2) n->definir_opcao("comparar", "1");
      CONFERE(n->carregar_jogo(misto, erro));
      Coleta c;
      std::vector<uint32_t> cores;
      for (int i = 0; i < 200 && n->parada().empty(); i++) {
        n->rodar_quadro(c);
        if (std::find(cores.begin(), cores.end(), c.pixel_meio) == cores.end()) cores.push_back(c.pixel_meio);
      }
      CONFERE(cores.size() > 100);  // a cor de fundo muda a cada quadro (o jogo anda)
      h[m] = c.hash;
      if (!n->parada().empty()) parada = n->parada();
      if (m == 1) std::printf("misto (tradutor): %s\n", n->status().substr(0, 200).c_str());
    }
    if (!parada.empty()) std::fprintf(stderr, "comparação parou:\n%s\n", parada.c_str());
    CONFERE(parada.empty());
    if (h[0] != h[1] || h[1] != h[2])
      std::fprintf(stderr, "hash do misto: interpretador %s, tradutor %s, comparando %s\n", hex64(h[0]).c_str(),
                   hex64(h[1]).c_str(), hex64(h[2]).c_str());
    CONFERE(h[0] == h[1] && h[1] == h[2]);
    hash_misto = h[1];
  }
  auto a = abrir_nucleo("snes", pastas, erro);
  CONFERE(a);
  if (!a) return 1;
  CONFERE(a->info().nome == "snes");
  CONFERE(a->carregar_jogo(arquivo, erro));
  CONFERE(a->av().fps > 60.0 && a->av().fps < 60.2);

  Coleta ca;
  for (int i = 0; i < 60; i++) a->rodar_quadro(ca);
  CONFERE(ca.largura == 256 && ca.altura == 224);  // D-177: sem as bordas nem a altura dobrada
  CONFERE(ca.hash == hash_primeira);
  // 60 quadros a 60,0988 Hz = 0,998 s a 48 kHz.
  CONFERE(ca.amostras >= 47900 && ca.amostras <= 47940);
  CONFERE(ca.pixel_meio != 0);  // a cor de fundo foi pintada

  // Estado: salvar, rodar, voltar e rodar de novo dá os mesmos quadros.
  std::vector<uint8_t> estado;
  CONFERE(a->salvar_estado(estado));
  CONFERE(!estado.empty());
  Coleta c1, c2;
  for (int i = 0; i < 30; i++) a->rodar_quadro(c1);
  CONFERE(a->carregar_estado(estado));
  for (int i = 0; i < 30; i++) a->rodar_quadro(c2);
  CONFERE(c1.hash == c2.hash);
  CONFERE(c1.hash != ca.hash);

  // Entrada: segurar START (byte alto do controle: bit 4) muda a cor e chega à SRAM.
  auto sram = a->memoria_save();
  CONFERE(sram.size() == 2048);
  Entrada e;
  e.jogador[0].botoes = 1u << BotaoStart;
  a->definir_entrada(e);
  Coleta c3;
  for (int i = 0; i < 5; i++) a->rodar_quadro(c3);
  CONFERE(!sram.empty() && sram[0] == 0x10);
  e.jogador[0].botoes = 0;
  a->definir_entrada(e);
  for (int i = 0; i < 5; i++) a->rodar_quadro(c3);
  CONFERE(!sram.empty() && sram[0] == 0x00);

  // Jogo que não é de SNES é recusado com explicação.
  {
    a.reset();
    std::vector<uint8_t> lixo(100, 0);
    std::string falso = arquivo + ".falso";
    gravar_atomico(falso, lixo, erro);
    auto c = abrir_nucleo("snes", pastas, erro);
    std::string e2;
    CONFERE(!c->carregar_jogo(falso, e2));
    CONFERE(!e2.empty());
  }

  if (falhas) {
    std::fprintf(stderr, "%d falha(s)\n", falhas);
    return 1;
  }
  std::printf("SNES ok: hash de 60 quadros %s, %zu amostras, estado de %zu bytes; misto %s\n", hex64(ca.hash).c_str(),
              ca.amostras, estado.size(), hex64(hash_misto).c_str());
  return 0;
}
