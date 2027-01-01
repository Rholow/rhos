// RH-Emu — desenhista da GPU do PlayStation (S4b, D-84), por software. As regras dos triângulos, linhas,
// retângulos, texturas, misturas e custos vêm do ares (ISC, third_party/ares/ORIGEM.md), aqui com os laços
// separados por tipo de ponto. Um Comando leva tudo de que o desenho precisa: a ordem é a única coisa que importa.
#pragma once
#include <cstdint>

namespace rhemu::ps1 {

struct Vertice {
    int32_t x = 0, y = 0;
    int32_t u = 0, v = 0;
    int32_t r = 0, g = 0, b = 0;
};

struct Comando {
    uint8_t cmd = 0;            // 0x02 = preencher; 0x20–0x7F como no GP0
    bool pontilhar = false;     // dithering
    bool uma_linha_sim = false; // vídeo entrelaçado: não desenha nas linhas que estão na tela
    uint8_t linha_na_tela = 0;
    uint8_t mistura = 0;        // semitransparência 0..3
    bool confere_mascara = false, poe_mascara = false;
    uint8_t prof = 0;           // 0 = 4 bits, 1 = 8 bits, 2 e 3 = 15 bits
    bool vira_x = false, vira_y = false;
    int32_t ax1 = 0, ay1 = 0, ax2 = 0, ay2 = 0;  // área de desenho
    int32_t dx = 0, dy = 0;     // deslocamento
    int32_t pag_x = 0, pag_y = 0;
    int32_t pal_x = 0, pal_y = 0;
    uint8_t jan_mx = 0xFF, jan_my = 0xFF, jan_ox = 0, jan_oy = 0;  // janela de textura
    Vertice v[4];
    int32_t larg = 0, alt = 0;
};

class Desenho {
public:
    static constexpr int kLarg = 1024, kAlt = 512;

    // D-476: a figura não sai, mas a paleta que ela deixaria guardada fica.
    void so_paleta(const Comando& c) {
        if (c.cmd >= 0x20 && (c.cmd & 4) && (c.cmd < 0x40 || c.cmd >= 0x60)) carregar_paleta(c);
    }

    struct Estado {
        uint16_t vram[kLarg * kAlt];
        uint16_t clut[256];              // a GPU guarda a última paleta lida; escrever nela na VRAM não muda nada
        uint32_t clut4, clut8;
    } e{};

    Desenho();
    void reiniciar();
    void esquecer_paleta() { e.clut4 = e.clut8 = ~0u; }
    void executar(const Comando& c);
    static uint32_t custo(const Comando& c);  // em ciclos da GPU

private:
    template <int TEX, bool CRU, bool SEMI, bool PONT, bool SOMBRA> void triangulo(const Comando& c, const Vertice& a, const Vertice& b, const Vertice& d);
    template <int TEX, bool CRU, bool SEMI> void retangulo(const Comando& c);
    template <bool SEMI> void linha(const Comando& c);
    void poligono(const Comando& c);
    void preencher(const Comando& c);
    void carregar_paleta(const Comando& c);
    template <int TEX> uint16_t texel(const Comando& c, uint32_t u, uint32_t v) const;

    uint8_t tom_[17][512];  // [y&3][x&3] com dithering; 16 = sem: soma, limita e corta para 5 bits
};

inline int32_t com_sinal11(int32_t v) { return (int32_t)((uint32_t)v << 21) >> 21; }

}  // namespace rhemu::ps1
