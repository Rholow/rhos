// RH-Emu — CPU do SuperFX (GSU) no tradutor universal (Prompt 6, D-421). As contas e os ciclos vêm do ares (ISC,
// third_party/ares/ORIGEM.md); aqui há uma conta só para o interpretador e a mesma, em IR, para o tradutor.
//
//  * O GSU busca o byte seguinte antes de executar o atual: a instrução depois de um desvio sempre roda. Entre blocos o estado
//    é "canônico": sem prefixo pendente (TO, WITH, FROM, ALT) e com o byte já buscado igual ao da ROM em PC. Fora disso
//    (NC = 1) quem anda é o interpretador, até voltar a ficar canônico.
//  * PC = 0x800000 | banco << 16 | endereço | kRapido (21 MHz) | kNaCache (o código sai da cache de 512 bytes).
//  * A busca custa o tempo da cache ou o da ROM, e a cache enche 16 bytes por vez: o bloco confere na entrada, uma vez, que as
//    linhas dele estão na cache (ou fora da janela dela) e, no desvio, a linha do destino. Se não, sai com kFalhou e o
//    interpretador faz a próxima instrução.
//  * O buffer de escrita da RAM e a leitura adiantada da ROM têm hora marcada (RAMT, ROMT): quem precisa deles espera até lá.
//    O valor já foi escrito (ou lido) na hora do pedido, porque nada no chip o vê antes.
//  * Traduz só código na ROM (bancos 00-5F): na RAM, e nas linhas da cache escritas pela CPU, anda o interpretador.
//  * Mapa: 0-$1FFFF = a RAM do jogo, que também é a memória local da IR; $800000 em diante = os endereços do GSU.
#pragma once
#include <cstdint>

#include "../jit/executor.hpp"
#include "../jit/referencia.hpp"

namespace rhemu::snes_chips::gsu {

enum Reg : uint16_t {  // 0 a 15 = R0 a R15 (16 bits)
    FZ = 16, FC, FS, FV,
    COLR, POR, SCBR, HT, MD,       // POR: bit 0 transparente, 1 dither, 2 nibble alto, 3 metade alta, 4 obj
    RAMADDR, ROMBR, RAMBR, CBR,
    VAL, VALT,                     // linhas válidas da cache; VALT: só as que vieram da ROM
    ROMT, ROMDR, RAMT,             // até quando a ROM e a RAM estão ocupadas, e o byte que a ROM deu
    CUSTO_M, CUSTO_F,              // ciclos a mais do MULT e do FMULT (CLSR e MS0)
    PBR, CLSR, MS0, IRQ_MASK, G, IRQ, LINHA,
    FONTE, DESTINO, ALT1, ALT2, B, M14,
    NC,                            // 1 = R15 e PIPE valem; 0 = saem do PC
    kComparados,
    PIPE = kComparados,
};
constexpr uint32_t kGsu = 0x800000, kRapido = 1u << 24, kNaCache = 1u << 25, kFalhou = 1u << 26;

struct Pixels {
    uint64_t cor;       // um byte por ponto, o da esquerda em cima
    uint16_t offset;
    uint8_t pend;
};
struct Extra {          // Contexto::extra
    uint8_t cache[512];
    Pixels px[2];
};

// Uma instrução; `b` nulo = direto na memória (Contexto::usuario = Memoria).
struct Memoria {
    uint8_t* ram;
    uint32_t mascara_ram;
    const uint8_t* rom;
    uint32_t mascara_rom;
    uint8_t ler(uint32_t e) const {   // endereço do GSU
        if (e < 0x400000) return rom[((e & 0x3F0000) >> 1 | (e & 0x7FFF)) & mascara_rom];
        if (e < 0x600000) return rom[e & 0x1FFFFF & mascara_rom];
        if ((e & 0xFE0000) == 0x700000) return ram[e & 0x1FFFF & mascara_ram];
        return 0;
    }
};
void passo(jit::Contexto& c, jit::Barramento* b);
void abrir(jit::Contexto& c);      // R15 e PIPE a partir do PC
void fechar(jit::Contexto& c);     // PC e NC a partir de R15, PIPE e dos prefixos (depois que a CPU mexeu)
void rom_pedir(jit::Contexto& c);  // R14 mudou
bool precisa_ram(const jit::Contexto& c);  // a próxima instrução (com o estado aberto) pode usar a RAM do jogo

class Tradutor final : public jit::Tradutor {
public:
    const char* nome() const override { return "gsu"; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& c) override;
    uint32_t versao() const override { return 1; }
};

class Interpretador final : public jit::Referencia {
public:
    void passo(jit::Contexto& c, jit::Barramento& b) override { gsu::passo(c, &b); }
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
    bool ocupado(const jit::Contexto& c) const override;
};

}  // namespace rhemu::snes_chips::gsu
