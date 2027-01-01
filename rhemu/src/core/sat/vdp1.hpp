// RH-Emu — vídeo do Saturn (D-136): o VDP1, que desenha sprites e polígonos num dos dois quadros enquanto o VDP2 mostra o outro.
// Aqui a lista de comandos vira retas; quem pinta as retas é o processador (vdp1_software.cpp) ou a placa (vdp1.comp).
// Escrito aqui, pelo manual e pelo comportamento conhecido do chip.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "../g3d/fila_video.hpp"

namespace rhemu::sat {

constexpr uint32_t kVram1 = 0x80000, kFb = 0x40000;

// Uma reta: o chip desenha tudo com elas. Vão assim para a placa.
struct Reta {
    int32_t cmd;        // índice em Lista1::cmd
    int32_t p, d;       // começo e deslocamento, x | y << 16
    int32_t t;          // coordenada da textura no começo e no fim
    int32_t base;       // onde começa a linha da textura, em palavras de 16 bits
    int32_t g;          // gouraud no começo e no fim
    int32_t fim;        // coordenada do segundo código de fim (a reta para ali)
    int32_t mais;       // bit 0: pula de dois em dois (HSS); bit 1: começa pelo ímpar
};
struct Comando {
    int32_t modo, cor, clut, marcas;   // marcas: 1 = com textura, 2 = com preenchimento (AA), 4 = transparente (sem textura)
    int32_t sis, u0, u1, nada;         // recortes, x | y << 16
};
struct Lista1 {
    std::vector<Reta> reta;
    std::vector<Comando> cmd;
    int tv = 0;          // 0 = 16 bits; 1 = 8 bits (1024 × 256); 2 = 8 bits (512 × 512)
    int entre = 0;       // bit 0: só as linhas de um campo; bit 1: qual
    int larg() const { return tv == 1 ? 1024 : 512; }
    int alt() const { return tv == 2 ? 512 : 256; }
};

class DesenhistaVdp1 {
public:
    virtual ~DesenhistaVdp1() = default;
    virtual const char* nome() const = 0;
    virtual bool pela_placa() const { return false; }
    virtual bool falhou() const { return false; }
    // Começa; o quadro e a lista ficam com ele até esperar(). Se a placa falhar no caminho, esperar() refaz pelo processador.
    virtual void desenhar(const Lista1& l, const uint8_t* vram, uint8_t* quadro) = 0;
    virtual void esperar() = 0;
};
std::unique_ptr<DesenhistaVdp1> vdp1_software();
std::unique_ptr<DesenhistaVdp1> vdp1_placa();   // nulo = sem placa que sirva
int conferir_vdp1(DesenhistaVdp1& a, DesenhistaVdp1& b, uint32_t semente);

class Vdp1 {
public:
    struct Estado {
        uint16_t tvmr, fbcr, ptmr, ewdr, ewlr, ewrr, edsr, lopr, copr;
        uint8_t qual, manual, apagar, apagar_vb, desenhando, rot8;   // qual: quadro onde se desenha
        uint16_t ax, ay, bx, by, cheio, passo;                       // apagar: começo, fim, cor
        int16_t lx, ly;
        uint16_t sx, sy, ux0, uy0, ux1, uy1;
        uint64_t fim;                                                // quando o desenho acaba
    } e{};
    std::vector<uint8_t> vram = std::vector<uint8_t>(kVram1), quadro[2] = {std::vector<uint8_t>(kFb), std::vector<uint8_t>(kFb)};
    std::unique_ptr<DesenhistaVdp1> d;
    g3d::FilaVideo* fila = nullptr;          // D-402: as retas são pintadas na segunda thread de vídeo

    void reiniciar();
    uint16_t ler(uint32_t o) const;
    bool esc(uint32_t o, uint16_t v);        // verdadeiro = mandou desenhar já
    void esperar() { if (fila) fila->esperar(); if (d) d->esperar(); }   // os dois quadros prontos na memória
    uint8_t* desenho() { if (!sem_espera) esperar(); return quadro[e.qual].data(); }
    bool sem_espera = false;                 // D-480: quem lê o quadro pega o que houver nele
    const uint8_t* mostrado() { return quadro[e.qual ^ 1].data(); }
    uint32_t onde(uint32_t o) const {        // endereço do quadro visto pelo processador
        o &= kFb - 1;
        return (e.tvmr & 3) == 3 ? ((o & 0x1FF) | (o << 1 & 0x3FC00) | (o >> 8 & 0x200)) & (kFb - 1) : o;
    }
    bool sair_do_vblank();                   // troca os quadros; verdadeiro = é para desenhar agora
    void entrar_no_vblank(int altura);       // depois de o VDP2 ler o quadro mostrado
    uint32_t desenhar(bool pinta = true);    // roda a lista; quantos ciclos o chip levaria. Sem pintar, só isso (D-476)

private:
    void montar(Lista1& l, uint32_t& ciclos);
    void limpar(int linhas);
    Lista1 lista_, lista_v_;                 // a que se monta e a que a outra thread está pintando
    std::vector<uint8_t> vram_v_;            // a memória como estava quando o desenho começou
};

}  // namespace rhemu::sat
