// RH-Emu — máquina mínima para os testes de CPU da S5: espaço de 32 bits em páginas criadas quando usadas, o executor
// com o modo de comparação e a contagem do que foi comparado.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "../src/core/jit/executor.hpp"

namespace teste {
using namespace rhemu;

inline int falhas = 0;
#define CONFERE(c, ...)                                        \
    do {                                                       \
        if (!(c)) {                                            \
            std::printf("FALHOU %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                          \
            std::printf("\n");                                 \
            teste::falhas++;                                   \
        }                                                      \
    } while (0)

template <class Trad, class Ref>
struct Maquina32 {
    jit::Mapa mapa;
    jit::Contexto ctx;
    Trad trad;
    Ref ref;
    std::unordered_map<uint32_t, std::unique_ptr<uint8_t[]>> paginas;
    std::vector<uint32_t> ligadas;
    std::unique_ptr<jit::Executor> exec;

    explicit Maquina32(bool comparar, bool grande = false, uint32_t bits_pagina = 16, jit::Motor motor = jit::motor_padrao()) {
        mapa.preparar(32, bits_pagina);
        mapa.grande_endian = grande;
        mapa.chip = this;
        mapa.chip_ler = [](void*, uint32_t) -> uint32_t { return 0; };
        mapa.chip_esc = [](void*, uint32_t, uint32_t) {};
        jit::OpcoesExecutor o;
        o.memoria = 8u << 20;
        o.motor = motor;
        exec = std::make_unique<jit::Executor>(trad, ref, ctx, mapa, o);
        exec->comparar(comparar);
    }
    uint8_t* pagina(uint32_t end) {
        const uint32_t p = end >> mapa.bits_pagina;
        auto& pg = paginas[p];
        if (!pg) {
            pg = std::make_unique<uint8_t[]>(mapa.tamanho_pagina());
            std::memset(pg.get(), 0, mapa.tamanho_pagina());
        }
        if (mapa.ler[p] != pg.get()) {
            mapa.ler[p] = mapa.esc[p] = pg.get();
            exec->mapa_mudou(p, 1);
            ligadas.push_back(p);
        }
        return pg.get();
    }
    uint8_t& byte(uint32_t end) { return pagina(end)[end & (mapa.tamanho_pagina() - 1)]; }
    void esc(uint32_t end, uint64_t v, uint32_t n) {
        for (uint32_t k = 0; k < n; k++) byte(end + k) = (uint8_t)(v >> (8 * (mapa.grande_endian ? n - 1 - k : k)));
    }
    uint64_t ler(uint32_t end, uint32_t n) {
        uint64_t v = 0;
        for (uint32_t k = 0; k < n; k++) v |= (uint64_t)byte(end + k) << (8 * (mapa.grande_endian ? n - 1 - k : k));
        return v;
    }
    void bloco(uint32_t end, const uint8_t* d, size_t n) { for (size_t k = 0; k < n; k++) byte(end + (uint32_t)k) = d[k]; }
    void limpar() {
        for (uint32_t p : ligadas) {
            mapa.ler[p] = mapa.esc[p] = nullptr;
            exec->mapa_mudou(p, 1);
        }
        ligadas.clear();
        paginas.clear();
        exec->esquecer_tudo();
    }
};

// Gabarito em texto hexadecimal (tests/dados/*-ouro.c); vazio se não abrir.
inline std::vector<uint8_t> ler_hex(const std::string& arquivo) {
    std::ifstream f(arquivo);
    std::vector<uint8_t> d;
    for (std::string l; std::getline(f, l);)
        for (size_t k = 0; k + 1 < l.size(); k += 2) d.push_back((uint8_t)std::stoul(l.substr(k, 2), nullptr, 16));
    return d;
}

// Valores de registrador que acham mais erros: pequenos, extremos, floats comuns e bits quaisquer.
template <class Rng>
uint32_t valor(Rng& rng) {
    switch (rng() % 8) {
        case 0: return rng() % 64;
        case 1: return (uint32_t)-(int32_t)(rng() % 64);
        case 2: return 0x80000000u >> (rng() % 32);
        case 3: case 4: { const float f = (float)((int32_t)(rng() % 4096) - 2048) / 16.0f; uint32_t v; std::memcpy(&v, &f, 4); return v; }
        case 5: { const uint32_t e[] = {0x7F800000u, 0xFF800000u, 0x80000000u, 0x7FFFFFFFu, 0x3F800000u, 0xBF800000u}; return e[rng() % 6]; }
        default: return rng();
    }
}

}  // namespace teste
