// RH-Emu — o GS do PS2 na placa de vídeo contra o do processador (S6, D-104): o mesmo gs.comp que o UAM compila para o
// Switch roda aqui num OpenGL 4.5 (na nuvem, o llvmpipe do Mesa), com estados e primitivas ao acaso; no fim compara a
// memória do GS inteira.
// Uso: teste_gs <gs.comp> [cenas] [primeira]
#include "placa_gl.hpp"

using namespace rhemu::ps2;
using namespace placa_gl;

int main(int argc, char** argv) {
    if (!contexto()) {
        std::printf("sem OpenGL 4.5 nesta máquina: pulado\n");
        return 77;
    }
    const std::string fonte = ler_fonte(argc > 1 ? argv[1] : "src/core/ps2/gs.comp");
    const int cenas = argc > 2 ? std::atoi(argv[2]) : 64, primeira = argc > 3 ? std::atoi(argv[3]) : 1;
    std::printf("OpenGL: %s\n", reinterpret_cast<const char*>(gl::glGetString(GL_RENDERER)));
    auto ap = std::make_unique<GlGs>();
    if (!ap->abrir(fonte)) return 1;
    auto d = desenhista_por_lote(std::move(ap)), s = desenhista_software();
    int falhas = 0, pior = 0;
    for (int k = 0; k < cenas; k++) {
        const uint32_t n = 1 + (uint32_t)k;
        const int r = conferir_gs(*d, *s, 2, (uint32_t)(primeira + k), n);
        pior = std::max(pior, r);
        if (r > 5 || d->falhou()) falhas++, std::printf("  cena %d (%u estados): %d em mil palavras diferentes\n", primeira + k, n, r);
    }
    std::printf("GS: %d cenas, %d envios à placa, %d esperas, pior cena com %d em mil palavras diferentes\n", cenas, (int)d->envios, (int)d->esperas, pior);
    std::printf(falhas ? "%d falha(s)\n" : "teste_gs: tudo certo\n", falhas);
    return falhas != 0;
}
