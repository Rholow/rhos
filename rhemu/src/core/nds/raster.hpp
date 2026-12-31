// RH-Emu — desenhista do 3D do Nintendo DS (D-126): corta os polígonos em trechos de linha e passa cada pixel por eles. A
// conta do pixel é uma só (raster_conta.inc), no processador e na placa.
#pragma once
#include <memory>

#include "geometria.hpp"
#include "video.hpp"

namespace rhemu::nds {

constexpr int kLarg3d = 256, kAlt3d = 192, kColunas = 8, kPorColuna = 32;
constexpr uint32_t kTamTex = 0x80000, kTamPal = 0x18000;

// O quadro pronto para a conta.
struct Trechos {
    std::vector<int32_t> trecho, poligono;   // S_TAM e P_TAM palavras cada
    int32_t quadro[36];
    // Por linha e coluna de 32 pixels, quais trechos passam, na ordem.
    std::vector<uint32_t> itens;
    uint32_t inicio[kAlt3d * kColunas + 1];
    void montar(const Quadro3d& q);
private:
    std::vector<uint32_t> celula_;
};

// As texturas de um desenho: as visões da VRAM ou a cópia que foi para a placa.
struct Texturas {
    const uint8_t *tex[kTamTex >> 14], *pal[kTamPal >> 14];
    uint32_t versao;
    Texturas() = default;
    Texturas(const Vram& v) : versao(v.versao_textura()) {
        for (uint32_t k = 0; k < kTamTex >> 14; k++) tex[k] = v.pag(VisTex, k);
        for (uint32_t k = 0; k < kTamPal >> 14; k++) pal[k] = v.pag(VisTexPal, k);
    }
};

class Desenhista3d {
public:
    virtual ~Desenhista3d() = default;
    virtual const char* nome() const = 0;
    virtual bool pela_placa() const { return false; }
    virtual bool falhou() const { return false; }
    // Começa um quadro (pode não esperar) e entrega o último começado: 256 × 192 pixels, cor de 18 bits e alfa em 24.
    virtual void desenhar(const Trechos& t, const Texturas& v) = 0;
    virtual const uint32_t* pronto() = 0;
};
std::unique_ptr<Desenhista3d> raster_software();
std::unique_ptr<Desenhista3d> raster_placa();   // nulo = sem placa que sirva

// A última parte (bordas marcadas, névoa e suavização), quando ela precisa dos vizinhos: 6 palavras por pixel.
void terminar_quadro(const int32_t* quadro, const int32_t* camadas, const Texturas& v, uint32_t* sai);
// Compara dois desenhistas com cenas sorteadas; devolve quantos pixels saíram diferentes.
int conferir_raster(Desenhista3d& a, Desenhista3d& b, uint32_t semente);

}  // namespace rhemu::nds
