// RH-Emu — o ubershader dos consoles 3D contra o desenhista por software (S5, D-99): o mesmo ubershader.comp que o UAM
// compila para o Switch roda aqui num OpenGL 4.5 (na nuvem, o llvmpipe do Mesa), com estados e triângulos aleatórios.
// Uso: teste_g3d <ubershader.comp> [cenas]
#include "placa_gl.hpp"

using namespace rhemu::g3d;
using namespace placa_gl;

int main(int argc, char** argv) {
    if (!contexto()) {
        std::printf("sem OpenGL 4.5 nesta máquina: pulado\n");
        return 77;
    }
    const std::string fonte = ler_fonte(argc > 1 ? argv[1] : "src/core/g3d/ubershader.comp");
    const int cenas = argc > 2 ? std::atoi(argv[2]) : 48;
    std::printf("OpenGL: %s\n", reinterpret_cast<const char*>(gl::glGetString(GL_RENDERER)));
    auto ap = std::make_unique<Gl>();
    Gl* placa = ap.get();
    if (!placa->abrir(fonte)) return 1;
    auto d = criar_por_lote(std::move(ap)), s = criar_software();
    int falhas = 0, pior = 0;
    for (int k = 0; k < cenas; k++) {
        const uint32_t n = 1 + (uint32_t)k * 5;
        const int r = conferir(*d, *s, 0, (uint32_t)k + 1, n);
        pior = std::max(pior, r);
        // O software e o shader fazem as mesmas contas; a folga é para o arredondamento de 1/w e das texturas.
        if (r > 10) falhas++, std::printf("  cena %d (%u desenhos): %d em mil pixels diferentes\n", k, n, r);
    }
    std::printf("ubershader: %d cenas, %d envios à placa, pior cena com %d em mil pixels diferentes\n", cenas, placa->envios, pior);
    std::printf(falhas ? "%d falha(s)\n" : "teste_g3d: tudo certo\n", falhas);
    return falhas != 0;
}
