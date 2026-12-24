// RH-Emu — S7: as contas do vídeo do app (onde a imagem fica, quais passos e com que constantes), iguais no deko3d, no OpenGL de
// reserva e nos testes da nuvem. Os sombreadores são os *.frag desta pasta.
#pragma once

#include <cstdint>

#include "../app/app.hpp"

namespace rhemu::video {

struct Retangulo { int x = 0, y = 0, l = 0, a = 0; };

// O bloco "Dados" de dados.glsl (std140).
struct Dados {
    float destino[4] = {};
    float fonte[4] = {};
    float extra[4] = {};
    uint32_t con[4][4] = {};
};
static_assert(sizeof(Dados) == 112);

// proporcao = largura ÷ altura; 0 = a tela toda. Sempre centralizado e inteiro dentro da tela.
Retangulo encaixar(int tela_l, int tela_a, float proporcao);

struct Plano {
    Retangulo destino;
    bool fsr = false;   // dois passos: easu numa imagem de destino.l × destino.a e rcas na tela; senão, só "jogo"
    Dados jogo;         // jogo.frag
    Dados easu, rcas;   // easu.frag e rcas.frag
};
// O FSR 1 só amplia: com a imagem do jogo maior que o lugar dela na tela, vale o suave.
Plano planejar(unsigned l, unsigned a, int tela_l, int tela_a, const app::OpcoesVideo& o);
Dados dados_da_tela(unsigned l, unsigned a, int tela_l, int tela_a);

// Os núcleos que dobram a imagem na memória (SNES: 256×224 vira 512×448) escondem do FSR os pixels de verdade. true = cada
// bloco de 2×2 é de uma cor só; aí o FSR recebe a metade. Para na primeira diferença.
bool dobrada(const Quadro& q);
// Copia o quadro (XRGB8888) sem folga entre as linhas; metade = um pixel de cada 2×2.
void copiar(const Quadro& q, uint8_t* para, bool metade);

}  // namespace rhemu::video
