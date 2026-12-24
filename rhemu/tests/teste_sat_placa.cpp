// RH-Emu — o VDP1 e o VDP2 do Saturn na placa de vídeo contra os do processador (D-135 e D-136): os mesmos vdp1.comp e vdp2.comp do
// Switch rodam aqui num OpenGL 4.5 (na nuvem, o llvmpipe do Mesa), com listas de comandos, registradores e memórias ao acaso. A conta
// é em inteiros: a tela tem de sair igual ponto por ponto.
// Uso: teste_sat_placa <pasta src/core> [cenas] [primeira] [1 = só o VDP1, 2 = só o VDP2]
#include "../src/core/sat/vdp1.hpp"
#include "../src/core/sat/vdp2.hpp"
#include "placa_gl.hpp"

using namespace rhemu::sat;

int main(int argc, char** argv) {
    if (!placa_gl::contexto()) {
        std::printf("sem OpenGL 4.5 nesta máquina: pulado\n");
        return 77;
    }
    if (argc > 1) placa_gl::pasta_dos_sombreadores = argv[1];
    const int cenas = argc > 2 ? std::atoi(argv[2]) : 160, primeira = argc > 3 ? std::atoi(argv[3]) : 1, so = argc > 4 ? std::atoi(argv[4]) : 0;
    rhemu::g3d::fabrica_computo_de_teste = placa_gl::computo_gl;
    auto a1 = vdp1_placa(), b1 = vdp1_software();
    auto a2 = vdp2_placa(), b2 = vdp2_software();
    if (!a1 || !a2) return 1;
    int falhas = 0;
    for (int k = primeira; k < primeira + cenas; k++) {
        const int r1 = so == 2 ? 0 : conferir_vdp1(*a1, *b1, (uint32_t)k), r2 = so == 1 ? 0 : conferir_vdp2(*a2, *b2, (uint32_t)k);
        if (r1 || a1->falhou()) falhas++, std::printf("  VDP1, cena %d: %d bytes diferentes\n", k, r1);
        if (r2 || a2->falhou()) falhas++, std::printf("  VDP2, cena %d: %d pontos diferentes\n", k, r2);
    }
    std::printf(falhas ? "%d falha(s) em %d cenas\n" : "teste_sat_placa: tudo certo\n", falhas, cenas);
    return falhas != 0;
}
