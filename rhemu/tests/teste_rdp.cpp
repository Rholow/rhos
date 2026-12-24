// RH-Emu — o RDP do N64 na placa de vídeo contra o do processador (D-124): o mesmo rdp.comp do Switch roda aqui num OpenGL
// 4.5 (na nuvem, o llvmpipe do Mesa), com estados, texturas e formas ao acaso. A conta é em inteiros: a memória do console,
// com os bits escondidos, tem de sair igual byte por byte.
// Uso: teste_rdp <pasta src/core> [cenas] [primeira]
#include "../src/core/n64/rdp.hpp"
#include "placa_gl.hpp"

using namespace rhemu::n64;

int main(int argc, char** argv) {
    if (!placa_gl::contexto()) {
        std::printf("sem OpenGL 4.5 nesta máquina: pulado\n");
        return 77;
    }
    if (argc > 1) placa_gl::pasta_dos_sombreadores = argv[1];
    const int cenas = argc > 2 ? std::atoi(argv[2]) : 60, primeira = argc > 3 ? std::atoi(argv[3]) : 1;
    rhemu::g3d::fabrica_computo_de_teste = placa_gl::computo_gl;
    std::vector<uint8_t> ram[2], oculto[2];
    for (int k = 0; k < 2; k++) ram[k].resize(kRam), oculto[k].resize(kRam / 2);
    const MemoriaRdp ma{ram[0].data(), oculto[0].data()}, mb{ram[1].data(), oculto[1].data()};
    auto a = rdp_gpu(ma), b = rdp_software(mb);
    if (!a) return 1;
    int falhas = 0;
    for (int k = 0; k < cenas; k++) {
        const int r = conferir_rdp(*a, ma, *b, mb, (uint32_t)(primeira + k), 4 + 4 * (uint32_t)k);
        if (r || a->falhou()) falhas++, std::printf("  cena %d (%d formas): %d bytes diferentes\n", primeira + k, 4 + 4 * k, r);
    }
    std::printf("RDP: %d cenas, %.1f milhões de pixels\n", cenas, (double)a->pixels / 1e6);
    std::printf(falhas ? "%d falha(s)\n" : "teste_rdp: tudo certo\n", falhas);
    return falhas != 0;
}
