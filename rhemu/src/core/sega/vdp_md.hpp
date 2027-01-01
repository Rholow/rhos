// RH-Emu — VDP do Mega Drive (Yamaha YM7101; S4b, D-82), derivado do ares/md/vdp (ISC, Copyright (c) 2004-2025
// ares team, Near et al; third_party/ares/LICENSE e ORIGEM.md): os mesmos registradores, contadores, interrupções,
// vagas de acesso à VRAM, sprites e prioridades. A diferença é a forma: o ares anda vaga por vaga; aqui o VDP anda
// por eventos da linha e desenha a linha em pedaços (só quando algo muda no meio dela), para caber no Switch.
#pragma once
#include <cstdint>

namespace rhemu::sega {

constexpr uint32_t kCiclosLinhaMd = 3420;  // ciclos mestres por linha

class VdpMd {
public:
    // Ligação com o console.
    void* usuario = nullptr;
    uint16_t (*ler_barramento)(void*, uint32_t endereco) = nullptr;  // DMA do 68000 para o VDP

    void reiniciar(bool pal);
    // Anda até o ciclo mestre `t` (sem ir além).
    void andar(uint64_t t);
    uint64_t agora() const { return e_.agora; }
    uint64_t proximo_evento() const { return e_.prox; }
    // O próximo evento pode pedir uma interrupção do 68000?
    bool evento_com_irq() const;

    // Acesso do 68000 no ciclo `t`; devolvem em que ciclo o acesso terminou (a DMA e a FIFO cheia seguram a CPU).
    uint16_t ler(uint32_t endereco, uint64_t& t);
    void escrever(uint32_t endereco, uint16_t v, uint64_t& t);

    int nivel_irq() const {
        if (e_.v_pend && (e_.reg[1] & 0x20)) return 6;
        if (e_.h_pend && (e_.reg[0] & 0x10)) return 4;
        return 0;
    }
    void aceitar_irq(int nivel);
    bool int_z80() const { return e_.int_z80; }

    // Quadro pronto (no começo do retraço): os pixels XRGB, com kLargura pixels por linha.
    static constexpr int kLargura = 320, kAltura = 480;
    bool quadro_pronto = false;
    bool sem_imagem = false;   // D-476
    bool entrelacado() const { return (e_.reg[12] & 6) == 6 || e_.entrelaca; }
    const uint32_t* tela() const { return tela_[1 - atual_]; }
    int largura() const { return larg_pronta_; }
    int altura() const { return alt_pronta_; }

    uint32_t tamanho_estado() const { return sizeof(Estado); }
    void salvar(void* p) const;
    void carregar(const void* p);

private:
    struct Sprite { uint16_t y; uint8_t larg, alt, elo; };
    struct Estado {
        uint64_t agora, prox, linha_ini;
        uint8_t fase;           // próximo evento da linha
        uint8_t reg[32];
        uint8_t vram[0x10000];
        uint16_t cram[64], vsram[40];
        Sprite sat[80];
        // porta de controle
        uint32_t endereco;
        uint8_t alvo, meio, pendente;
        uint16_t leitura;       // último valor lido (barramento aberto)
        // DMA
        uint32_t dma_fonte;
        uint16_t dma_tam, dma_dado;
        uint8_t dma_espera;
        // FIFO: quando cada escrita termina
        uint64_t fifo[4];
        uint16_t fifo_dado;
        // contadores e interrupções
        uint16_t v, topo;
        uint8_t h_conta, h_pend, v_pend, v_virou, vblank, hblank, campo, int_z80, pal, h40, trava_hv;
        uint16_t hv;
        uint8_t estouro, colisao, mascara_ant;
        uint8_t linha_h40, v30, entrelaca;
    };

    bool visivel() const { return e_.v < (e_.v30 ? 240 : 224); }
    bool ligada() const { return (e_.reg[1] & 0x40) != 0; }
    bool im2() const { return (e_.reg[12] & 6) == 6; }
    int largura_linha() const { return e_.linha_h40 ? 320 : 256; }
    void evento();
    void marcar_prox();
    void subir_v();
    void conferir_vblank();
    void fim_de_quadro();
    uint32_t hc() const;
    uint64_t proxima_vaga(uint64_t t) const;
    void trabalhos(uint64_t t);

    void controle(uint16_t v, uint64_t& t);
    void registrador(uint32_t r, uint8_t v);
    void dado(uint16_t v, uint64_t& t);
    void esc_alvo(uint16_t v);
    uint16_t ler_dado(uint64_t& t);
    uint16_t status(uint64_t t);
    void dma_carga(uint64_t& t);
    void esc_vram8(uint32_t end, uint8_t v);
    void sat_mudou(uint32_t end);
    void esc_cram(uint32_t i, uint16_t v);
    void cor(uint32_t i);

    void pre_mudanca();             // desenha até agora, antes de algo que muda a imagem
    void desenhar_ate(int x);
    void camada(int qual, uint8_t* buf, int x0, int x1);
    void janela(uint8_t* buf, int x0, int x1);
    void blocos(uint8_t* p, uint32_t entrada, uint32_t y) const;
    void sprites();
    void preparar_linha();

    Estado e_{};
    // Linha atual (refeita no começo de cada linha)
    uint8_t spr_[512 + 16] = {};
    int desenhado_ = 0;
    uint32_t* saida_ = nullptr;

    uint32_t rgb_[3][64] = {};
    uint32_t tela_[2][kLargura * kAltura] = {};
    uint16_t larg_linha_[2][kAltura] = {};
    int atual_ = 0, larg_pronta_ = 320, alt_pronta_ = 224;
};

}  // namespace rhemu::sega
