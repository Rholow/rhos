// Teste do núcleo de SNES (LakeSnes atrás do rhemu::Core).
//
// Não há jogo de SNES no repositório (nem pode haver). O teste monta um cartucho mínimo próprio, de
// 32 KB, LoROM com 2 KB de SRAM com bateria, cujo programa:
//   * liga a tela e, a cada vblank, soma 1 num contador da WRAM;
//   * pinta a cor de fundo com o contador e com o byte alto do controle 1;
//   * grava o byte alto do controle 1 no começo da SRAM.
// Confere: carga, quadros 512×480, som a 48 kHz, determinismo, estado salvo/carregado reproduzindo os
// mesmos quadros, entrada chegando ao jogo e SRAM com bateria. Grava o cartucho em argv[1] para o
// teste do headless usar.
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

int main(int argc, char** argv) {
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
  auto a = abrir_nucleo("snes", pastas, erro);
  CONFERE(a);
  if (!a) return 1;
  CONFERE(a->info().nome == "snes");
  CONFERE(a->carregar_jogo(arquivo, erro));
  CONFERE(a->av().fps > 60.0 && a->av().fps < 60.2);

  Coleta ca;
  for (int i = 0; i < 60; i++) a->rodar_quadro(ca);
  CONFERE(ca.largura == 512 && ca.altura == 480);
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
  std::printf("SNES ok: hash de 60 quadros %s, %zu amostras, estado de %zu bytes\n", hex64(ca.hash).c_str(),
              ca.amostras, estado.size());
  return 0;
}
