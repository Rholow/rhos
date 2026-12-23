#include "desenho.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace rhemu::ps1 {

Desenho::Desenho() {
    static const int8_t t[4][4] = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};
    for (int k = 0; k < 17; k++)
        for (int c = 0; c < 512; c++) {
            const int base = std::min(c, 255);
            const int v = k == 16 ? base : std::clamp(base + t[k >> 2][k & 3], 0, 255);
            tom_[k][c] = (uint8_t)(v >> 3);
        }
    reiniciar();
}

void Desenho::reiniciar() {
    std::memset(&e, 0, sizeof e);
    esquecer_paleta();
}

namespace {
constexpr double kCpuGpu = 53693175.0 / 33868800.0;

// Mistura de 15 bits; `a` (o ponto novo) chega com o bit 15 ligado.
inline uint16_t misturar(uint8_t modo, uint16_t a, uint16_t b) {
    switch (modo) {
        case 0:
            b |= 0x8000;
            return (uint16_t)((((uint32_t)a + b) - ((a ^ b) & 0x0421u)) >> 1);
        case 1: break;
        case 2: {
            b |= 0x8000;
            a &= 0x7FFF;
            const uint32_t d = (uint32_t)b - a + 0x108420u;
            const uint32_t s = (d - ((b ^ a) & 0x108420u)) & 0x108420u;
            return (uint16_t)((d - s) & (s - (s >> 5)));
        }
        default: a = (uint16_t)(((a >> 2) & 0x1CE7) | 0x8000); break;
    }
    b &= 0x7FFF;
    const uint32_t s = (uint32_t)a + b;
    const uint32_t v = (s - ((a ^ b) & 0x8421u)) & 0x8420u;
    return (uint16_t)((s - v) | (v - (v >> 5)));
}

inline int32_t area2(const Vertice& a, const Vertice& b, const Vertice& c) {
    return (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
}

int32_t area_desenhavel(const Vertice& a, const Vertice& b, const Vertice& c) {
    const auto [x0, x1] = std::minmax({a.x, b.x, c.x});
    const auto [y0, y1] = std::minmax({a.y, b.y, c.y});
    if (x1 - x0 >= 1024 || y1 - y0 >= 512) return 0;
    return area2(a, b, c);
}

inline uint32_t limitar8(int64_t v) { return v < 0 ? 0u : v > 255 ? 255u : (uint32_t)v; }
}  // namespace

void Desenho::carregar_paleta(const Comando& c) {
    if (c.prof >= 2) return;
    const uint32_t tag = (uint32_t)(c.pal_y << 6 | c.pal_x >> 4) & 0x7FFF;
    int n;
    if (c.prof == 0) {
        if (e.clut4 == tag) return;
        n = 16;
    } else if (e.clut8 != tag) {
        e.clut8 = tag;
        n = 256;
    } else if (e.clut4 != tag) {
        n = 16;
    } else {
        return;
    }
    e.clut4 = tag;
    const uint16_t* l = &e.vram[(c.pal_y & 511) * kLarg];
    for (int k = 0; k < n; k++) e.clut[k] = l[(c.pal_x + k) & 1023];
}

template <int TEX>
inline uint16_t Desenho::texel(const Comando& c, uint32_t u, uint32_t v) const {
    u = (u & c.jan_mx) | c.jan_ox;
    v = ((v & c.jan_my) | c.jan_oy) + (uint32_t)c.pag_y;
    const uint16_t* l = &e.vram[(v & 511) * kLarg];
    const bool fora = v >= 512;  // página abaixo do 1 MB (só com o GP1(09))
    if constexpr (TEX == 1) {
        const uint16_t w = fora ? 0x7FFF : l[(c.pag_x + (u >> 2)) & 1023];
        return e.clut[w >> ((u & 3) * 4) & 15];
    } else if constexpr (TEX == 2) {
        const uint16_t w = fora ? 0x7FFF : l[(c.pag_x + (u >> 1)) & 1023];
        return e.clut[w >> ((u & 1) * 8) & 255];
    } else {
        return fora ? 0x7FFF : l[(c.pag_x + u) & 1023];
    }
}

template <int TEX, bool CRU, bool SEMI, bool PONT, bool SOMBRA>
void Desenho::triangulo(const Comando& c, const Vertice& v0, const Vertice& v1, const Vertice& v2) {
    constexpr int kBits = 20;
    const int32_t com_sinal = area_desenhavel(v0, v1, v2);
    if (com_sinal == 0) return;
    Vertice g0 = v0, g1 = v1, g2 = v2;
    int32_t area = com_sinal;
    if (area < 0) std::swap(g1, g2), area = -area;

    struct Passo { int64_t base = 0, x = 0, y = 0; } pr, pg, pb, pu, pv;
    auto passo = [&](Passo& p, int32_t a, int32_t b, int32_t d) {
        const int64_t x = (int64_t)(g1.y - g2.y) * a + (int64_t)(g2.y - g0.y) * b + (int64_t)(g0.y - g1.y) * d;
        const int64_t y = (int64_t)(g2.x - g1.x) * a + (int64_t)(g0.x - g2.x) * b + (int64_t)(g1.x - g0.x) * d;
        p.x = (int32_t)(x * 4096 / area);
        p.y = (int32_t)(y * 4096 / area);
    };
    if constexpr (SOMBRA) {
        passo(pr, g0.r, g1.r, g2.r);
        passo(pg, g0.g, g1.g, g2.g);
        passo(pb, g0.b, g1.b, g2.b);
    }
    if constexpr (TEX != 0) {
        passo(pu, g0.u, g1.u, g2.u);
        passo(pv, g0.v, g1.v, g2.v);
    }
    // O vértice de onde a GPU começa: o mais à esquerda (no empate, a ordem vertical decide).
    Vertice s0 = v0, s1 = v1, s2 = v2;
    if (s1.y < s0.y) std::swap(s0, s1);
    if (s2.y < s1.y) std::swap(s1, s2);
    if (s1.y < s0.y) std::swap(s0, s1);
    if (com_sinal < 0) std::swap(s0, s2);
    if (s1.x < s0.x) std::swap(s0, s1);
    if (s2.x < s1.x) std::swap(s1, s2);
    if (s1.x < s0.x) std::swap(s0, s1);
    const int32_t bx = com_sinal11(s0.x + c.dx), by = com_sinal11(s0.y + c.dy);
    pr.base = ((int64_t)s0.r << 12) + 2048;
    pg.base = ((int64_t)s0.g << 12) + 2048;
    pb.base = ((int64_t)s0.b << 12) + 2048;
    pu.base = ((int64_t)s0.u << 12) + 2048;
    pv.base = ((int64_t)s0.v << 12) + 2048;

    const uint16_t mascara = c.poe_mascara ? 0x8000 : 0;
    const uint8_t* const plano = tom_[16];
    // Cor lisa sem textura: um valor só para o triângulo todo.
    const uint16_t lisa = (uint16_t)(plano[v0.r] | plano[v0.g] << 5 | plano[v0.b] << 10);

    auto trecho = [&](int32_t y, int32_t xa, int32_t xb) {
        int32_t tx = com_sinal11(xa + c.dx);
        const int32_t ty = by + (y - s0.y);
        if (ty < c.ay1 || ty > c.ay2) return;
        if (c.uma_linha_sim && (ty & 1) == c.linha_na_tela) return;
        const int32_t pula = std::max(0, c.ax1 - tx);
        const int32_t n = std::min(xb - xa - pula, c.ax2 + 1 - (tx + pula));
        if (n <= 0) return;
        tx += pula;
        const int64_t ox = tx - bx, oy = ty - by;
        int64_t r = pr.base + pr.x * ox + pr.y * oy, g = pg.base + pg.x * ox + pg.y * oy, b = pb.base + pb.x * ox + pb.y * oy;
        int64_t u = pu.base + pu.x * ox + pu.y * oy, v = pv.base + pv.x * ox + pv.y * oy;
        uint16_t* d = &e.vram[(ty & 511) * kLarg + tx];
        uint16_t* const fim = d + n;
        const uint8_t(*const tons)[512] = PONT ? &tom_[(ty & 3) * 4] : &tom_[16];
        for (int32_t x = tx; d < fim; d++, x++, r += pr.x, g += pg.x, b += pb.x, u += pu.x, v += pv.x) {
            uint16_t sai;
            bool semi = SEMI;
            uint16_t alto = mascara;
            if constexpr (TEX != 0) {
                const uint16_t t = texel<TEX>(c, (uint32_t)(u >> 12) & 255, (uint32_t)(v >> 12) & 255);
                if (!t) continue;
                if (SEMI) semi = t >> 15;
                alto |= t & 0x8000;
                if constexpr (CRU) {
                    sai = t & 0x7FFF;
                } else {
                    const uint32_t cr = SOMBRA ? limitar8(r >> 12) : (uint32_t)v0.r;
                    const uint32_t cg = SOMBRA ? limitar8(g >> 12) : (uint32_t)v0.g;
                    const uint32_t cb = SOMBRA ? limitar8(b >> 12) : (uint32_t)v0.b;
                    const uint8_t* m = PONT ? tons[x & 3] : tons[0];
                    sai = (uint16_t)(m[cr * (t & 31) >> 4] | m[cg * (t >> 5 & 31) >> 4] << 5 | m[cb * (t >> 10 & 31) >> 4] << 10);
                }
            } else if constexpr (SOMBRA) {
                const uint8_t* m = PONT ? tons[x & 3] : tons[0];
                sai = (uint16_t)(m[limitar8(r >> 12)] | m[limitar8(g >> 12)] << 5 | m[limitar8(b >> 12)] << 10);
            } else {
                sai = lisa;
            }
            if (c.confere_mascara && (*d & 0x8000)) continue;
            if (SEMI && semi) sai = misturar(c.mistura, sai | 0x8000, *d) & 0x7FFF;
            *d = sai | alto;
        }
    };

    struct Lado { int32_t y0 = 0; int64_t x = 0, passo = 0; };
    auto lado = [&](const Vertice& a, const Vertice& b) {
        Lado l;
        if (a.y == b.y) return l;
        l.y0 = a.y;
        l.x = (int64_t)a.x * (1 << kBits) + ((1 << kBits) - 1);
        l.passo = (int64_t)(b.x - a.x) * (1 << kBits) / std::abs(b.y - a.y);
        if (l.passo < 0) l.passo--;
        if (b.y < a.y) l.passo = -l.passo;
        return l;
    };
    auto parte = [&](int32_t y0, int32_t y1, const Lado& esq, const Lado& dir) {
        if (y0 == y1) return;
        const bool sobe = y1 < y0;
        for (int32_t l = y0; l != y1; l += sobe ? -1 : 1) {
            const int32_t y = l - (sobe ? 1 : 0);
            const int64_t xa = esq.x + esq.passo * (y - esq.y0), xb = dir.x + dir.passo * (y - dir.y0);
            if (xa < xb && (xa >> kBits) < (xb >> kBits)) trecho(y, (int32_t)(xa >> kBits), (int32_t)(xb >> kBits));
        }
    };
    Vertice t0 = g0, t1 = g1, t2 = g2;
    if (t1.y < t0.y) std::swap(t0, t1);
    if (t2.y < t1.y) std::swap(t1, t2);
    if (t1.y < t0.y) std::swap(t0, t1);
    if (t0.y == t2.y) return;
    const bool menor_esq = area2(t0, t1, t2) < 0;
    auto metade = [&](int32_t y0, int32_t y1, const Lado& menor, const Lado& maior) {
        if (menor_esq) parte(y0, y1, menor, maior);
        else parte(y0, y1, maior, menor);
    };
    if (s0.y == t0.y) {
        const Lado m = lado(t0, t2);
        metade(t0.y, t1.y, lado(t0, t1), m);
        metade(t1.y, t2.y, lado(t1, t2), m);
    } else if (s0.y == t2.y) {
        const Lado m = lado(t2, t0);
        metade(t2.y, t1.y, lado(t2, t1), m);
        metade(t1.y, t0.y, lado(t1, t0), m);
    } else {
        const Lado m = lado(t0, t2);
        metade(t1.y, t2.y, lado(t1, t2), m);
        metade(t1.y, t0.y, lado(t1, t0), m);
    }
}

void Desenho::poligono(const Comando& c) {
    const bool cru = c.cmd & 1, semi = c.cmd & 2, tex = c.cmd & 4, quatro = c.cmd & 8, sombra = c.cmd & 16;
    if (tex) carregar_paleta(c);
    const int t = !tex ? 0 : c.prof == 0 ? 1 : c.prof == 1 ? 2 : 3;
    // Só textura modulada ou cor em degradê recebem o pontilhado.
    const bool pont = c.pontilhar && (tex ? !cru : sombra);
    using F = void (Desenho::*)(const Comando&, const Vertice&, const Vertice&, const Vertice&);
    F f = nullptr;
    auto por_tom = [&]<int TEX, bool SEMI>() -> F {
        if constexpr (TEX != 0)
            if (cru) return &Desenho::triangulo<TEX, true, SEMI, false, false>;
        if (sombra) return pont ? &Desenho::triangulo<TEX, false, SEMI, true, true> : &Desenho::triangulo<TEX, false, SEMI, false, true>;
        return pont ? &Desenho::triangulo<TEX, false, SEMI, true, false> : &Desenho::triangulo<TEX, false, SEMI, false, false>;
    };
    auto por_tex = [&]<bool SEMI>() -> F {
        switch (t) {
            case 0: return por_tom.template operator()<0, SEMI>();
            case 1: return por_tom.template operator()<1, SEMI>();
            case 2: return por_tom.template operator()<2, SEMI>();
            default: return por_tom.template operator()<3, SEMI>();
        }
    };
    f = semi ? por_tex.template operator()<true>() : por_tex.template operator()<false>();
    (this->*f)(c, c.v[0], c.v[1], c.v[2]);
    if (quatro) (this->*f)(c, c.v[1], c.v[2], c.v[3]);
}

template <int TEX, bool CRU, bool SEMI>
void Desenho::retangulo(const Comando& c) {
    if (TEX != 0) carregar_paleta(c);
    const Vertice& a = c.v[0];
    const int32_t x0 = com_sinal11(a.x + c.dx), y0 = com_sinal11(a.y + c.dy);
    const int32_t xa = std::max(x0, c.ax1), ya = std::max(y0, c.ay1);
    const int32_t xb = std::min(x0 + c.larg, c.ax2 + 1), yb = std::min(y0 + c.alt, c.ay2 + 1);
    if (xa >= xb || ya >= yb) return;
    const int32_t pu = c.vira_x ? -1 : 1, pv = c.vira_y ? -1 : 1;
    // Mania da GPU: com U ímpar, a primeira coluna de cada bloco de textura repete o texel anterior.
    const uint32_t erro = TEX != 0 && !c.vira_x && (a.u & 1) ? (c.prof < 2 ? 7u : 3u) : 0u;
    const int32_t u0 = (c.vira_x ? a.u | 1 : a.u) + (xa - x0) * pu;
    int32_t v = a.v + (ya - y0) * pv;
    const uint16_t mascara = c.poe_mascara ? 0x8000 : 0;
    const uint8_t* m = tom_[16];
    const uint16_t lisa = (uint16_t)(m[a.r] | m[a.g] << 5 | m[a.b] << 10);
    for (int32_t y = ya; y < yb; y++, v += pv) {
        if (c.uma_linha_sim && (y & 1) == c.linha_na_tela) continue;
        uint16_t* d = &e.vram[(y & 511) * kLarg + xa];
        uint16_t* const fim = d + (xb - xa);
        int32_t u = u0;
        for (; d < fim; d++, u += pu) {
            uint16_t sai = lisa, alto = mascara;
            bool semi = SEMI;
            if constexpr (TEX != 0) {
                uint32_t tu = (uint32_t)u & 255;
                if (erro && (tu & erro) == 0) {
                    tu = (tu - 1) & 255;
                    if (TEX == 1 && !(((tu & c.jan_mx) | c.jan_ox) & 8)) tu = (tu + 1) & 255;
                }
                const uint16_t t = texel<TEX>(c, tu, (uint32_t)v & 255);
                if (!t) continue;
                if (SEMI) semi = t >> 15;
                alto |= t & 0x8000;
                sai = CRU ? t & 0x7FFF
                          : (uint16_t)(m[(uint32_t)a.r * (t & 31) >> 4] | m[(uint32_t)a.g * (t >> 5 & 31) >> 4] << 5 |
                                       m[(uint32_t)a.b * (t >> 10 & 31) >> 4] << 10);
            }
            if (c.confere_mascara && (*d & 0x8000)) continue;
            if (SEMI && semi) sai = misturar(c.mistura, sai | 0x8000, *d) & 0x7FFF;
            *d = sai | alto;
        }
    }
}

template <bool SEMI>
void Desenho::linha(const Comando& c) {
    Vertice a = c.v[0], b = c.v[1];
    if (a.x > b.x || (a.x == b.x && a.y != b.y)) std::swap(a, b);
    const int32_t dx = b.x - a.x, dy = b.y - a.y;
    if (std::abs(dx) >= 1024 || std::abs(dy) >= 512) return;
    const int32_t n = std::max(std::abs(dx), std::abs(dy));
    const uint16_t mascara = c.poe_mascara ? 0x8000 : 0;
    auto ponto = [&](int32_t x, int32_t y, uint32_t r, uint32_t g, uint32_t bl) {
        if (x < c.ax1 || x > c.ax2 || y < c.ay1 || y > c.ay2) return;
        if (c.uma_linha_sim && (y & 1) == c.linha_na_tela) return;
        uint16_t& d = e.vram[(y & 511) * kLarg + x];
        if (c.confere_mascara && (d & 0x8000)) return;
        const uint8_t* m = c.pontilhar ? tom_[(y & 3) * 4 + (x & 3)] : tom_[16];
        uint16_t sai = (uint16_t)(m[r] | m[g] << 5 | m[bl] << 10);
        if (SEMI) sai = misturar(c.mistura, sai | 0x8000, d) & 0x7FFF;
        d = sai | mascara;
    };
    if (n == 0) {
        ponto(com_sinal11(a.x + c.dx), com_sinal11(a.y + c.dy), (uint32_t)a.r, (uint32_t)a.g, (uint32_t)a.b);
        return;
    }
    auto dividir = [](int64_t v, int32_t por) { return v / por + (v % por ? (v > 0 ? 1 : -1) : 0); };
    const int64_t um = 1ll << 32;
    const int64_t px = dividir(dx * um, n), py = dividir(dy * um, n);
    // Posição em 11 bits com sinal, 32 de fração.
    auto dobrar = [](int64_t v) { return (int64_t)((uint64_t)v << 21) >> 21; };
    int64_t x = dobrar((int64_t)(a.x + c.dx) * um + um / 2 - 1024);
    int64_t y = dobrar((int64_t)(a.y + c.dy) * um + um / 2 - (py < 0 ? 1024 : 0));
    int32_t r = (a.r << 12) | 2048, g = (a.g << 12) | 2048, bl = (a.b << 12) | 2048;
    int32_t pr = 0, pg = 0, pb = 0;
    if (c.cmd & 16) pr = (b.r - a.r) * 4096 / n, pg = (b.g - a.g) * 4096 / n, pb = (b.b - a.b) * 4096 / n;
    for (int32_t k = 0; k <= n; k++) {
        ponto((int32_t)(x >> 32), (int32_t)(y >> 32), limitar8(r >> 12), limitar8(g >> 12), limitar8(bl >> 12));
        x += px, y += py, r += pr, g += pg, bl += pb;
    }
}

void Desenho::preencher(const Comando& c) {
    const uint8_t* m = tom_[16];
    const uint16_t cor = (uint16_t)(m[c.v[0].r] | m[c.v[0].g] << 5 | m[c.v[0].b] << 10);
    for (int32_t k = 0; k < c.alt; k++) {
        const int32_t y = c.v[0].y + k;
        if (c.uma_linha_sim && (y & 1) == c.linha_na_tela) continue;
        uint16_t* l = &e.vram[(y & 511) * kLarg];
        const int32_t x = c.v[0].x & 1023, n1 = std::min(c.larg, kLarg - x);
        std::fill_n(l + x, n1, cor);
        if (c.larg > n1) std::fill_n(l, c.larg - n1, cor);
    }
}

void Desenho::executar(const Comando& c) {
    if (c.cmd == 0x02) return preencher(c);
    if (c.cmd < 0x40) return poligono(c);
    if (c.cmd < 0x60) return c.cmd & 2 ? linha<true>(c) : linha<false>(c);
    const bool cru = c.cmd & 1, semi = c.cmd & 2;
    auto f = [&]<int TEX>() {
        if (cru && TEX) semi ? retangulo<TEX, true, true>(c) : retangulo<TEX, true, false>(c);
        else semi ? retangulo<TEX, false, true>(c) : retangulo<TEX, false, false>(c);
    };
    if (!(c.cmd & 4)) f.template operator()<0>();
    else if (c.prof == 0) f.template operator()<1>();
    else if (c.prof == 1) f.template operator()<2>();
    else f.template operator()<3>();
}

// Quanto a GPU demora (medidas do ares no ps1-tests/gpu/bandwidth). A busca de textura entra pela média de um
// desenho sem ampliar: um bloco de 4 palavras a cada 16, 8 ou 4 pontos.
uint32_t Desenho::custo(const Comando& c) {
    const bool semi = c.cmd & 2, tex = c.cmd & 4;
    double fixo = 0, por_linha = 0, por_ponto = 0;
    int64_t pontos = 0, linhas = 0;
    constexpr double kLargMedia = 320.0;
    static const double busca[4] = {13.0 / 16, 13.0 / 8, 13.0 / 4, 13.0 / 4};
    if (c.cmd == 0x02) {
        pontos = (int64_t)c.larg * c.alt;
        linhas = c.alt;
        fixo = 10 * kCpuGpu;
        por_linha = 5 * kCpuGpu;
        por_ponto = 0.137 - por_linha / kLargMedia;
    } else if (c.cmd < 0x40) {
        const bool quatro = c.cmd & 8, sombra = c.cmd & 16;
        fixo = kCpuGpu * (quatro ? (sombra ? (tex ? 495 : 335) : (tex ? 215 : 50)) : (sombra ? (tex ? 295 : 200) : (tex ? 130 : 50)));
        const int32_t a1 = area_desenhavel(c.v[0], c.v[1], c.v[2]);
        const int32_t a2 = quatro ? area_desenhavel(c.v[1], c.v[2], c.v[3]) : 0;
        if (!a1 && !a2) return (uint32_t)fixo;
        pontos = std::abs((int64_t)a1) / 2 + std::abs((int64_t)a2) / 2;
        const Vertice& o = a1 ? c.v[0] : c.v[1];
        int32_t x0 = o.x, x1 = o.x, y0 = o.y, y1 = o.y;
        auto junta = [&](const Vertice& v) {
            x0 = std::min(x0, v.x), x1 = std::max(x1, v.x), y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
        };
        junta(c.v[1]), junta(c.v[2]);
        if (a2) junta(c.v[3]);
        x0 += c.dx, x1 += c.dx, y0 += c.dy, y1 += c.dy;
        const int32_t cx0 = std::max(x0, c.ax1), cx1 = std::min(x1, c.ax2), cy0 = std::max(y0, c.ay1), cy1 = std::min(y1, c.ay2);
        const int64_t cheia = (int64_t)(x1 - x0 + 1) * (y1 - y0 + 1);
        const int64_t dentro = (int64_t)std::max(0, cx1 - cx0 + 1) * std::max(0, cy1 - cy0 + 1);
        if (!dentro) return (uint32_t)(fixo + (y1 - y0 + 1) * kCpuGpu);
        pontos = pontos * dentro / cheia;
        linhas = cy1 - cy0 + 1;
        const bool simples = semi && !tex && !sombra;
        por_linha = kCpuGpu * (quatro ? (simples ? 11 : sombra && tex ? 4 : sombra || tex ? 3 : 5) : (simples ? 5 : semi ? 3 : 2));
        por_ponto = (tex || sombra ? 1.746 : semi ? 1.314 : 0.873) - por_linha / kLargMedia + (tex ? busca[c.prof] : 0);
    } else if (c.cmd < 0x60) {
        fixo = kCpuGpu * (c.cmd & 16 ? 125 : 60);
        const int32_t dx = std::abs(c.v[1].x - c.v[0].x), dy = std::abs(c.v[1].y - c.v[0].y);
        if (dx >= 1024 || dy >= 512) return (uint32_t)fixo;
        const int32_t x0 = com_sinal11(c.v[0].x + c.dx), y0 = com_sinal11(c.v[0].y + c.dy);
        const int32_t x1 = com_sinal11(c.v[1].x + c.dx), y1 = com_sinal11(c.v[1].y + c.dy);
        if (std::max(x0, x1) < c.ax1 || std::min(x0, x1) > c.ax2 || std::max(y0, y1) < c.ay1 || std::min(y0, y1) > c.ay2)
            return (uint32_t)fixo;
        pontos = std::max(dx, dy);
        por_ponto = 1;
    } else {
        fixo = kCpuGpu * 50;
        const int32_t x0 = com_sinal11(c.v[0].x + c.dx), y0 = com_sinal11(c.v[0].y + c.dy);
        const int32_t l = std::max(0, std::min(x0 + c.larg, c.ax2 + 1) - std::max(x0, c.ax1));
        const int32_t a = std::max(0, std::min(y0 + c.alt, c.ay2 + 1) - std::max(y0, c.ay1));
        if (!l || !a) return (uint32_t)fixo;
        pontos = (int64_t)l * a;
        linhas = a;
        const bool simples = semi && !tex;
        por_linha = kCpuGpu * (simples ? 8 : 2);
        por_ponto = (simples ? 1.298 : 0.858) - por_linha / kLargMedia + (tex ? busca[c.prof] + (semi ? 0.7 : 0.2) : 0);
    }
    if (c.uma_linha_sim && (c.cmd < 0x40 || c.cmd >= 0x60) && c.cmd != 0x02) {
        pontos /= 2;
        if (linhas) linhas = std::max<int64_t>(1, linhas / 2);
    }
    return (uint32_t)std::max(0.0, (double)pontos * por_ponto + (double)linhas * por_linha + fixo);
}

}  // namespace rhemu::ps1
