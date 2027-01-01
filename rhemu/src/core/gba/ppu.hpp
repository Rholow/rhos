// RH-Emu — vídeo do Game Boy Advance (S4b, D-83), por linha. As regras (prioridades, janelas, misturas, mosaico,
// afins, sprites e as manias do aparelho) vêm do SkyEmu (MIT, third_party/skyemu/ORIGEM.md), que desenha ponto a
// ponto; aqui a linha sai em trechos, um por mudança de registrador no meio dela.
#pragma once
#include <cstdint>

namespace rhemu::gba {

class Ppu {
public:
    static constexpr int kLargura = 240, kAltura = 160;

    // O que entra no estado salvo.
    struct Estado {
        uint8_t pal[0x400], vram[0x18000], oam[0x400];
        uint16_t reg[0x30];             // 0x00–0x5F como foram escritos
        int32_t ax[2], ay[2];           // referência dos fundos afins na linha
        uint8_t mudou_x[2], mudou_y[2];
        uint16_t hist[3];               // DISPCNT das últimas linhas: ligar um fundo demora
        uint8_t mosaico_y;
        int16_t y, x;                   // linha atual e primeiro ponto ainda não desenhado
        uint16_t obj_cor[kLargura];     // sprites da próxima linha; bit 15 = nada
        uint8_t obj_info[kLargura];     // prioridade | 4 = semitransparente | 8 = janela de sprites
    } e{};

    bool sem_imagem = false;   // D-476

    void reiniciar();
    void escrever(uint32_t off, uint16_t v);  // registrador já desenhado até agora
    void comecar_linha(int y);
    void desenhar_ate(int x);
    void fim_linha();                         // começo do HBlank
    const uint32_t* tela() const { return tela_; }

private:
    void preparar_sprites(int y);
    void fundo_texto(int bg, int x0, int x1);
    void fundo_afim(int bg, int modo, int x0, int x1);
    void janelas(int x0, int x1);
    void compor(int x0, int x1, const uint8_t* ordem, int n);
    uint16_t cor(uint32_t i) const { return (uint16_t)((e.pal[i * 2] | e.pal[i * 2 + 1] << 8) & 0x7FFF); }
    uint16_t v16(uint32_t a) const { return (uint16_t)(e.vram[a] | e.vram[a + 1] << 8); }

    uint32_t tela_[kLargura * kAltura] = {};
    uint16_t bg_[4][kLargura];
    uint8_t jan_[kLargura];
};

}  // namespace rhemu::gba
