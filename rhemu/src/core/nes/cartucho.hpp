// RH-Emu — cartucho do NES: iNES, mappers 0 (NROM), 1 (MMC1), 2 (UxROM), 3 (CNROM), 4 (MMC3) e 7 (AxROM).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rhemu::nes {

class Serial;

enum class Espelho : uint8_t { Horizontal, Vertical, Tela0, Tela1, Quatro };

class Cartucho {
public:
    bool carregar(const std::vector<uint8_t>& arquivo, std::string& erro);
    void reiniciar();
    void escrever(uint32_t end, uint8_t v);  // $8000–$FFFF
    void linha();                            // relógio de linha (IRQ do MMC3)
    void estado(Serial& s);

    int mapper = 0;
    bool bateria = false;
    std::vector<uint8_t> prg, chr, prg_ram, vram;
    bool chr_e_ram = false;

    // Bancos atuais: PRG em 4 janelas de 8 KB ($8000, $A000, $C000, $E000), CHR em 8 de 1 KB.
    uint32_t prg_banco[4] = {};
    uint32_t chr_banco[8] = {};
    Espelho espelho = Espelho::Horizontal;
    bool irq = false;

    uint8_t* prg_janela(int i) { return prg.data() + (size_t)prg_banco[i] * 0x2000; }
    uint8_t* chr_janela(int i) { return chr.data() + (size_t)chr_banco[i] * 0x400; }

private:
    void atualizar();
    Espelho espelho_cabecalho_ = Espelho::Horizontal;
    // registradores dos mappers
    uint8_t r_[8] = {};
    uint8_t shift_ = 0, cont_ = 0, controle_ = 0x0C, chr0_ = 0, chr1_ = 0, prg_reg_ = 0;
    uint8_t seletor_ = 0, latch_ = 0, contador_ = 0, espelho_reg_ = 0;
    bool recarga_ = false, irq_ligado_ = false;
};

}  // namespace rhemu::nes
