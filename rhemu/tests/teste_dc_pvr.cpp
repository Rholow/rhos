// RH-Emu — o PowerVR2 do Dreamcast na placa de vídeo contra o do processador (D-130): o mesmo pvr.comp do Switch roda aqui num
// OpenGL 4.5 (na nuvem, o llvmpipe do Mesa), com polígonos, texturas e estados ao acaso. A conta é em inteiros: a tela tem de
// sair igual pixel por pixel.
// Uso: teste_dc_pvr <pasta src/core> [cenas] [primeira]
#include "../src/core/dc/pvr.hpp"
#include "placa_gl.hpp"

using namespace rhemu::dc;

int main(int argc, char** argv) {
    if (!placa_gl::contexto()) {
        std::printf("sem OpenGL 4.5 nesta máquina: pulado\n");
        return 77;
    }
    if (argc > 1) placa_gl::pasta_dos_sombreadores = argv[1];
    const int cenas = argc > 2 ? std::atoi(argv[2]) : 30, primeira = argc > 3 ? std::atoi(argv[3]) : 1;
    rhemu::g3d::fabrica_computo_de_teste = placa_gl::computo_gl;
    auto a = pvr_placa(), b = pvr_software();
    if (!a) return 1;
    int falhas = 0;
    for (int k = 0; k < cenas; k++) {
        const int r = conferir_pvr(*a, *b, (uint32_t)(primeira + k));
        if (r || a->falhou()) falhas++, std::printf("  cena %d: %d pixels diferentes\n", primeira + k, r);
    }
    std::printf(falhas ? "%d falha(s) em %d cenas\n" : "teste_dc_pvr: tudo certo\n", falhas, cenas);
    return falhas != 0;
}
