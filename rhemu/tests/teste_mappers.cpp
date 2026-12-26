// RH-Emu — testes dos mappers do NES da D-386.
//
//  classe : escritas nos registradores → bancos de PRG, de CHR e telas esperados (tabela escrita pela documentação do
//           nesdev), as IRQs por ciclo e por linha, a multiplicação e a IRQ do MMC5, a EEPROM da Bandai e o som dos chips.
//  acaso  : em cada mapper, escritas e leituras ao acaso: nenhuma janela sai da memória, ate_irq() acerta o ciclo da
//           IRQ e o estado salvo volta igual.
//  roms   : programas livres: mmc3_test (blargg), MMC5 com código na ExRAM e o Holy Mapperel (Damian Yerrick), que
//           confere cada banco de 17 mappers, em tradutor com comparação.
// Uso: teste_mappers <pasta tests/externos> [classe|acaso|roms]   (77 = ROMs ausentes)
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "../src/core/nes/nes.hpp"
#include "../src/core/nes/serial.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
using nes::Cartucho;

static int falhas = 0;
#define CONFERE(c, ...)                   \
    do {                                  \
        if (!(c)) {                       \
            std::printf("FALHOU: ");      \
            std::printf(__VA_ARGS__);     \
            std::printf("\n");            \
            falhas++;                     \
        }                                 \
    } while (0)

// ROM NES 2.0 com o número do banco em cada 8 KB de PRG e em cada 1 KB de CHR.
static std::vector<uint8_t> montar(int mapper, int sub, int prg_kb, int chr_kb, int f6 = 0) {
    std::vector<uint8_t> r(16 + (size_t)(prg_kb + chr_kb) * 1024);
    const uint8_t cab[16] = {'N', 'E', 'S', 0x1A, (uint8_t)(prg_kb / 16), (uint8_t)(chr_kb / 8), (uint8_t)(mapper << 4 | f6),
                             (uint8_t)((mapper & 0xF0) | 8), (uint8_t)(sub << 4), 0, 7, (uint8_t)(chr_kb ? 0 : 7)};
    std::copy(cab, cab + 16, r.begin());
    for (size_t i = 0; i < (size_t)prg_kb * 1024; i++) r[16 + i] = (uint8_t)(i / 0x2000);
    for (size_t i = 0; i < (size_t)chr_kb * 1024; i++) r[16 + (size_t)prg_kb * 1024 + i] = (uint8_t)(i / 0x400);
    return r;
}

static std::unique_ptr<Cartucho> abrir(int mapper, int sub, int prg, int chr, int f6 = 0) {
    auto c = std::make_unique<Cartucho>();
    std::string erro;
    CONFERE(c->carregar(montar(mapper, sub, prg, chr, f6), erro), "mapper %d não abriu: %s", mapper, erro.c_str());
    return c;
}

// Onde cada janela aponta: número do banco, "r" + banco na RAM, "-" sem memória ligada.
static std::string bancos(const Cartucho& c) {
    std::string s;
    auto junta = [&](const uint8_t* p, size_t tam, const std::vector<uint8_t>& rom, char letra) {
        if (!s.empty() && s.back() != '|') s += ' ';
        if (!p) s += '-';
        else if (p >= rom.data() && p < rom.data() + rom.size()) s += std::to_string((size_t)(p - rom.data()) / tam);
        else s += letra;
    };
    for (int i = 1; i < 5; i++) junta(c.prg_jan[i], 0x2000, c.prg, 'r');
    s += '|';
    for (int i = 0; i < 8; i++) junta(c.chr_jan[i], 0x400, c.chr, 'r');
    s += '|';
    for (int i = 0; i < 4; i++) {
        const uint8_t* p = c.tela_jan[i];
        if (p >= c.vram.data() && p < c.vram.data() + c.vram.size()) s += (char)('0' + (p - c.vram.data()) / 0x400);
        else s += p >= c.chr.data() && p < c.chr.data() + c.chr.size() ? 'c' : 'x';
    }
    return s;
}

static void escritas(Cartucho& c, const char* lista) {
    for (const char* p = lista; *p;) {
        char* f;
        const uint32_t end = (uint32_t)std::strtoul(p, &f, 16);
        const uint32_t v = (uint32_t)std::strtoul(f + 1, &f, 16);
        c.escrever(end, (uint8_t)v);
        p = f;
        while (*p == ' ') p++;
    }
}

