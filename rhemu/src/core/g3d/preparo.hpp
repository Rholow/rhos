// RH-Emu — preparo dos triângulos (S5, D-89): igual para o desenhista por software e para o da GPU, que assim cobrem os
// mesmos pixels e interpolam com as mesmas contas.
#pragma once
#include <algorithm>
#include <cmath>

#include "g3d.hpp"

namespace rhemu::g3d {

constexpr int kMaxLinha = 1024;

struct Plano {
    float v, dx, dy;
};
// Só palavras de 4 bytes: o ubershader lê esta mesma disposição.
struct Tri {
    // Arestas no canto (x0, y0), em 1/16 da unidade do ponto fixo; >= 0 nas três é dentro.
    int32_t w[3], dx[3], dy[3];
    int32_t x0, y0, x1, y1;
    int32_t estado, opcoes;
    Plano z, q, u, v, neb, cor[4], cor2[3];
    int32_t sobra;
};
static_assert(sizeof(Tri) == 52 * 4);
enum : int32_t { TriLinear = 1, TriPersp = 2, TriCor2 = 4, TriTex = 8 };

inline int64_t aresta(int64_t ax, int64_t ay, int64_t bx, int64_t by, int64_t px, int64_t py) {
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}

// Falso = não cobre nenhum pixel. `larg` e `alt` são o tamanho do alvo.
inline bool preparar(const Estado& e, bool textura, int larg, int alt, const Vertice& a, const Vertice& b0, const Vertice& c0, Tri& t) {
    const Vertice *b = &b0, *c = &c0;
    int64_t X[3], Y[3];
    const auto fixo = [](float f) { return (int64_t)std::lrintf(std::clamp(f, -8192.f, 8192.f) * 16.f); };
    X[0] = fixo(a.x), Y[0] = fixo(a.y), X[1] = fixo(b->x), Y[1] = fixo(b->y), X[2] = fixo(c->x), Y[2] = fixo(c->y);
    int64_t area = aresta(X[0], Y[0], X[1], Y[1], X[2], Y[2]);
    if (!area) return false;
    if (area < 0) std::swap(b, c), std::swap(X[1], X[2]), std::swap(Y[1], Y[2]), area = -area;
    t.x0 = (int)std::max<int64_t>((std::min({X[0], X[1], X[2]}) + 7) >> 4, std::max(e.tes_x0, 0));
    t.x1 = (int)std::min<int64_t>((std::max({X[0], X[1], X[2]}) + 7) >> 4, std::min({e.tes_x1, larg - 1, kMaxLinha - 1}));
    t.y0 = (int)std::max<int64_t>((std::min({Y[0], Y[1], Y[2]}) + 7) >> 4, std::max(e.tes_y0, 0));
    t.y1 = (int)std::min<int64_t>((std::max({Y[0], Y[1], Y[2]}) + 7) >> 4, std::min({e.tes_y1, alt - 1, kMaxLinha - 1}));
    if (t.x0 > t.x1 || t.y0 > t.y1) return false;

    // Arestas: w0 oposta a `a`, w1 a `b`, w2 a `c`. Pontas de cima e da esquerda incluem o pixel.
    const int ia[3] = {1, 2, 0}, ib[3] = {2, 0, 1};
    const int64_t px = ((int64_t)t.x0 << 4) + 8, py = ((int64_t)t.y0 << 4) + 8;
    for (int i = 0; i < 3; i++) {
        const int64_t ex = X[ib[i]] - X[ia[i]], ey = Y[ib[i]] - Y[ia[i]];
        const bool inclui = ey < 0 || (ey == 0 && ex > 0);
        const int64_t w = aresta(X[ia[i]], Y[ia[i]], X[ib[i]], Y[ib[i]], px, py) - (inclui ? 0 : 1);
        // Os passos são múltiplos de 16: dividir não muda o sinal. O limite também não, com até 1.024 passos por lado.
        t.w[i] = (int32_t)std::clamp<int64_t>(w >> 4, -(1 << 30), 1 << 30);
        t.dx[i] = (int32_t)-ey, t.dy[i] = (int32_t)ex;
    }
    // Gradientes na tela.
    const float inv = 1.0f / (float)area;
    const float gx1 = (float)(t.dx[1] * 16.0) * inv, gx2 = (float)(t.dx[2] * 16.0) * inv, gy1 = (float)(t.dy[1] * 16.0) * inv, gy2 = (float)(t.dy[2] * 16.0) * inv;
    const float l1 = (float)aresta(X[2], Y[2], X[0], Y[0], px, py) * inv, l2 = (float)aresta(X[0], Y[0], X[1], Y[1], px, py) * inv;
    const auto plano = [&](float p, float q, float r) {
        return Plano{p + (q - p) * l1 + (r - p) * l2, (q - p) * gx1 + (r - p) * gx2, (q - p) * gy1 + (r - p) * gy2};
    };
    const auto canal = [](uint32_t k, int s) { return (float)(k >> s & 255); };
    t.z = plano(a.z, b->z, c->z);
    const uint32_t ca = e.plano ? c0.cor : a.cor, cb = e.plano ? c0.cor : b->cor, cc = e.plano ? c0.cor : c->cor;
    const uint32_t sa = e.plano ? c0.cor2 : a.cor2, sb = e.plano ? c0.cor2 : b->cor2, sc = e.plano ? c0.cor2 : c->cor2;
    for (int i = 0; i < 4; i++) t.cor[i] = plano(canal(ca, 8 * i), canal(cb, 8 * i), canal(cc, 8 * i));
    for (int i = 0; i < 3; i++) t.cor2[i] = plano(canal(sa, 8 * i), canal(sb, 8 * i), canal(sc, 8 * i));
    t.neb = plano(a.neblina * 255, b->neblina * 255, c->neblina * 255);
    const bool persp = a.w != b->w || b->w != c->w;
    const float qa = persp ? 1 / a.w : 1, qb = persp ? 1 / b->w : 1, qc = persp ? 1 / c->w : 1;
    t.q = plano(qa, qb, qc), t.u = plano(a.u * qa, b->u * qb, c->u * qc), t.v = plano(a.v * qa, b->v * qb, c->v * qc);
    t.estado = t.sobra = 0;
    t.opcoes = (persp ? TriPersp : 0) | ((sa | sb | sc) & 0xFFFFFF ? TriCor2 : 0) | (textura ? TriTex : 0);
    if (textura) {
        // Ampliação ou redução: quantos texels por pixel no meio do triângulo.
        const float qm = (qa + qb + qc) / 3, um = (a.u + b->u + c->u) / 3, vm = (a.v + b->v + c->v) / 3;
        const float ux = (t.u.dx - um * t.q.dx) / qm, vx = (t.v.dx - vm * t.q.dx) / qm, uy = (t.u.dy - um * t.q.dy) / qm, vy = (t.v.dy - vm * t.q.dy) / qm;
        if (std::max({std::fabs(ux), std::fabs(vx), std::fabs(uy), std::fabs(vy)}) > 1.0f ? e.min_linear : e.mag_linear) t.opcoes |= TriLinear;
    }
    return true;
}

// Um pixel só, como um triângulo que cobre só ele.
inline bool preparar_pixel(const Estado& e, bool textura, int larg, int alt, int x, int y, float z, uint32_t cor, uint32_t cor2, float u, float v, float nb, Tri& t) {
    if (x < std::max(e.tes_x0, 0) || y < std::max(e.tes_y0, 0) || x > e.tes_x1 || y > e.tes_y1 || x >= std::min(larg, kMaxLinha) || y >= std::min(alt, kMaxLinha)) return false;
    t = {};
    t.x0 = t.x1 = x, t.y0 = t.y1 = y;
    t.z.v = z, t.q.v = 1, t.u.v = u, t.v.v = v, t.neb.v = std::clamp(nb, 0.f, 1.f) * 255;
    for (int k = 0; k < 4; k++) t.cor[k].v = (float)(cor >> 8 * k & 255);
    for (int k = 0; k < 3; k++) t.cor2[k].v = (float)(cor2 >> 8 * k & 255);
    t.opcoes = (cor2 & 0xFFFFFF ? TriCor2 : 0) | (textura ? TriTex : 0) | (textura && e.mag_linear ? TriLinear : 0);
    return true;
}

// Pontos e linhas, pixel a pixel. `fn` recebe cada Tri de um pixel.
template <class F>
void preparar_ponto(const Estado& e, bool textura, int larg, int alt, const Vertice& a, F&& fn) {
    Tri t;
    if (preparar_pixel(e, textura, larg, alt, (int)std::floor(a.x), (int)std::floor(a.y), a.z, a.cor, a.cor2, a.u, a.v, a.neblina, t)) fn(t);
}
template <class F>
void preparar_linha(const Estado& e, bool textura, int larg, int alt, const Vertice& a, const Vertice& b, F&& fn) {
    const float dx = b.x - a.x, dy = b.y - a.y;
    const int n = (int)std::ceil(std::max(std::fabs(dx), std::fabs(dy)));
    if (n <= 0 || n > 8192) return;
    for (int i = 0; i < n; i++) {
        const float t = (float)i / (float)n, s = 1 - t;
        const auto mistura = [&](uint32_t p, uint32_t q) {
            uint32_t r = 0;
            for (int k = 0; k < 32; k += 8) r |= (uint32_t)((float)(p >> k & 255) * s + (float)(q >> k & 255) * t) << k;
            return r;
        };
        const float q = s / a.w + t / b.w;
        Tri r;
        if (preparar_pixel(e, textura, larg, alt, (int)std::floor(a.x + dx * t), (int)std::floor(a.y + dy * t), a.z * s + b.z * t, e.plano ? b.cor : mistura(a.cor, b.cor),
                           e.plano ? b.cor2 : mistura(a.cor2, b.cor2), (a.u * s / a.w + b.u * t / b.w) / q, (a.v * s / a.w + b.v * t / b.w) / q,
                           a.neblina * s + b.neblina * t, r)) fn(r);
    }
}

}  // namespace rhemu::g3d
