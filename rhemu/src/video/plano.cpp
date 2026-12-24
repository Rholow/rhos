#include "plano.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#endif
#define A_CPU 1
#include "ffx_a.h"
#include "ffx_fsr1.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace rhemu::video {

Retangulo encaixar(int tela_l, int tela_a, float proporcao) {
    int l = tela_l, a = tela_a;
    if (proporcao > 0) {
        l = (int)std::lround(tela_a * (double)proporcao);
        if (l > tela_l) l = tela_l, a = std::min(tela_a, (int)std::lround(tela_l / (double)proporcao));
    }
    l = std::max(l, 1), a = std::max(a, 1);
    return {(tela_l - l) / 2, (tela_a - a) / 2, l, a};
}

static Dados basicos(unsigned l, unsigned a, const Retangulo& r) {
    Dados d;
    d.destino[0] = (float)r.x, d.destino[1] = (float)r.y, d.destino[2] = (float)r.l, d.destino[3] = (float)r.a;
    d.fonte[0] = (float)l, d.fonte[1] = (float)a, d.fonte[2] = 1.0f / (float)l, d.fonte[3] = 1.0f / (float)a;
    return d;
}

Plano planejar(unsigned l, unsigned a, int tela_l, int tela_a, const app::OpcoesVideo& o) {
    Plano p;
    p.destino = encaixar(tela_l, tela_a, o.proporcao);
    p.jogo = basicos(l, a, p.destino);
    p.jogo.extra[0] = o.filtro == app::Filtro::Nitido ? 1.0f : 0.0f;
    p.fsr = o.filtro == app::Filtro::Fsr && p.destino.l >= (int)l && p.destino.a >= (int)a;
    if (!p.fsr) return p;
    p.easu = p.rcas = basicos(l, a, p.destino);
    FsrEasuCon(p.easu.con[0], p.easu.con[1], p.easu.con[2], p.easu.con[3], (AF1)l, (AF1)a, (AF1)l, (AF1)a, (AF1)p.destino.l,
               (AF1)p.destino.a);
    // Em "stops": 0 é a nitidez máxima e cada 1 a mais corta pela metade.
    static const float kNitidez[3] = {1.5f, 0.6f, 0.0f};
    FsrRcasCon(p.rcas.con[0], kNitidez[std::clamp(o.nitidez, 0, 2)]);
    return p;
}

Dados dados_da_tela(unsigned l, unsigned a, int tela_l, int tela_a) { return basicos(l, a, {0, 0, tela_l, tela_a}); }

bool dobrada(const Quadro& q) {
    if (q.formato != FormatoPixel::XRGB8888 || !q.pixels || q.largura < 2 || q.altura < 2 || (q.largura | q.altura) & 1) return false;
    const auto* base = static_cast<const uint8_t*>(q.pixels);
    for (unsigned y = 0; y < q.altura; y += 2) {
        const uint8_t* s = base + y * q.passo;
        if (std::memcmp(s, s + q.passo, (size_t)q.largura * 4)) return false;
        for (unsigned x = 0; x < q.largura; x += 2)
            if (std::memcmp(s + x * 4, s + x * 4 + 4, 4)) return false;
    }
    return true;
}

void copiar(const Quadro& q, uint8_t* para, bool metade) {
    const auto* base = static_cast<const uint8_t*>(q.pixels);
    if (!metade) {
        const size_t n = (size_t)q.largura * 4;
        if (q.passo == n) return (void)std::memcpy(para, base, n * q.altura);
        for (unsigned y = 0; y < q.altura; y++) std::memcpy(para + y * n, base + y * q.passo, n);
        return;
    }
    for (unsigned y = 0; y < q.altura / 2; y++)
        for (unsigned x = 0; x < q.largura / 2; x++, para += 4) std::memcpy(para, base + y * 2 * q.passo + x * 8, 4);
}

}  // namespace rhemu::video