struct Caso {
    const char* nome;
    int mapper, sub, prg, chr;
    const char* escritas;
    const char* esperado;
};
// PRG em bancos de 8 KB ($8000, $A000, $C000, $E000) | CHR em bancos de 1 KB | qual tela em cada canto.
static const Caso kCasos[] = {
    {"MMC5 modo 3", 5, 0, 256, 256, "5100=3 5101=3 5114=81 5115=82 5116=83 5117=84 5120=10 5121=11 5122=12 5123=13 5124=14 5125=15 5126=16 5127=17 5105=44",
     "1 2 3 4|16 17 18 19 20 21 22 23|0101"},
    {"MMC5 modo 0, 8 KB de CHR", 5, 0, 256, 256, "5100=0 5101=0 5117=88 5127=2 5105=50", "8 9 10 11|16 17 18 19 20 21 22 23|0011"},
    {"MMC5 modo 2, RAM em $C000", 5, 0, 256, 256, "5100=2 5115=84 5116=0 5117=9F 5101=1 5123=1 5127=2 5105=0",
     "4 5 r 31|4 5 6 7 8 9 10 11|0000"},
    {"MMC2", 9, 0, 128, 128, "A000=5 B000=1 C000=2 D000=3 E000=4 F000=1", "5 13 14 15|8 9 10 11 16 17 18 19|0011"},
    {"MMC4", 10, 0, 128, 128, "A000=2 B000=1 C000=2 D000=3 E000=4 F000=0", "4 5 14 15|8 9 10 11 16 17 18 19|0101"},
    {"Color Dreams", 11, 0, 128, 128, "8000=32", "8 9 10 11|24 25 26 27 28 29 30 31|0011"},
    {"CPROM", 13, 0, 32, 0, "8000=2", "0 1 2 3|0 1 2 3 8 9 10 11|0101"},
    {"100-in-1", 15, 0, 128, 0, "8000=43", "6 7 8 9|0 1 2 3 4 5 6 7|0011"},
    {"Jaleco SS88006", 18, 0, 256, 256, "8000=5 8001=1 8002=6 9000=7 A000=4 A001=2 A002=3 D002=9 D003=1 F002=0",
     "21 6 7 31|36 3 2 3 4 5 6 25|0011"},
    {"Namco 163", 19, 0, 256, 128, "E000=3 E800=C4 F000=5 8000=9 8800=A B800=7F C000=E0 C800=E1 D000=E0 D800=20",
     "3 4 5 31|9 10 2 3 4 5 6 127|010c"},
    {"Namco 163, CHR na memória das telas", 19, 0, 256, 128, "E800=0 8000=E1", "0 0 0 31|r 1 2 3 4 5 6 7|0101"},
    {"VRC4a", 21, 0, 128, 128, "8000=4 A000=5 B000=3 B002=1 E004=7 E006=1 9000=1", "4 5 14 15|19 0 0 0 0 0 0 23|0011"},
    {"VRC4a, $C000 trocado", 21, 0, 128, 128, "8000=4 9004=2", "14 0 4 15|0 0 0 0 0 0 0 0|0101"},
    {"VRC2a", 22, 0, 128, 128, "8000=4 A000=5 B000=6 B002=1 B001=8 9000=1", "4 5 14 15|11 4 0 0 0 0 0 0|0011"},
    {"VRC2b", 23, 3, 128, 128, "8000=4 A000=5 B000=6 B001=1 B002=8 9000=1", "4 5 14 15|22 8 0 0 0 0 0 0|0011"},
    {"VRC4d", 25, 0, 128, 128, "8000=4 B008=1 B000=2 B004=5 9000=2", "4 0 14 15|18 5 0 0 0 0 0 0|0000"},
    {"VRC6a", 24, 0, 128, 128, "8000=2 C000=9 D000=1 D001=2 D002=3 D003=4 E000=5 E001=6 E002=7 E003=8 B003=20",
     "4 5 9 15|1 2 3 4 5 6 7 8|0101"},
    {"VRC6b (A0 e A1 trocados)", 26, 0, 128, 128, "8000=2 C000=9 D000=1 D002=2 D001=3 D003=4 B003=24", "4 5 9 15|1 2 3 4 0 0 0 0|0011"},
    {"VRC7", 85, 0, 128, 128, "8000=1 8010=2 9000=3 A000=4 A010=5 D010=6 E000=1", "1 2 3 15|4 5 0 0 0 0 0 6|0011"},
    {"Action 53", 28, 0, 256, 0, "5000=80 8000=0E 5000=81 8000=2 5000=1 8000=2 5000=0 8000=1", "8 9 10 11|8 9 10 11 12 13 14 15|0101"},
    {"UNROM 512", 30, 0, 512, 0, "8000=45", "10 11 62 63|16 17 18 19 20 21 22 23|0011"},
    {"Irem G-101", 32, 0, 128, 128, "8000=3 9000=3 A000=4 B000=9 B007=8", "14 4 3 15|9 1 2 3 4 5 6 8|0011"},
    {"Taito TC0190", 33, 0, 128, 128, "8000=43 8001=4 8002=5 8003=6 A000=1 A003=2", "3 4 14 15|10 11 12 13 1 0 0 2|0011"},
    {"BNROM", 34, 0, 128, 0, "8000=2", "8 9 10 11|0 1 2 3 4 5 6 7|0011"},
    {"NINA-001", 34, 1, 64, 64, "7FFD=1 7FFE=2 7FFF=3", "4 5 6 7|8 9 10 11 12 13 14 15|0011"},
    {"GNROM", 66, 0, 128, 32, "8000=21", "8 9 10 11|8 9 10 11 12 13 14 15|0011"},
    {"Sunsoft 3", 67, 0, 128, 128, "8800=1 9800=2 A800=3 B800=4 F800=5 E800=2", "10 11 14 15|2 3 4 5 6 7 8 9|0000"},
    {"Sunsoft 4", 68, 0, 128, 256, "8000=1 B000=4 C000=2 D000=3 E000=10 F000=2", "4 5 14 15|2 3 0 1 0 1 8 9|cccc"},
    {"FME-7", 69, 0, 256, 128, "8000=0 A000=9 8000=7 A000=8 8000=9 A000=3 8000=A A000=4 8000=B A000=5 8000=C A000=1",
     "3 4 5 31|9 1 2 3 4 5 6 8|0011"},
    {"Bandai 74161", 70, 0, 128, 128, "8000=23", "4 5 14 15|24 25 26 27 28 29 30 31|0011"},
    {"Camerica", 71, 0, 128, 0, "C000=3", "6 7 14 15|0 1 2 3 4 5 6 7|0011"},
    {"Fire Hawk", 71, 1, 128, 0, "9000=10 C000=1", "2 3 14 15|0 1 2 3 4 5 6 7|0000"},
    {"Jaleco JF-17", 72, 0, 128, 128, "8000=83 8000=0 8000=42", "6 7 14 15|16 17 18 19 20 21 22 23|0011"},
    {"VRC3", 73, 0, 128, 0, "F000=3", "6 7 14 15|0 1 2 3 4 5 6 7|0011"},
    {"VRC1", 75, 0, 128, 128, "8000=1 A000=2 C000=3 9000=3 E000=4 F000=5", "1 2 3 15|80 81 82 83 20 21 22 23|0011"},
    {"Holy Diver", 78, 3, 128, 128, "8000=2B", "6 7 14 15|16 17 18 19 20 21 22 23|0101"},
    {"NINA-03", 79, 0, 64, 64, "4100=A", "4 5 6 7|16 17 18 19 20 21 22 23|0011"},
    {"Taito X1-005", 80, 0, 128, 128, "7EF0=4 7EF1=6 7EF2=9 7EF5=A 7EF6=1 7EFA=1 7EFC=2 7EFE=3", "1 2 3 15|4 5 6 7 9 0 0 10|0101"},
    {"Taito X1-017", 82, 0, 128, 128, "7EF0=4 7EF1=6 7EF2=9 7EF6=3 7EFA=4 7EFB=8 7EFC=C", "1 2 3 15|9 0 0 0 4 5 6 7|0101"},
    {"Jaleco JF-05", 87, 0, 32, 32, "6000=1", "0 1 2 3|16 17 18 19 20 21 22 23|0011"},
    {"Sunsoft 2", 89, 0, 128, 128, "8000=A9", "4 5 14 15|72 73 74 75 76 77 78 79|1111"},
    {"Capcom UN1ROM", 94, 0, 128, 0, "8000=C", "6 7 14 15|0 1 2 3 4 5 6 7|0011"},
    {"Irem TAM-S1", 97, 0, 256, 0, "8000=85", "30 31 10 11|0 1 2 3 4 5 6 7|0101"},
    {"UNROM com $8000 fixo", 180, 0, 128, 0, "8000=3", "0 1 6 7|0 1 2 3 4 5 6 7|0011"},
    {"Sunsoft 1", 184, 0, 32, 32, "6000=31", "0 1 2 3|4 5 6 7 12 13 14 15|0011"},
    {"NAMCOT-3446", 76, 0, 128, 128, "8000=2 8001=5 8000=5 8001=6 8000=6 8001=3", "3 1 14 15|10 11 10 11 12 13 12 13|0011"},
    {"Namco 108", 206, 0, 128, 64, "8000=0 8001=4 8000=2 8001=9 8000=6 8001=3 8000=7 8001=4", "3 4 14 15|4 5 2 3 9 5 6 7|0011"},
    {"TxSROM", 118, 0, 128, 128, "8000=0 8001=84 8000=1 8001=6", "0 1 14 15|4 5 6 7 4 5 6 7|1100"},
    {"TQROM", 119, 0, 128, 64, "8000=2 8001=41", "0 1 14 15|0 1 2 3 r 5 6 7|0101"},
    {"Mapper 37", 37, 0, 256, 256, "A001=80 6000=4 8000=6 8001=2", "18 17 30 31|128 129 130 131 132 133 134 135|0101"},
    {"Namco 175", 210, 1, 128, 128, "8000=5 E000=1 E800=2 F000=3", "1 2 3 15|5 1 2 3 4 5 6 7|0011"},
    {"Namco 340", 210, 2, 128, 128, "E000=C1", "1 1 0 15|0 1 2 3 4 5 6 7|1111"},
    {"Quattro", 232, 0, 256, 0, "8000=8 C000=2", "12 13 14 15|0 1 2 3 4 5 6 7|0011"},
    {"Bandai FCG", 16, 5, 128, 128, "8000=5 8007=6 8008=3 8009=1", "6 7 14 15|5 1 2 3 4 5 6 6|0011"},
    {"Tengen Rambo-1", 64, 0, 128, 128, "8000=20 8001=1 8000=28 8001=9 8000=2F 8001=5 8000=26 8001=3 A000=1", "3 0 5 15|1 9 0 0 0 0 0 0|0011"},
    {"IREM H3001", 65, 0, 256, 128, "8000=3 A000=4 C000=5 B000=9 9001=80", "3 4 5 31|9 1 2 3 4 5 6 7|0011"},
    {"TXC 22211", 132, 0, 64, 32, "4102=5 4103=0 4100=0 8000=0", "4 5 6 7|8 9 10 11 12 13 14 15|0011"},
};

