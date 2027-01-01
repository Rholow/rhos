// RH-Emu — GPU do PlayStation (S4b, D-84): comandos do GP0 e GP1, tempo das linhas e a imagem da tela. As regras vêm
// do ares (ISC, third_party/ares/ORIGEM.md); aqui os comandos são desenhados na hora e o tempo deles vira "ocupada
// até", e as linhas andam em saltos (a GPU fica para trás e alcança a CPU quando alguém olha).
#pragma once
#include <cstdint>

#include "../otimiza.hpp"
#include "desenho.hpp"
#include "irq.hpp"

namespace rhemu::ps1 {

class Tempos;

class Gpu {
public:
    static constexpr int kLargMax = 640, kAltMax = 512;
    enum Modo : uint8_t { Normal, ParaVram, DaVram };

    // O tempo da GPU é contado em quartos de ciclo dela: a linha do NTSC tem 3.412,5 ciclos e a meia-linha do
    // vídeo entrelaçado, metade disso.
    struct Estado {
        Modo modo;
        uint32_t fila[16];          // palavras do comando que está chegando
        uint8_t na_fila;
        bool polilinha;             // depois do primeiro trecho: o próximo valor pode ser o fim
        uint32_t espera[64];        // chegaram durante uma leitura da VRAM
        uint8_t esperando;
        uint16_t cx, cy, cl, ca, px, py;  // cópia em andamento
        bool meia;                  // a última palavra da cópia só tinha metade dentro da linha
        uint16_t linha_copia[1024];
        // E1–E6
        uint16_t pagina;            // bits 0–13 do E1
        bool y2_liga;
        uint32_t janela, area1, area2, desloc;
        bool poe_mascara, confere_mascara;
        uint16_t pal_x, pal_y;
        // GP1
        bool irq, desligada;
        uint8_t dma_dir;
        uint16_t inicio_x, inicio_y, x1, x2, y1, y2;
        uint8_t modo_tela;          // bits 0–7 do GP1(08)
        uint32_t lido;              // GPUREAD
        // tempo
        uint64_t base_cpu, base_q;  // ponto de troca entre NTSC e PAL
        uint64_t q_linha;           // começo da linha atual
        uint64_t ocupada, fila_ate; // desenhando até; e quando o último comando sai da fila
        uint16_t linha;
        bool campo, campo_tela, em_hblank, em_vblank;
        uint32_t quadros;
        uint16_t larg, alt;         // da imagem que está sendo montada
        bool entrelacada;
    } e{};
    Desenho desenho;

    PuloTrocas* pulo = nullptr;                 // D-476; do núcleo
    bool pulou_tela() const { return pulou_; }  // a imagem deste quadro é a do anterior

    Gpu(Irq& i, Tempos& t) : irq_(i), tempos_(t) {}
    void reiniciar();
    void andar(uint64_t t) {
        if (t >= prox_) andar_eventos(t);
    }
    void estado_mudou() { calcular_proxima(); }  // depois de carregar um estado

    void gp0(uint32_t v, uint64_t t);
    void gp1(uint32_t v, uint64_t t);
    uint32_t ler_gp0(uint64_t t);
    uint32_t estado(uint64_t t) const;
    bool pede_dma(uint64_t t) const;
    bool aceita_lista(uint64_t t) const { return fila_vazia(t); }
    // Quando a fila de comandos esvazia (a lista do DMA espera por isso).
    uint64_t quando_livre() const { return cpu_de(e.fila_ate); }

    bool pal() const { return e.modo_tela & 8; }
    bool hblank(uint64_t t) const { return quartos(t) - e.q_linha >= 4ull * e.x2; }
    bool vblank() const { return e.linha < e.y1 || e.linha >= e.y2; }
    uint64_t proxima_borda() const { return prox_; }
    uint64_t proximo_vblank() const;      // nunca depois do verdadeiro
    uint64_t proximo_quadro() const;
    uint64_t quando_hblank(uint32_t n) const;
    uint64_t pontos(uint64_t t) const { return quartos(t) / (4u * divisor()); }
    uint64_t quando_ponto(uint64_t p) const { return cpu_de(p * 4 * divisor()); }

    const uint32_t* tela() const { return tela_; }
    double quadros_por_segundo() const { return pal() ? 49.76 : 59.826; }

private:
    uint64_t quartos(uint64_t t) const { return e.base_q + (pal() ? (t - e.base_cpu) * 44 / 7 : (t - e.base_cpu) * 715909 / 112896); }
    uint64_t cpu_de(uint64_t q) const {
        if (q <= e.base_q) return e.base_cpu;
        return e.base_cpu + (pal() ? ((q - e.base_q) * 7 + 43) / 44 : ((q - e.base_q) * 112896 + 715908) / 715909);
    }
    uint32_t divisor() const {
        static const uint8_t d[4] = {10, 8, 5, 4};
        return e.modo_tela & 0x40 ? 7 : d[e.modo_tela & 3];
    }
    uint32_t total_linhas() const { return e.modo_tela & 0x20 ? (pal() ? 313 : 263) : (pal() ? 314 : 263); }
    uint64_t tamanho_linha() const {
        const uint64_t q = pal() ? 13624 : 13650;
        return (e.modo_tela & 0x20) && e.linha + 1u == total_linhas() ? q / 2 : q;
    }
    bool entrelaca() const { return (e.modo_tela & 0x24) == 0x24; }
    uint8_t linha_na_tela() const {
        uint32_t l = e.inicio_y;
        if (!vblank()) l += entrelaca() ? (uint32_t)e.campo_tela : (uint32_t)(e.linha - e.y1);
        return l & 1;
    }
    bool fila_vazia(uint64_t t) const {
        if (e.modo == DaVram) return true;
        const uint32_t c = e.na_fila ? e.fila[0] >> 24 : 0;
        return quartos(t) >= e.fila_ate && !(c >= 0x20 && c <= 0x5F);
    }
    void andar_eventos(uint64_t t);
    void calcular_proxima();
    void fim_de_linha();
    void mostrar_linha();
    void executar(uint32_t v, uint64_t t);
    void limpar_fila();
    void subir_linha(uint32_t n);
    void copiar_vram();
    void desenhar(Comando& c, uint64_t t);
    void ocupar(uint32_t ciclos, uint64_t t);
    Comando base(uint8_t cmd) const;
    void pagina_da_textura(uint32_t v);
    uint32_t da_tela(uint32_t x, uint32_t y) const;
    void chegou_imagem(uint32_t x, uint32_t y, uint32_t l, uint32_t a);

    bool pulou_ = false;
    uint64_t prox_ = 0;  // tempo da CPU do próximo começo de HBlank ou fim de linha
    Irq& irq_;
    Tempos& tempos_;
    uint32_t tela_[kLargMax * kAltMax] = {};
};

}  // namespace rhemu::ps1
