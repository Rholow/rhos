// RH-Emu — vídeo do Saturn (D-135): o VDP2, que junta os fundos com o quadro do VDP1. Aqui ficam os registradores e a ficha de
// cada linha; a conta de cada ponto é uma só (vdp2_conta.inc) para o processador e para a placa. Escrito aqui, pelo manual.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace rhemu::sat {

constexpr uint32_t kVram2 = 0x80000, kCram = 0x1000, kQuadro1 = 0x40000;

// O quadro pronto para a conta.
struct Quadro2 {
    int larg = 320, alt = 0;           // alt: linhas deste campo
    std::vector<int32_t> linhas, x, cor;
    const uint8_t *vram = nullptr, *quadro = nullptr;   // na ordem do console (big-endian)
    int ver_cor = -1, ver_coef = -1;   // última cópia das cores e da tabela de coeficientes
};

class Vdp2 {
public:
    struct Estado {
        uint16_t r[0x90];
        uint8_t cram[kCram];
        // o que anda de linha em linha
        uint32_t xs[2], ys[2], xinc[2], yac[2], mos_y[2], lsa[2], n23[2], mos23[2], vcant[2], jlin[2], fundo, lc;
        int32_t rxst[2], ryst[2];
        uint32_t rka[2], cor_fundo, cor_lc, mos_v;
        uint8_t jy[2], jfim[2];   // dentro da janela na vertical; já passou do fim
        uint8_t rler[2], cram_mudou;
    } e{};

    void reiniciar() { e = {}; e.cram_mudou = 1; }
    uint16_t ler(uint32_t o) const { return e.r[(o & 0x1FF) >> 1 < 0x90 ? (o & 0x1FF) >> 1 : 0]; }
    void esc(uint32_t o, uint16_t v);
    // A memória de cores: no modo 0 as duas metades são a mesma; no de 24 bits, uma palavra vai para cada metade.
    uint32_t onde_cor(uint32_t o) const { return e.r[7] >> 13 & 1 ? (o >> 1 & 0x7FE) | (o & 2) << 10 : o & (kCram - 2); }
    uint16_t ler_cram(uint32_t o) const { o = onde_cor(o); return (uint16_t)(e.cram[o] << 8 | e.cram[o + 1]); }
    void esc_cram(uint32_t o, uint16_t v) {
        o = onde_cor(o);
        const auto por = [&](uint32_t a) { if (e.cram[a] != v >> 8 || e.cram[a + 1] != (v & 255)) e.cram[a] = (uint8_t)(v >> 8), e.cram[a + 1] = (uint8_t)v, e.cram_mudou = 1; };
        por(o);
        if (!(e.r[7] >> 12 & 3)) por(o ^ 0x800);
    }

    bool ligado() const { return e.r[0] >> 15 & 1; }
    int entrelaco() const { return e.r[0] >> 6 & 3; }   // 3 = duplo
    int larg() const { return (e.r[0] & 1 ? 352 : 320) << (e.r[0] >> 1 & 1); }
    int alt(bool pal) const { const int v = e.r[0] >> 4 & 3; return v == 0 ? 224 : v == 1 || !pal ? 240 : 256; }

    void comecar(Quadro2& q);                 // antes da linha 0
    void contador(int linha);                 // a contagem vertical chegou nesta linha (com o campo, no entrelaçado duplo): janelas
    // Faz a ficha da linha. campo: 1 = as linhas ímpares do entrelaçado; tvm: modo do VDP1 (bit 0 = 8 bits, bit 1 = girado).
    void linha(Quadro2& q, int y, int campo, const uint8_t* vram, int tvm);

private:
    uint16_t R(uint32_t o) const { return e.r[o >> 1]; }
};

class DesenhistaVdp2 {
public:
    virtual ~DesenhistaVdp2() = default;
    virtual const char* nome() const = 0;
    virtual bool pela_placa() const { return false; }
    virtual bool falhou() const { return false; }
    virtual void desenhar(const Quadro2& q) = 0;    // começa; as memórias podem mudar depois
    virtual const uint32_t* pronto() = 0;           // larg × alt, 0xBBGGRR
    // D-402: as linhas de y0 a y1, com as fichas que já existem (o processador, na segunda thread, adianta a tela enquanto o jogo
    // anda).
    struct Fichas { const int32_t *linhas, *x, *cor; const uint8_t *vram, *quadro; int larg; };
    virtual bool aos_poucos() const { return false; }
    virtual void faixa(const Fichas&, int, int) {}
};
std::unique_ptr<DesenhistaVdp2> vdp2_software();
std::unique_ptr<DesenhistaVdp2> vdp2_placa();       // nulo = sem placa que sirva
int conferir_vdp2(DesenhistaVdp2& a, DesenhistaVdp2& b, uint32_t semente);

}  // namespace rhemu::sat
