// RH-Emu — cartucho do Nintendo 64 (Prompt 5 da v0.3, D-123): ordem dos bytes e chip de segurança (CIC), saves (EEPROM,
// SRAM, FlashRAM), relógio, e o PIF, que fala com os controles, o Controller Pak e a EEPROM. O PIF e o CIC são em HLE:
// nenhuma ROM do console é usada. Derivado do ares (ISC, origem.md).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rhemu::n64 {

enum class TipoSave : uint8_t { Nenhum, Eeprom512, Eeprom2k, Sram, Flash };

// Os saves num arquivo só, na ordem dos .srm dos outros programas.
struct Saves {
    uint8_t eeprom[0x800];
    uint8_t pak[4][0x8000];      // Controller Pak de cada controle
    uint8_t sram[0x8000];
    uint8_t flash[0x20000];
};
struct ControleN64 {
    uint16_t botoes = 0;         // A B Z Start ↑ ↓ ← → 0 0 L R C↑ C↓ C← C→
    int8_t x = 0, y = 0;
    bool ligado = false;
};

struct InfoRom {
    uint32_t semente = 0x3F;     // do CIC
    int cic = 6102;
    bool pal = false, relogio = false;
    TipoSave save = TipoSave::Nenhum;
    std::string id, nome;
};
// Deixa a ROM na ordem do console (.z64) e descobre o resto. Falso = não é uma ROM de N64.
bool preparar_rom(std::vector<uint8_t>& rom, InfoRom& info);

class Pif {
public:
    struct Estado {
        uint8_t ram[64];
        uint8_t skip[5], onde[5];   // canais do joybus
        uint8_t eeprom_ocupada, relogio_trava;
        uint8_t relogio_ctl[2];
        int64_t relogio_desvio;     // segundos entre o relógio do jogo e o do aparelho
    } e{};
    InfoRom info;
    Saves* saves = nullptr;
    ControleN64 controle[4];
    // Prompt 4 (D-504): Rumble Pak no lugar do Controller Pak (os dados do Controller Pak ficam guardados). motor: o último
    // valor mandado ao Rumble Pak de cada controle (fora do estado salvo: o jogo manda de novo).
    bool rumble = false;
    uint8_t motor[4] = {};

    void reiniciar();
    void escreveu(bool dma);        // a RAM do PIF mudou
    void vai_ler();                 // antes de um DMA de leitura
    uint32_t demora() const;        // ciclos do RCP da conversa com os controles
    static void formatar_pak(uint8_t* p);

private:
    int conversa(int canal, int env, int rec, const uint8_t* in, uint8_t* out);
    int cartucho(int env, int rec, const uint8_t* in, uint8_t* out);
    void relogio(uint8_t* out) const;
};

class FlashN64 {
public:
    struct Estado { uint8_t modo, apagar; uint16_t setor; uint8_t pagina[128]; } e{};
    uint8_t* mem = nullptr;
    void reiniciar();
    uint16_t ler(uint32_t o) const;          // 16 bits
    void escrever(uint32_t o, uint16_t v);
    void comando(uint32_t v);
};
}  // namespace rhemu::n64
