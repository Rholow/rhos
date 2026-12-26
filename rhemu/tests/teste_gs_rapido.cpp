// RH-Emu — o caminho rápido do GS por software (D-373) contra o desenho pixel por pixel: a memória do GS inteira tem de
// sair igual, bit a bit, nas cenas ao acaso, nos casos extremos e nas camadas de tela cheia. Também diz quanto custa um pixel.
// Uso: teste_gs_rapido [cenas]
#include <chrono>
#include <cstring>

#include "gs_casos.hpp"

using namespace rhemu::ps2;

int main(int argc, char** argv) {
    const int cenas = argc > 1 ? std::atoi(argv[1]) : 40;
    int falhas = 0;
    const auto igual = [&](Desenhista& a, Desenhista& b, const char* nome, int k) {
        if (!std::memcmp(a.para_cpu(false, 0, kVram), b.para_cpu(false, 0, kVram), kVram) && a.pixels == b.pixels) return;
        falhas++, std::printf("FALHOU: %s %d (%d em mil palavras diferentes)\n", nome, k, gs_casos::comparar(a, b, 0));
    };
    auto r = desenhista_software(), s = desenhista_software(false);
    for (int k = 1; k <= 3 * cenas; k++) conferir_gs(*r, *s, 0, 1000u + (uint32_t)k, 1 + (uint32_t)k % 40), igual(*r, *s, "cena", k);
    const auto parte = r->envios;
    std::printf("primitivas pelo caminho rápido: %llu nas cenas", (unsigned long long)parte);
    for (int k = 1; k <= cenas; k++) gs_casos::cena(*r, 500u + (uint32_t)k, 24, k % 8 == 0), gs_casos::cena(*s, 500u + (uint32_t)k, 24, k % 8 == 0), igual(*r, *s, "extremos", k);
    std::printf(", %llu nos extremos\n", (unsigned long long)(r->envios - parte));
    if (parte < 1000 || r->envios - parte < 100) falhas++, std::printf("FALHOU: quase nada foi pelo caminho rápido\n");
    double ms[2];
    for (int k = 0; k < 2; k++) {
        const auto t = std::chrono::steady_clock::now();
        gs_casos::camadas(k ? *s : *r, 12, 2);
        ms[k] = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    }
    igual(*r, *s, "camadas", 0);
    gs_casos::sem_sentido(*r, 7);   // sem resposta certa: só não pode sair da memória
    std::printf("camadas de tela cheia: %.1f ms pixel por pixel, %.1f ms pelo caminho rápido (%.1f vezes)\n", ms[1], ms[0], ms[1] / ms[0]);
    std::printf(falhas ? "%d falha(s)\n" : "teste_gs_rapido: tudo certo\n", falhas);
    return falhas != 0;
}