static void teste_classe() {
    std::printf("bancos\n");
    int n = 0;
    for (const Caso& k : kCasos) {
        auto c = abrir(k.mapper, k.sub, k.prg, k.chr);
        escritas(*c, k.escritas);
        const std::string r = bancos(*c);
        CONFERE(r == k.esperado, "%s (%d): %s\n        esperado %s", k.nome, k.mapper, r.c_str(), k.esperado);
        n++;
    }
    std::printf("  %d casos\n", n);

    std::printf("IRQ por ciclo\n");
    struct Irq { const char* nome; int mapper; const char* escritas; uint32_t ciclos; const char* ack; };
    static const Irq irqs[] = {
        // VRC4: recarga $F0, modo ciclo: 15 subidas até $FF e a 16ª gera.
        {"VRC4 (ciclos)", 23, "F000=0 F001=F F002=6", 16, "F003=0"},
        // O mesmo pelas linhas: a 1ª subida sai no ciclo 114 (341 pontos ÷ 3), e as outras a cada 341 pontos.
        {"VRC4 (linhas)", 23, "F000=E F001=F F002=2", 228, "F003=0"},
        {"VRC6", 24, "F000=F0 F001=6", 16, "F002=0"},
        {"VRC7", 85, "E008=F0 F000=6", 16, "F008=0"},
        {"VRC3", 73, "8000=C 9000=F A000=F B000=F C000=2", 4, "D000=0"},
        {"FME-7", 69, "8000=E A000=64 8000=F A000=0 8000=D A000=81", 101, "A000=0"},
        {"Namco 163", 19, "5000=9B 5800=FF", 100, "5000=0"},
        {"Bandai FCG", 153, "800B=64 800C=0 800A=1", 101, "800A=0"},
        {"SS88006", 18, "E000=4 E001=6 E002=0 E003=0 F000=0 F001=1", 100, "F001=0"},
        {"IREM H3001", 65, "9005=0 9006=64 9004=0 9003=80", 100, "9003=0"},
        {"Sunsoft 3", 67, "C800=0 C800=64 D800=10", 101, "D800=0"},
        {"Mapper 40", 40, "A000=0", 4096, "8000=0"},
        {"Mapper 42", 42, "E002=2", 0x6000, "E002=0"},
        {"Mapper 50", 50, "4120=1", 0x1000, "4120=0"},
    };
    for (const Irq& k : irqs) {
        auto c = abrir(k.mapper, 0, 128, 128);
        c->sincronizar(1000);
        escritas(*c, k.escritas);
        const uint32_t previsto = c->ate_irq(100000);
        c->avancar_ate(1000 + k.ciclos - 1);
        const bool cedo = c->irq;
        c->avancar_ate(1000 + k.ciclos);
        CONFERE(!cedo && c->irq && previsto == k.ciclos, "%s: IRQ %s, prevista em %u (esperado %u)", k.nome,
                cedo ? "cedo demais" : c->irq ? "na hora" : "não veio", previsto, k.ciclos);
        escritas(*c, k.ack);
        CONFERE(!c->irq, "%s: a IRQ não apagou", k.nome);
    }

    std::printf("IRQ por linha\n");
    for (int m : {4, 12, 44, 118, 119, 206}) {
        auto c = abrir(m, 0, 128, 128);
        escritas(*c, "C000=3 C001=0 E001=0");
        int linhas = 0;
        while (!c->irq && linhas < 20) c->linha(), linhas++;
        CONFERE(linhas == (m == 206 ? 20 : 4), "mapper %d: IRQ na linha %d", m, linhas);
    }
    {
        auto c = abrir(5, 0, 128, 128);
        escritas(*c, "5203=A 5204=80 5205=C8 5206=7B");
        uint8_t lo = 0, hi = 0, st = 0;
        CONFERE(c->ler(0x5205, 0, lo) && c->ler(0x5206, 0, hi) && (lo | hi << 8) == 200 * 123, "multiplicação do MMC5");
        for (int y = 0; y < 10; y++) c->comeco_linha(y, true);
        CONFERE(!c->irq, "MMC5: IRQ cedo demais");
        c->comeco_linha(10, true);
        CONFERE(c->irq && c->ler(0x5204, 0, st) && st == 0xC0 && !c->irq, "MMC5: IRQ da linha 10 (estado %02X)", st);
        c->comeco_linha(240, true);
        c->ler(0x5204, 0, st);
        CONFERE(st == 0, "MMC5: fora do quadro (%02X)", st);
        // ExRAM: no modo 2 o programa lê e escreve; no 3, só lê.
        escritas(*c, "5104=2 5C10=77 5104=3 5C10=11");
        CONFERE(c->ler(0x5C10, 0, st) && st == 0x77, "ExRAM do MMC5: %02X", st);
        // $6000 só aceita escrita com as duas chaves.
        CONFERE(c->prg_jan[0] && !c->prg_esc[0], "MMC5: a RAM começou aberta");
        escritas(*c, "5102=2 5103=1 5113=3");
        CONFERE(c->prg_esc[0] && c->prg_jan[0] == c->prg_ram.data() + 3 * 0x2000, "MMC5: banco 3 da RAM em $6000");
    }

    std::printf("proteção do Namco 163 e EEPROM da Bandai\n");
    {
        auto c = abrir(19, 0, 128, 128);
        escritas(*c, "F800=4D");
        CONFERE(c->prg_esc[0] && c->protegida == 0x0D, "Namco 163: proteção %X", c->protegida);
    }
    for (int m : {16, 159}) {
        auto c = abrir(m, m == 16 ? 5 : 0, 128, 128);
        auto linha = [&](int scl, int sda) { c->escrever(0x800D, (uint8_t)(scl << 5 | sda << 6)); };
        auto inicio = [&] { linha(0, 1), linha(1, 1), linha(1, 0), linha(0, 0); };
        auto fim = [&] { linha(0, 0), linha(1, 0), linha(1, 1); };
        auto lido = [&] { uint8_t v = 0; c->ler(0x6000, 0, v); return v >> 4 & 1; };
        const bool x24 = m == 159;  // 24C01: bit baixo primeiro
        auto manda = [&](uint8_t v) {
            for (int i = 0; i < 8; i++) { const int b = v >> (x24 ? i : 7 - i) & 1; linha(0, b), linha(1, b), linha(0, b); }
            linha(0, 1), linha(1, 1);
            const int ack = lido();
            linha(0, 1);
            return ack == 0;
        };
        auto recebe = [&] {
            uint8_t v = 0;
            for (int i = 0; i < 8; i++) { linha(0, 1), linha(1, 1); v |= (uint8_t)(lido() << (x24 ? i : 7 - i)); linha(0, 1); }
            linha(0, 1), linha(1, 1), linha(0, 1);
            return v;
        };
        bool ok = true;
        inicio();
        if (x24) ok = manda(0x25);  // endereço $25, escrita (bit 7 apagado)
        else ok = manda(0xA0) && manda(0x25);
        ok = manda(0x5A) && ok;
        fim();
        CONFERE(ok && c->prg_ram[0x25] == 0x5A, "EEPROM do %d: gravou %02X (%s)", m, c->prg_ram[0x25], ok ? "com ack" : "sem ack");
        inicio();
        if (x24) manda(0xA5);
        else manda(0xA0), manda(0x25), inicio(), manda(0xA1);
        const uint8_t v = recebe();
        fim();
        CONFERE(v == 0x5A, "EEPROM do %d: leu %02X", m, v);
    }

    std::printf("som dos cartuchos\n");
    struct Som { const char* nome; int mapper; const char* escritas; };
    static const Som sons[] = {
        {"VRC6 (pulso)", 24, "9000=7F 9001=80 9002=80"},
        {"VRC6 (dente de serra)", 24, "B000=20 B001=80 B002=80"},
        {"VRC7", 85, "9010=10 9030=80 9010=30 9030=10 9010=20 9030=18"},
        {"MMC5", 5, "5015=1 5000=BF 5002=80 5003=8"},
        {"Sunsoft 5B", 69, "C000=7 E000=3E C000=8 E000=F C000=0 E000=80"},
        {"Namco 163", 19, "E000=0 F800=C0 4800=F0 4800=F0 4800=F0 4800=F0 F800=F8 4800=0 4800=0 4800=40 4800=0 4800=F0 4800=0 4800=0 4800=F"},
    };
    for (const Som& k : sons) {
        auto c = abrir(k.mapper, 0, 128, 128);
        auto faixa = [&] {
            float a = 1e9f, b = -1e9f;
            for (int i = 0; i < 60000; i++) { const float s = c->som.passo(); a = std::min(a, s), b = std::max(b, s); }
            return b - a;
        };
        const float mudo = faixa();
        escritas(*c, k.escritas);
        const float toca = faixa();
        std::printf("  %-22s variação %.4f\n", k.nome, toca);
        CONFERE(mudo < 0.001f && toca > 0.02f && toca < 2.0f, "%s: variação %.4f (mudo %.4f)", k.nome, toca, mudo);
    }
}

