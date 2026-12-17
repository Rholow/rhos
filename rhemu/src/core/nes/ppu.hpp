// RH-Emu — PPU do NES (2C02) por linha (D-51): a linha é desenhada inteira no fim dela, com o v/t/x
// ("loopy") certinho entre as linhas. Sprite 0 e overflow saem na linha (até uma linha de atraso).
#pragma once
#include <cstdint>
#include <vector>

namespace rhemu::nes {

class Serial;

class Ppu {
public:
    Ppu();
    // Mapa de vídeo: CHR em 8 janelas de 1 KB e as 4 telas (nametables) de 1 KB.
    uint8_t* chr[8] = {};
    bool chr_ram = false;
    uint8_t* tela[4] = {};

    void reiniciar();
    uint8_t ler_reg(uint32_t reg);           // $2000–$2007 (já espelhado)
    void esc_reg(uint32_t reg, uint8_t v);
    void esc_oam_dma(const uint8_t* pagina256);

    // Linha visível (0–239) ou pré-render (261): desenha / avança o v. Devolve se o render está ligado.
    void linha_visivel(int y);
    void linha_pre_render();
    void comecar_vblank();   // linha 241
    void terminar_vblank();  // linha 261, ponto 1
    bool render_ligado() const { return (mask_ & 0x18) != 0; }
    bool nmi = false;        // pedido de NMI (o console consome)

    const uint32_t* imagem() const { return imagem_.data(); }  // 256×240 XRGB8888
    void estado(Serial& s);

private:
    uint8_t ler_vram(uint32_t a);
    void esc_vram(uint32_t a, uint8_t v);
    void incrementar_y();

    uint8_t ctrl_ = 0, mask_ = 0, status_ = 0, oam_addr_ = 0, buffer_ = 0, aberto_ = 0;
    uint16_t v_ = 0, t_ = 0;
    uint8_t x_ = 0;
    bool w_ = false;
    uint8_t oam_[256] = {};
    uint8_t paleta_[32] = {};
    std::vector<uint32_t> imagem_;
    uint32_t cores_[64];
};

}  // namespace rhemu::nes
