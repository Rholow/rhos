// RH-Emu — o que fala por fio no Nintendo DS (D-125): firmware, tela de toque, energia, relógio e o save do cartucho.
// Escrito aqui, pela documentação pública (GBATEK).
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace rhemu::nds {

uint32_t crc16(uint32_t crc, const uint8_t* p, size_t n);

// Barramento SPI do ARM7: 0 = energia, 1 = firmware, 2 = tela de toque.
class Spi {
public:
    static constexpr uint32_t kTamFirmware = 0x40000;
    void reiniciar() { e = {}; }
    // Firmware nosso: só os ajustes do usuário e a calibração; ou o do dono, se `dono` tiver 256 ou 512 KB.
    void montar_firmware(std::vector<uint8_t> dono, uint32_t idioma, const std::u16string& apelido);
    const uint8_t* ajustes() const;                          // os 70h bytes que o console copia para 27FFC80h
    uint8_t trocar(uint32_t aparelho, uint8_t v, bool segura);   // manda um byte e recebe outro
    void tocar(bool sim, int x, int y) { e.toca = sim, e.x = (uint16_t)x, e.y = (uint16_t)y; }

    struct Estado {
        uint32_t end, n;         // byte da transferência
        uint8_t comando, liberado, reg_energia, toca;
        uint8_t energia[8];
        uint16_t x, y, amostra;
        uint8_t fase, sobra;
    } e{};
    std::vector<uint8_t> firmware;
};

// Relógio S-35180 nos três fios de 4000138h.
class Relogio {
public:
    void reiniciar() { e = {}, e.situacao1 = 2; }
    uint16_t ler() const { return e.reg; }
    void esc(uint16_t v, uint16_t masc);
    struct Estado {
        uint64_t entra, sai;
        uint16_t reg;
        uint8_t bits, comando, situacao1, situacao2, alarme[6], ajuste, livre;
    } e{};
};

// Memória do cartucho. O tipo sai do primeiro comando de escrita (ou do save que já existe, ou da opção save=).
class Save {
public:
    enum Tipo : uint8_t { Nenhum, Eep512, Eep8k, Fram32k, Eep64k, Eep128k, Flash256k, Flash512k, Flash1m, Descobrir, kTipos };
    static constexpr uint32_t kTam[kTipos] = {0, 0x200, 0x2000, 0x8000, 0x10000, 0x20000, 0x40000, 0x80000, 0x100000, 0x100000};
    void abrir(Tipo t);
    void reiniciar() { e = {}; }
    std::span<uint8_t> memoria();      // para o arquivo de save
    uint8_t trocar(uint8_t v, bool segura);
    void soltar();                      // fim da transferência
    const char* nome() const;

    struct Estado { uint32_t n, end; uint8_t comando, liberado, situacao, sobra; uint32_t quantos; uint8_t fila[264]; } e{};
    Tipo tipo = Descobrir;
    std::vector<uint8_t> mem;

private:
    uint32_t bytes_end() const { return tipo == Eep512 ? 1 : tipo <= Eep64k ? 2 : 3; }
    void olhar_o_que_veio();
    void escolher(uint32_t bytes, uint32_t dados);
    void gravar();
};

// KEY1 (Blowfish com a tabela da BIOS do ARM7 do dono): só para a área segura ainda cifrada.
bool abrir_area_segura(uint8_t* area, size_t n, uint32_t codigo, std::span<const uint8_t> bios7);

}  // namespace rhemu::nds