// ------------------------------------------------------------------ arquivos estragados (D-394)
static void teste_cortado() {
    std::printf("ROM cortada\n");
    std::string erro;
    auto rom = montar(0, 0, 32, 8, 0);
    rom.resize(16 + 0x6000);  // faltam 8 KB do programa e a ROM de vídeo toda
    tomar_aviso();
    Cartucho c;
    CONFERE(c.carregar(rom, erro), "a ROM cortada não abriu: %s", erro.c_str());
    CONFERE(!tomar_aviso().empty(), "a ROM cortada abriu sem aviso");
    CONFERE(c.prg.size() == 0x8000 && c.chr.size() == 0x2000 && c.prg[0x5FFF] == rom.back() && c.prg[0x6000] == 0xFF, "tamanhos da ROM cortada");
    rom = montar(0, 0, 32, 8, 0);
    rom[4] = 0;  // cabeçalho sem o tamanho do programa: vale o que está no arquivo
    CONFERE(c.carregar(rom, erro) && c.prg.size() == 0x8000, "cabeçalho com tamanho zero");
    rom.resize(16);
    CONFERE(!c.carregar(rom, erro) && !erro.empty(), "só o cabeçalho não é jogo");
}

// ------------------------------------------------------------------ ao acaso
static void teste_acaso() {
    uint32_t s = 12345;
    auto sorteio = [&] { s ^= s << 13, s ^= s >> 17, s ^= s << 5; return s; };
    int n = 0;
    for (int m = 0; m < 256; m++) {
        if (!Cartucho::mapper_conhecido(m)) continue;
        n++;
        for (int volta = 0; volta < 4; volta++) {
            const int prg = 32 << (volta & 3), chr = volta == 1 ? 0 : 32 << volta;
            const int f6 = volta == 2 ? 1 : volta == 3 ? 8 : 0;
            auto a = abrir(m, volta == 3 ? 1 : 0, prg, chr, f6);
            uint32_t ciclo = 0;
            a->sincronizar(0);
            auto mexer = [&](Cartucho& c, uint32_t r1, uint32_t r2) {
                // Endereços comuns dos registradores e, às vezes, qualquer um.
                uint32_t end = (r1 & 7) ? 0x8000 | (r1 & 0x7007 << 0) | (r1 >> 4 & 0x18) : 0x4020 + r1 % (0x10000 - 0x4020);
                if ((r1 & 0x700000) == 0x100000) end = 0x5000 | (r1 & 0x7FF);
                if ((r1 & 0x700000) == 0x200000) end = 0x6000 | (r1 & 0x1FFF);
                c.escrever(end, (uint8_t)r2);
                uint8_t v = 0;
                c.ler(0x4020 + (r2 >> 8) % (0x10000 - 0x4020), 0x40, v);
                if (c.tem_trava) c.padrao_lido((r2 >> 9 & 0x1FFF));
                if (c.e_96) c.tela_lida(r2 >> 7 & 0xFFF);
                c.comeco_linha((int)(r2 >> 20 & 0xFF), r1 & 0x800);
                c.linha();
            };
            auto dentro = [&](const Cartucho& c) {
                auto em = [](const uint8_t* p, size_t t, const std::vector<uint8_t>& v) { return p >= v.data() && p + t <= v.data() + v.size(); };
                bool ok = true;
                for (int i = 0; i < 5; i++) {
                    const uint8_t* p = c.prg_jan[i];
                    ok &= !p || em(p, 0x2000, c.prg) || em(p, 0x2000, c.prg_ram);
                    ok &= !c.prg_esc[i] || em(p, 0x2000, c.prg_ram);
                }
                for (int i = 1; i < 5; i++) ok &= c.prg_jan[i] != nullptr;
                uint32_t soma = 0;
                for (int i = 0; i < 8; i++) soma += c.chr_jan[i][0] + c.chr_jan[i][0x3FF];  // o ASan confere
                for (int i = 0; i < 4; i++) soma += c.tela_jan[i][0] + c.tela_jan[i][0x3FF];
                for (int i = 0; i < 8; i++) ok &= !c.chr_esc[i] || !em(c.chr_jan[i], 0x400, c.prg);
                return ok && soma < 0xFFFFFFFFu;
            };
            bool ok = true, irq_ok = true;
            for (int i = 0; i < 600 && ok; i++) {
                mexer(*a, sorteio(), sorteio());
                ok = dentro(*a);
                const uint32_t passo = sorteio() % 400 + 1;
                const bool antes = a->irq;
                const uint32_t ate = a->ate_irq(passo);
                if (ate > 1) a->avancar_ate(ciclo + ate - 1), irq_ok &= a->irq == antes;
                a->avancar_ate(ciclo + ate);
                if (ate < passo && !antes) irq_ok &= a->irq;
                ciclo += ate;
                (void)a->som.passo();
            }
            CONFERE(ok, "mapper %d (volta %d): janela fora da memória", m, volta);
            CONFERE(irq_ok, "mapper %d (volta %d): ate_irq() errou o ciclo", m, volta);
            // Estado: outro cartucho igual, com o estado deste, continua do mesmo jeito.
            std::vector<uint8_t> e1, e2;
            { nes::Serial x(e1); a->estado(x); }
            auto b = abrir(m, volta == 3 ? 1 : 0, prg, chr, f6);
            { nes::Serial x(e1.data(), e1.size()); b->estado(x); CONFERE(x.ok(), "mapper %d: estado não carregou", m); }
            b->sincronizar(ciclo);
            CONFERE(bancos(*a) == bancos(*b), "mapper %d (volta %d): %s depois do estado: %s", m, volta, bancos(*a).c_str(), bancos(*b).c_str());
            for (int i = 0; i < 100; i++) {
                const uint32_t r1 = sorteio(), r2 = sorteio();
                mexer(*a, r1, r2), mexer(*b, r1, r2);
                ciclo += 50;
                a->avancar_ate(ciclo), b->avancar_ate(ciclo);
            }
            e1.clear();
            { nes::Serial x(e1); a->estado(x); }
            { nes::Serial x(e2); b->estado(x); }
            CONFERE(e1 == e2 && bancos(*a) == bancos(*b), "mapper %d (volta %d): o estado não continuou igual", m, volta);
        }
    }
    std::printf("ao acaso: %d mappers\n", n);
    auto c = std::make_unique<Cartucho>();
    std::string erro;
    CONFERE(c->carregar(montar(254, 0, 32, 8), erro) && c->prg_jan[1], "um mapper que não conhecemos tem de abrir assim mesmo");
}

