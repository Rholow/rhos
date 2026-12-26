// RH-Emu — casos do GS do PS2 que os jogos fazem e a cena ao acaso de conferir_gs não cobre (D-371): alvos acima de 1024
// pixels, FBW e TBW nos extremos (inclusive TBW 0), formato de profundidade como cor e como textura, alvo que muda de
// formato no meio do quadro, base que passa do fim da memória, coordenadas de textura sem sentido (NaN, infinito, Q zero),
// tesoura até 2047, a mesma página lida e escrita, e lotes que enchem todas as filas. Os dois desenhistas têm de dar a
// mesma memória.
#pragma once
#include <cstdio>
#include <limits>
#include <random>

#include "../src/core/ps2/gs_gpu.hpp"

namespace gs_casos {
using namespace rhemu::ps2;

inline const uint32_t kCores[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S, PSMZ32, PSMZ24, PSMZ16, PSMZ16S};
inline const uint32_t kProfs[] = {PSMZ32, PSMZ24, PSMZ16, PSMZ16S};
inline const uint32_t kTexs[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S, PSMT8, PSMT4, PSMT8H, PSMT4HL, PSMT4HH, PSMZ32, PSMZ24, PSMZ16, PSMZ16S};

// Uma cena com estados sem limite nenhum além dos bits do registrador. `cheio`: um quadrado só com milhares de primitivas.
inline void cena(Desenhista& d, uint32_t semente, uint32_t desenhos, bool cheio) {
    std::mt19937 g(semente);
    const auto R = [&](uint32_t n) { return (uint32_t)(g() % n); };
    {
        uint8_t* m = d.para_cpu(true, 0, kVram);
        for (uint32_t k = 0; k < kVram; k += 4) { const uint32_t v = g(); std::memcpy(m + k, &v, 4); }
    }
    std::vector<uint32_t> pal(256);
    const uint32_t zbase = R(512) << 5;
    for (uint32_t k = 0; k < desenhos; k++) {
        EstadoGs e{};
        e.fbp = R(512) << 5, e.fbw = R(4) ? 1 + R(63) : 1 + R(16), e.fpsm = kCores[R(8)], e.fbmsk = R(3) ? 0 : g();
        if (R(3)) e.fbp = R(2) ? 0 : 0x8C0;   // os alvos de sempre, agora noutro formato
        e.zbp = R(4) ? zbase : e.fbp, e.zpsm = kProfs[R(4)], e.zmsk = R(2);
        const int tipo = R(8) == 0 ? (int)R(2) : R(3) ? 3 : 6;
        e.prim = (R(256) & 0xF8) | R(2) << 8;
        e.test_lo = R(1u << 19), e.alpha_lo = R(256), e.fix = R(256), e.pabe = R(2), e.fba = R(2), e.colclamp = R(2), e.dthe = R(2);
        e.fogcol = g() & 0xFFFFFF, e.dimx_lo = g() & 0x77777777, e.dimx_hi = g() & 0x77777777;
        const uint32_t tpsm = kTexs[R(13)], tw = R(16), th = R(16), tbw = R(5) ? R(64) : 0;
        e.tex0_lo = (R(4) ? R(0x4000) : e.fbp) | tbw << 14 | tpsm << 20 | tw << 26 | th << 30, e.tex0_hi = th >> 2 | R(8) << 2;
        e.tex1_lo = R(1u << 21), e.tex1_k = R(4096);
        e.clamp_lo = g(), e.clamp_hi = R(4096);
        e.texa_lo = R(256) | R(2) << 15, e.texa_hi = R(256);
        for (uint32_t& x : e.mip) x = g();
        const int maxx = (int)std::min(2047u, e.fbw * 64 - 1);
        e.sx0 = (int)R(4) ? 0 : (int)R((uint32_t)maxx + 1), e.sx1 = R(3) ? maxx : (int)R((uint32_t)maxx + 1), e.sy0 = R(4) ? 0 : (int)R(2048), e.sy1 = R(3) ? 2047 : (int)R(2048);
        for (uint32_t& c : pal) c = g();
        e.paleta = d.paleta(pal.data());
        for (uint32_t n = cheio ? 600 : 1 + R(4); n--;) {
            VerticeGs v[3];
            const int cx = cheio ? 160 : (int)R(2048 * 16) - 2048, cy = cheio ? 160 : (int)R(2048 * 16) - 2048, raio = cheio ? 400 : 32 << R(9);
            for (VerticeGs& q : v) {
                q.x = cx + (int)R((uint32_t)raio) - raio / 2, q.y = cy + (int)R((uint32_t)raio) - raio / 2;
                q.z = R(4) ? R(1u << 24) : g(), q.rgba = g(), q.fog = R(256), q.uv = (g() & 0x3FFF3FFF);
                q.q = 0.25f + (float)R(1000) / 500.f, q.s = (float)R(4000) / 700.f * q.q - 1.f, q.t = (float)R(4000) / 700.f * q.q - 1.f;
            }
            d.primitiva(e, v, tipo);
        }
    }
}
// Camadas do tamanho da tela e de 2048 pixels de largura, transparentes, com textura e profundidade: o lote passa do teto de trabalho.
inline void camadas(Desenhista& d, int telas, int planos) {
    std::vector<uint32_t> pal(256, 0x80808080u);
    for (int k = 0; k < telas + planos; k++) {
        const bool plano = k >= telas;
        EstadoGs e{};
        e.fbw = plano ? 32 : 10, e.fpsm = PSMCT32, e.zbp = 0x2300, e.zpsm = PSMZ24, e.zmsk = plano, e.prim = 16 | 64 | 256, e.test_lo = 1u << 16 | 1u << 17, e.alpha_lo = 0x44, e.colclamp = 1;
        e.tex0_lo = 0x3800 | 4u << 14 | PSMCT16 << 20 | 8u << 26 | 8u << 30, e.tex0_hi = 2, e.sx1 = plano ? 2047 : 639, e.sy1 = plano ? 255 : 447;   // 2 MB: maior que isso o alvo passaria por cima dele mesmo
        e.paleta = d.paleta(pal.data());
        VerticeGs v[3] = {};
        v[1].x = (e.sx1 + 1) * 16, v[1].y = (e.sy1 + 1) * 16, v[0].uv = 0, v[1].uv = 0x0FF00FF0, v[0].rgba = v[1].rgba = 0x40806040u + (uint32_t)k, v[1].z = v[0].z = (uint32_t)k;
        d.primitiva(e, v, 6);
    }
}
// S, T e Q sem sentido: a imagem não tem resposta certa (o PS2 não tem NaN), mas nada pode sair da memória nem travar.
inline void sem_sentido(Desenhista& d, uint32_t semente) {
    std::mt19937 g(semente);
    static const float ruins[] = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), 0.f, -0.f, 3.4e38f, -3.4e38f, 1e-45f};
    for (int k = 0; k < 200; k++) {
        EstadoGs e{};
        e.fbw = 1 + g() % 63, e.fbp = (g() % 512) << 5, e.fpsm = kCores[g() % 8], e.zpsm = kProfs[g() % 4], e.zbp = (g() % 512) << 5, e.zmsk = g() & 1;
        e.prim = 16 | (g() & 8), e.test_lo = 1u << 16 | 1u << 17, e.colclamp = 1;
        e.tex0_lo = g(), e.tex0_hi = g() & 0x1F, e.tex1_lo = g() & 0x1FFFFF, e.tex1_k = g() & 0xFFF, e.clamp_lo = g(), e.clamp_hi = g() & 0xFFF;
        for (uint32_t& x : e.mip) x = g();
        e.sx1 = (int)std::min(2047u, e.fbw * 64 - 1), e.sy1 = 2047;
        uint32_t pal[256] = {};
        e.paleta = d.paleta(pal);
        VerticeGs v[3] = {};
        for (VerticeGs& q : v) q.x = (int)(g() % 4096), q.y = (int)(g() % 4096), q.z = g(), q.s = ruins[g() % 8], q.t = ruins[g() % 8], q.q = ruins[g() % 8];
        d.primitiva(e, v, g() % 3 ? 3 : 6);
    }
}
// Quantas palavras em mil saíram com diferença maior que `folga` por canal (a profundidade e a cor dividem a memória).
inline int comparar(Desenhista& a, Desenhista& b, int folga) {
    const uint8_t *x = a.para_cpu(false, 0, kVram), *y = b.para_cpu(false, 0, kVram);
    uint64_t ruins = 0;
    for (uint32_t o = 0; o < kVram; o += 4) {
        uint32_t p, q;
        std::memcpy(&p, x + o, 4), std::memcpy(&q, y + o, 4);
        if (p == q) continue;
        bool ruim = false;
        for (int s = 0; s < 32; s += 8) ruim |= std::abs((int)(p >> s & 255) - (int)(q >> s & 255)) > folga;
        ruins += ruim;
    }
    return (int)(ruins * 1000 / (kVram / 4));
}
}  // namespace gs_casos
