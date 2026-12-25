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
    bool fsr = false;   // dois passos: easu numa imagem de meio.l × meio.a e rcas na tela; senão, só "jogo"
    Dados jogo;         // jogo.frag
    Dados easu, rcas;   // easu.frag e rcas.frag
    // Prompt U1 (D-204): o EASU amplia no máximo até kFsrPontos (o tempo do FSR 1 cabe em 4 ms no portátil); com o meio menor
    // que o destino, o RCAS vai para outra imagem do tamanho do meio (em B, G, R) e o jogo.frag, no suave, estica até a tela.
    Retangulo meio;     // x = y = 0
    bool esticar = false;
    Dados fim;          // jogo.frag, da imagem do RCAS para a tela
};
// Pontos que o EASU desenha, no máximo: 1280×720 ou menos (o portátil, GPU a 384 MHz) e na TV (1920×1080, 768 MHz).
constexpr int kFsrPontosPortatil = 409600, kFsrPontosTv = 819200;
// Prompt U1: Dados.extra do jogo.frag para o filtro (tv.glsl): modo, linhas, máscara ou grade, curvatura.
void filtro_jogo(const app::OpcoesVideo& o, float extra[4]);
// O FSR 1 só amplia: com a imagem do jogo maior que o lugar dela na tela, vale o suave.
Plano planejar(unsigned l, unsigned a, int tela_l, int tela_a, const app::OpcoesVideo& o);
Dados dados_da_tela(unsigned l, unsigned a, int tela_l, int tela_a);

// Os núcleos que dobram a imagem na memória (SNES: 256×224 vira 512×448) escondem do FSR os pixels de verdade. true = cada
// bloco de 2×2 é de uma cor só; aí o FSR recebe a metade. Para na primeira diferença.
bool dobrada(const Quadro& q);
// Copia o quadro (XRGB8888) sem folga entre as linhas; metade = um pixel de cada 2×2.
void copiar(const Quadro& q, uint8_t* para, bool metade);

}  // namespace rhemu::video