// ------------------------------------------------------------------ programas
static bool ler(const std::string& c, std::vector<uint8_t>& d) {
    std::ifstream f(c, std::ios::binary);
    if (!f) return false;
    d.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}

static bool teste_roms(const std::string& pasta) {
    std::vector<uint8_t> d;
    std::string erro;
    int achados = 0;
    // blargg: $6000 = resultado (0 = passou). O 4 mede pontos da PPU dentro da linha e o 6 é da outra revisão do MMC3.
    for (const char* nome : {"mmc3_1_clocking", "mmc3_2_details", "mmc3_3_a12", "mmc3_5_mmc3"}) {
        if (!ler(pasta + "/" + nome + ".nes", d)) continue;
        achados++;
        nes::Console n;
        n.configurar(nes::ModoCpu::Tradutor, true);
        CONFERE(n.carregar(d, erro), "%s: %s", nome, erro.c_str());
        int q = 0;
        for (; q < 600 && !n.parado(); q++) {
            n.quadro();
            if (n.espiar(0x6001) == 0xDE && n.espiar(0x6000) < 0x80) break;
        }
        if (n.parado()) std::printf("%s\n", n.relatorio().c_str());
        CONFERE(!n.parado() && q < 600 && n.espiar(0x6000) == 0, "%s: resultado %d em %d quadros", nome, n.espiar(0x6000), q);
        std::printf("  %s: %d\n", nome, n.espiar(0x6000));
    }
    // Código rodando na ExRAM do MMC5: as barras de cor andam, e a tela não pode ficar parada nem vazia.
    if (ler(pasta + "/mmc5exram.nes", d)) {
        achados++;
        nes::Console n;
        n.configurar(nes::ModoCpu::Tradutor, true);
        CONFERE(n.carregar(d, erro), "mmc5exram: %s", erro.c_str());
        auto conta = [&] { int k = 0; for (int i = 0; i < 256 * 240; i++) k += (n.imagem()[i] & 0xFFFFFF) != 0; return k; };
        for (int q = 0; q < 60; q++) n.quadro();
        const std::vector<uint32_t> a(n.imagem(), n.imagem() + 256 * 240);
        const int acesos = conta();
        for (int q = 0; q < 7; q++) n.quadro();
        CONFERE(!n.parado() && acesos > 3000 && !std::equal(a.begin(), a.end(), n.imagem()), "mmc5exram: %d pontos acesos", acesos);
        std::printf("  mmc5exram: %d pontos acesos\n", acesos);
    }
    // Holy Mapperel: os resultados ficam na página zero (endereços no map.txt dele).
    std::vector<std::string> hm;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(pasta + "/mapperel", ec))
        if (e.path().extension() == ".nes") hm.push_back(e.path().string());
    std::sort(hm.begin(), hm.end());
    for (const std::string& c : hm) {
        ler(c, d);
        achados++;
        nes::Console n;
        n.configurar(nes::ModoCpu::Tradutor, false);
        const std::string nome = std::filesystem::path(c).filename().string();
        CONFERE(n.carregar(d, erro), "%s: %s", nome.c_str(), erro.c_str());
        const int mapper = std::atoi(nome.c_str() + 1);
        for (int q = 0; q < 700; q++) n.quadro();
        const int prg = n.ler_ram(0x1F), chr = n.ler_ram(0x20);
        // O MMC1 e o MMC3 daqui deixam a RAM sempre ligada (o README do teste diz o porquê: os jogos do MMC6).
        const bool prg_ok = prg == 0 || (mapper == 1 && (prg == 0x10 || prg == 0x50)) || ((mapper == 4 || mapper == 118) && prg == 0x20);
        CONFERE(n.ler_ram(0x15) == mapper && n.ler_ram(0x1A) == 0 && n.ler_ram(0x1E) == 0 && prg_ok && chr == 0,
                "%s: mapper %d, CHR %02X, RAM %02X, PRG %02X, IRQ e bancos %02X", nome.c_str(), n.ler_ram(0x15), n.ler_ram(0x1A),
                n.ler_ram(0x1E), prg, chr);
    }
    std::printf("  Holy Mapperel: %zu ROMs\n", hm.size());
    return achados > 0;
}

int main(int argc, char** argv) {
    const std::string pasta = argc > 1 ? argv[1] : "tests/externos", parte = argc > 2 ? argv[2] : "";
    auto roda = [&](const char* p) { return parte.empty() || parte == p; };
    if (roda("classe")) teste_classe();
    if (roda("acaso")) teste_cortado(), teste_acaso();
    if (roda("roms") && !teste_roms(pasta) && parte == "roms") {
        std::printf("ROMs ausentes em %s: rode tests/baixar-externos.sh (pulado)\n", pasta.c_str());
        return 77;
    }
    std::printf(falhas ? "%d falha(s)\n" : "tudo certo\n", falhas);
    return falhas ? 1 : 0;
}
