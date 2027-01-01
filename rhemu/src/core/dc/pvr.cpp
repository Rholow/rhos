// RH-Emu — o quadro do PowerVR2: das listas do TA aos triângulos e itens por bloco (D-130). Ver pvr.hpp.
#include "pvr.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace rhemu::dc {
namespace {
constexpr float kGuarda = 4000.0f;   // além disto o triângulo é recortado: as contas cabem em 32 bits
float fl(uint32_t v) { return std::bit_cast<float>(v); }
float uv16(uint32_t v) { return std::bit_cast<float>(v << 16); }
int byte_de(float f) { return f > 0 ? (int)std::min(f * 255.0f + 0.5f, 255.0f) : 0; }
uint32_t cor_f(float a, float r, float g, float b) { return (uint32_t)(byte_de(a) << 24 | byte_de(r) << 16 | byte_de(g) << 8 | byte_de(b)); }
float limpo(float f) { return std::isfinite(f) ? f : 0.0f; }
}  // namespace

int palavras_do_parametro(uint32_t p) {
    if (p >> 29 != 4 || (p >> 24 & 7) == 1 || (p >> 24 & 7) == 3 || (p >> 4 & 3) != 2) return 8;
    return (p & 0x40) || (p & 0xC) == 0xC ? 16 : 8;
}
int tipo_do_vertice(uint32_t p) {
    const uint32_t lista = p >> 24 & 7, cor = p >> 4 & 3;
    if (lista == 1 || lista == 3) return 17;
    if (p >> 29 == 5) return p & 8 ? 16 : 15;
    const int uv = p & 1;
    if (p & 0x40) return p & 8 ? (cor < 2 ? 11 : 13) + uv : cor < 2 ? 9 : 10;
    if (!(p & 8)) return cor == 0 ? 0 : cor == 1 ? 1 : 2;
    return (cor == 0 ? 3 : cor == 1 ? 5 : 7) + uv;
}

int Quadro::poligono(uint32_t pcw, uint32_t isp, uint32_t tsp, uint32_t tcw, uint32_t tsp1, uint32_t tcw1) {
    isp = (isp & ~0x3C00000u) | (pcw & 8) << 22 | (pcw & 4) << 22 | (pcw & 2) << 22 | (pcw & 1) << 22;
    for (uint32_t w : {pcw, isp, tsp, tcw, tsp1, tcw1}) pol.push_back((int32_t)w);
    return pol_ = (int)pol.size() / 6 - 1;
}
int Quadro::por_vertice(const Ver& v) {
    const int n = (int)ver.size();
    const int32_t* p = &pol[(size_t)pol_ * 6];
    const auto um = [&](uint32_t tsp, uint32_t tcw, float u, float w, uint32_t c, uint32_t o) {
        const uint32_t f = tcw >> 27 & 7, lu = (tsp >> 3 & 7) + 3;
        const bool niveis = tcw >> 31 && (!(tcw >> 26 & 1) || f == 5 || f == 6);
        const auto q = [](float x, uint32_t l) { return (int32_t)std::lrint(std::clamp(limpo(x) * (float)(256 << l), -536870912.0f, 536870912.0f)); };
        ver.push_back(q(u, lu)), ver.push_back(q(w, niveis ? lu : (tsp & 7) + 3)), ver.push_back((int32_t)c), ver.push_back((int32_t)o);
    };
    um((uint32_t)p[2], (uint32_t)p[3], v.u, v.v, v.cor, v.ofs);
    if (p[0] & 0x40) um((uint32_t)p[4], (uint32_t)p[5], v.u1, v.v1, v.cor1, v.ofs1);
    return n;
}

void Quadro::triangulo(const Ver& a, const Ver& b, const Ver& c, int lista, int cull, const Corte& k, int) {
    for (const Ver* v : {&a, &b, &c}) if (!std::isfinite(v->x) || !std::isfinite(v->y) || std::isnan(v->z)) return;
    const float det = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
    if (det == 0 || (cull && std::fabs(det) < cull_) || (cull == 2 && det < 0) || (cull == 3 && det > 0)) return;
    float x0 = std::min({a.x, b.x, c.x}), x1 = std::max({a.x, b.x, c.x}), y0 = std::min({a.y, b.y, c.y}), y1 = std::max({a.y, b.y, c.y});
    if (x1 < 0 || y1 < 0 || x0 >= (float)(bx_ * 32) || y0 >= (float)(by_ * 32)) return;
    if (x0 < -kGuarda || y0 < -kGuarda || x1 > kGuarda || y1 > kGuarda) { recortar(a, b, c, lista, k); return; }

    // As três bordas, em 1/16 de ponto; o ponto é o centro do pixel.
    const Ver* v[3] = {&a, &b, &c};
    int64_t X[3], Y[3];
    for (int j = 0; j < 3; j++) X[j] = std::lrint(v[j]->x * 16), Y[j] = std::lrint(v[j]->y * 16);
    int64_t area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
    if (!area) return;
    const int s = area < 0 ? -1 : 1;
    area *= s;
    int64_t A[3], B[3], C[3];
    for (int j = 0; j < 3; j++) {   // a borda j é a de frente para o vértice j
        const int p = (j + 1) % 3, q = (j + 2) % 3;
        A[j] = -(Y[q] - Y[p]) * s, B[j] = (X[q] - X[p]) * s;
        C[j] = -(A[j] * X[p] + B[j] * Y[p]) + (A[j] + B[j]) * 8;
        if (!(A[j] > 0 || (A[j] == 0 && B[j] > 0))) C[j]--;   // o ponto bem na borda é de um triângulo só
    }
    const int px0 = std::max(0, (int)std::floor(x0 - 0.5f)), py0 = std::max(0, (int)std::floor(y0 - 0.5f)),
              px1 = std::min(bx_ * 32 - 1, (int)std::ceil(x1)), py1 = std::min(by_ * 32 - 1, (int)std::ceil(y1));
    const int t = (int)tri.size() / 20;
    bool usado = false;
    for (int y = py0 >> 5; y <= py1 >> 5; y++) for (int x = px0 >> 5; x <= px1 >> 5; x++) {
        const bool dentro = x >= k.x0 && x <= k.x1 && y >= k.y0 && y <= k.y1;
        if (dentro == k.fora) continue;
        const int cx0 = std::max(px0, x * 32) & 31, cx1 = std::min(px1, x * 32 + 31) & 31, cy0 = std::max(py0, y * 32) & 31, cy1 = std::min(py1, y * 32 + 31) & 31;
        bool fora = false;
        for (int j = 0; j < 3 && !fora; j++) {
            const int64_t mx = x * 32 + (A[j] > 0 ? cx1 : cx0), my = y * 32 + (B[j] > 0 ? cy1 : cy0);
            fora = (A[j] * mx + B[j] * my) * 16 + C[j] < 0;
        }
        if (fora) continue;
        const uint32_t bl = (uint32_t)(y * bx_ + x);
        if (lista == 1 || lista == 3) {
            if (ult_[bl] < 0) tocados_.push_back(bl);
            ult_[bl] = (int32_t)ent_[lista].size();
        }
        ent_[lista].push_back({bl, t, cx0 | cy0 << 5 | cx1 << 10 | cy1 << 15});
        usado = true;
    }
    if (!usado) return;

    const int n = 30 - (63 - std::countl_zero((uint64_t)area));
    const uint64_t an = n >= 0 ? (uint64_t)area << n : (uint64_t)area >> -n;
    float z[3];
    for (int j = 0; j < 3; j++) z[j] = std::clamp(v[j]->z, 1e-12f, 1e20f);
    int ex;
    std::frexp(std::max({z[0], z[1], z[2]}), &ex);
    int32_t r[20];
    int baixo = 0;
    for (int j = 0; j < 3; j++) {
        r[j * 3] = (int32_t)A[j], r[j * 3 + 1] = (int32_t)B[j], r[j * 3 + 2] = (int32_t)(C[j] >> 4);
        baixo |= (int)(C[j] & 15) << (4 * j);
        r[10 + j] = (int32_t)(uint32_t)std::min<uint64_t>((uint64_t)std::ldexp((double)z[j], 32 - ex), 0xFFFFFFFFu);
    }
    r[9] = (int32_t)((uint32_t)n << 16 | (uint32_t)baixo);
    r[13] = ex + 97;
    r[14] = (int32_t)(uint32_t)std::min<uint64_t>((1ull << 62) / an, 0xFFFFFFFFu);
    r[15] = pol_;
    if (lista == 1 || lista == 3) r[16] = r[17] = r[18] = r[19] = 0;
    else {
        for (int j = 0; j < 3; j++) r[16 + j] = por_vertice(*v[j]);
        r[19] = 0;
        const uint32_t tsp = (uint32_t)pol[(size_t)pol_ * 6 + 2];
        if (pol[(size_t)pol_ * 6 + 3] < 0) {   // tem níveis: quanto de textura cabe em um ponto
            const double lu = 8 << (tsp >> 3 & 7);
            double m[3][3];
            for (int j = 0; j < 3; j++) m[j][0] = limpo(v[j]->u) * lu * z[j], m[j][1] = limpo(v[j]->v) * lu * z[j], m[j][2] = z[j];
            const double d = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
            const double q = std::fabs(d) / ((double)area / 256);
            r[19] = q > 0 && std::isfinite(q) ? (int32_t)std::lrint(std::clamp(128 * std::log2(q) + 48768, -1e6, 1e6)) : -1000000;
        }
    }
    tri.insert(tri.end(), r, r + 20);
}

// Um triângulo que passa muito da tela: corta nos quatro lados e desenha os pedaços.
void Quadro::recortar(const Ver& a, const Ver& b, const Ver& c, int lista, const Corte& k) {
    Ver p[10] = {a, b, c}, q[10];
    int n = 3;
    for (int lado = 0; lado < 4 && n; lado++) {
        const float lim = lado & 1 ? kGuarda - 100 : -kGuarda + 100, s = lado & 1 ? -1.0f : 1.0f;
        const auto dist = [&](const Ver& v) { return ((lado < 2 ? v.x : v.y) - lim) * s; };
        int m = 0;
        for (int j = 0; j < n; j++) {
            const Ver &e = p[j], &f = p[(j + 1) % n];
            const float de = dist(e), df = dist(f);
            if (de >= 0) q[m++] = e;
            if ((de >= 0) == (df >= 0)) continue;
            const float t = std::clamp(de / (de - df), 0.0f, 1.0f);   // na tela; o resto segue 1/W
            Ver g = e;
            g.x = e.x + (f.x - e.x) * t, g.y = e.y + (f.y - e.y) * t, g.z = e.z + (f.z - e.z) * t;
            (lado < 2 ? g.x : g.y) = lim;
            const float w = g.z != 0 ? f.z * t / g.z : t;
            const auto cor = [&](uint32_t x, uint32_t y) {
                uint32_t r = 0;
                for (int d = 0; d < 32; d += 8) {
                    const float xx = (float)(x >> d & 255), yy = (float)(y >> d & 255);
                    r |= (uint32_t)std::clamp((int)std::lrint(xx + (yy - xx) * limpo(w)), 0, 255) << d;
                }
                return r;
            };
            g.u = e.u + (f.u - e.u) * w, g.v = e.v + (f.v - e.v) * w, g.u1 = e.u1 + (f.u1 - e.u1) * w, g.v1 = e.v1 + (f.v1 - e.v1) * w;
            g.cor = cor(e.cor, f.cor), g.ofs = cor(e.ofs, f.ofs), g.cor1 = cor(e.cor1, f.cor1), g.ofs1 = cor(e.ofs1, f.ofs1);
            q[m++] = g;
        }
        n = std::min(m, 9);
        std::copy(q, q + n, p);
    }
    const bool plano = !(pol[(size_t)pol_ * 6] & 2);
    if (plano) for (int j = 0; j < n; j++) p[j].cor = c.cor, p[j].ofs = c.ofs, p[j].cor1 = c.cor1, p[j].ofs1 = c.ofs1;
    for (int j = 1; j + 1 < n; j++) triangulo(p[0], p[j], p[j + 1], lista, 0, k);
}

void Quadro::fechar_volume(int lista, int modo) {
    for (uint32_t b : tocados_) {
        if (modo) ent_[lista][(size_t)ult_[b]].caixa |= modo << 20;
        ult_[b] = -1;
    }
    tocados_.clear();
}

// O plano de fundo: três vértices escritos pelo jogo na VRAM; ele cobre a tela toda, na profundidade do registrador.
void Quadro::fundo(const uint32_t* reg, const Vram& v) {
    const uint32_t t = reg[RFundoT >> 2], base = (reg[RParam >> 2] & 0xF00000) + ((t >> 3 & 0x1FFFFF) << 2), pula = t >> 24 & 7;
    const bool dois = (t >> 27 & 1) && !(reg[RSombra >> 2] & 0x100);
    const uint32_t isp = v.ler32(base), tsp = v.ler32(base + 4), tcw = v.ler32(base + 8), passo = (3 + pula * (dois ? 2 : 1)) * 4;
    uint32_t a = base + (dois ? 20 : 12) + (t & 7) * passo;
    pol_ = poligono((isp >> 22 & 15), (isp & ~0xFC000000u) | 0xE0000000u, tsp, tcw, tsp, tcw);
    Ver p[3]{};
    for (Ver& x : p) {
        uint32_t o = a + 12;
        x.x = limpo(fl(v.ler32(a))) * (float)meios / 2, x.y = limpo(fl(v.ler32(a + 4))) * (float)meios / 2;
        if (isp >> 25 & 1) {
            if (isp >> 22 & 1) x.u = uv16(v.ler32(o) >> 16), x.v = uv16(v.ler32(o) & 0xFFFF), o += 4;
            else x.u = fl(v.ler32(o)), x.v = fl(v.ler32(o + 4)), o += 8;
        }
        x.cor = v.ler32(o);
        if (isp >> 24 & 1) x.ofs = v.ler32(o + 4);
        a += passo;
    }
    const float z = std::max(limpo(fl(reg[RFundoZ >> 2] & ~15u)), 1e-12f), W = (float)(bx_ * 32), H = (float)(by_ * 32);
    const float det = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
    const auto em = [&](float x, float y) {
        Ver r = p[2];
        r.x = x, r.y = y, r.z = z;
        if (det == 0) return r;
        const float w1 = ((x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (y - p[0].y)) / det, w2 = ((p[1].x - p[0].x) * (y - p[0].y) - (x - p[0].x) * (p[1].y - p[0].y)) / det;
        r.u = p[0].u + (p[1].u - p[0].u) * w1 + (p[2].u - p[0].u) * w2, r.v = p[0].v + (p[1].v - p[0].v) * w1 + (p[2].v - p[0].v) * w2;
        if (isp >> 23 & 1) {
            const auto cor = [&](uint32_t c0, uint32_t c1, uint32_t c2) {
                uint32_t s = 0;
                for (int d = 0; d < 32; d += 8) {
                    const float f0 = (float)(c0 >> d & 255), f1 = (float)(c1 >> d & 255), f2 = (float)(c2 >> d & 255);
                    s |= (uint32_t)std::clamp(f0 + (f1 - f0) * w1 + (f2 - f0) * w2 + 0.5f, 0.0f, 255.0f) << d;
                }
                return s;
            };
            r.cor = cor(p[0].cor, p[1].cor, p[2].cor), r.ofs = cor(p[0].ofs, p[1].ofs, p[2].ofs);
        }
        return r;
    };
    const Ver c[4] = {em(0, 0), em(W, 0), em(0, H), em(W, H)};
    const Corte tudo{0, 0, 255, 255, false};
    triangulo(c[0], c[1], c[2], 0, 0, tudo), triangulo(c[1], c[3], c[2], 0, 0, tudo);
}

void Quadro::por(Ver a, Ver b, Ver c, int lista, int cull, const Corte& k) {
    if (meios == 2) return triangulo(a, b, c, lista, cull, k);
    if (cull) {   // o descarte por tamanho é na conta do console
        const float det = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (std::fabs(det) < cull_) return;
    }
    const float f = (float)meios / 2;
    for (Ver* v : {&a, &b, &c}) v->x *= f, v->y *= f;
    Corte e = k;   // em blocos de 32: no 2x é exato; no 0,5x, com a sobra de meio bloco
    e.x0 = k.x0 * meios / 2, e.y0 = k.y0 * meios / 2, e.x1 = (k.x1 * 2 + 1) * meios / 4, e.y1 = (k.y1 * 2 + 1) * meios / 4;
    const float guarda = cull_;
    cull_ = 0, triangulo(a, b, c, lista, cull, e), cull_ = guarda;
}

void Quadro::passada(const uint32_t* d, const uint32_t* fim, const uint32_t* reg) {
    (void)reg;
    uint32_t pcw = 0, isp = 0;
    int lista = -1, tipo = 0, corte = 0, n = 0;
    bool aberto = false, impar = false;
    Corte janela{0, 0, 255, 255, false}, k = janela;
    const Corte tudo = janela;
    float face[2][4] = {}, faceo[4] = {};
    Ver sprite{}, f[3];
    const auto nova = [&](uint32_t p) {
        if (lista < 0) lista = (int)(p >> 24 & 7);
        pcw = (p & ~0x7000000u) | (uint32_t)lista << 24;
        if (p >> 23 & 1) corte = (int)(p >> 16 & 3);
        k = corte < 2 ? tudo : janela;
        k.fora = corte == 3;
        n = 0, impar = false;
    };
    for (; d + 8 <= fim; d += 8) {
        const uint32_t p = d[0];
        switch (p >> 29) {
            case 0:   // fim da lista
                if (lista == 1 || lista == 3) fechar_volume(lista, 0);
                lista = -1, aberto = false;
                break;
            case 1: janela = {(int)(d[4] & 63), (int)(d[5] & 15), (int)(d[6] & 63), (int)(d[7] & 15), false}; break;
            case 4: case 5: {
                nova(p);
                if (lista > 4) { aberto = false; break; }
                aberto = true;
                tipo = tipo_do_vertice(pcw);
                isp = d[1];
                if (tipo == 17) { pol_ = poligono(pcw & ~0x4Fu, isp, 0, 0, 0, 0); break; }
                const bool sp = p >> 29 == 5, dois = !sp && (pcw & 0x40);
                poligono(sp ? pcw & ~0x42u : pcw, isp, d[2], d[3], dois ? d[4] : 0, dois ? d[5] : 0);
                if (sp) { sprite = {}, sprite.cor = d[4], sprite.ofs = d[5]; break; }
                if ((pcw >> 4 & 3) == 2) {
                    const bool longo = palavras_do_parametro(pcw) == 16;
                    if (longo && d + 16 > fim) return;
                    const uint32_t* c = longo ? d + 8 : d + 4;
                    for (int j = 0; j < 4; j++) face[0][j] = fl(c[j]);
                    if (dois) for (int j = 0; j < 4; j++) face[1][j] = fl(c[4 + j]);
                    else if (longo) for (int j = 0; j < 4; j++) faceo[j] = fl(c[4 + j]);
                    if (longo) d += 8;
                }
                break;
            }
            case 7: {
                const bool longo = palavras_do_vertice(tipo) == 16;
                if (!aberto) { break; }
                if (longo && d + 16 > fim) return;
                const uint32_t* w = d;
                if (longo) d += 8;
                if (tipo == 17) {
                    Ver a{}, b{}, c{};
                    a.x = fl(w[1]), a.y = fl(w[2]), a.z = fl(w[3]), b.x = fl(w[4]), b.y = fl(w[5]), b.z = fl(w[6]), c.x = fl(w[7]), c.y = fl(w[8]), c.z = fl(w[9]);
                    por(a, b, c, lista, (int)(isp >> 27 & 3), k);
                    // A instrução do último triângulo diz se a sombra é o lado de dentro ou o de fora.
                    if (const int m = (int)(isp >> 29 & 7); m == 1 || m == 2) fechar_volume(lista, m);
                    break;
                }
                const int cull = (int)(isp >> 27 & 3);
                if (tipo >= 15) {
                    Ver v[4] = {sprite, sprite, sprite, sprite};
                    for (int j = 0; j < 3; j++) v[j].x = fl(w[1 + j * 3]), v[j].y = fl(w[2 + j * 3]), v[j].z = fl(w[3 + j * 3]);
                    v[3].x = fl(w[10]), v[3].y = fl(w[11]);
                    if (tipo == 16) for (int j = 0; j < 3; j++) v[j].u = uv16(w[13 + j] >> 16), v[j].v = uv16(w[13 + j] & 0xFFFF);
                    // O quarto canto está no mesmo plano dos outros três.
                    const float det = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
                    if (det == 0 || !std::isfinite(det)) break;
                    const float w1 = ((v[3].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[3].y - v[0].y)) / det,
                                w2 = ((v[1].x - v[0].x) * (v[3].y - v[0].y) - (v[3].x - v[0].x) * (v[1].y - v[0].y)) / det;
                    const auto no = [&](float a, float b, float c) { return a + (b - a) * w1 + (c - a) * w2; };
                    v[3].z = no(v[0].z, v[1].z, v[2].z), v[3].u = no(v[0].u, v[1].u, v[2].u), v[3].v = no(v[0].v, v[1].v, v[2].v);
                    por(v[0], v[1], v[2], lista, cull, k), por(v[0], v[2], v[3], lista, cull, k);
                    break;
                }
                Ver v{};
                v.x = fl(w[1]), v.y = fl(w[2]), v.z = fl(w[3]);
                const auto uv = [&](int j, float& a, float& b) { a = uv16(w[j] >> 16), b = uv16(w[j] & 0xFFFF); };
                const auto luz = [&](const float* c, float i) { i = std::clamp(limpo(i), 0.0f, 1.0f); return cor_f(c[0], c[1] * i, c[2] * i, c[3] * i); };
                const auto quatro = [&](int j) { return cor_f(fl(w[j]), fl(w[j + 1]), fl(w[j + 2]), fl(w[j + 3])); };
                switch (tipo) {
                    case 0: v.cor = w[6]; break;
                    case 1: v.cor = quatro(4); break;
                    case 2: v.cor = luz(face[0], fl(w[6])); break;
                    case 3: v.u = fl(w[4]), v.v = fl(w[5]), v.cor = w[6], v.ofs = w[7]; break;
                    case 4: uv(4, v.u, v.v), v.cor = w[6], v.ofs = w[7]; break;
                    case 5: v.u = fl(w[4]), v.v = fl(w[5]), v.cor = quatro(8), v.ofs = quatro(12); break;
                    case 6: uv(4, v.u, v.v), v.cor = quatro(8), v.ofs = quatro(12); break;
                    case 7: v.u = fl(w[4]), v.v = fl(w[5]), v.cor = luz(face[0], fl(w[6])), v.ofs = luz(faceo, fl(w[7])); break;
                    case 8: uv(4, v.u, v.v), v.cor = luz(face[0], fl(w[6])), v.ofs = luz(faceo, fl(w[7])); break;
                    case 9: v.cor = w[4], v.cor1 = w[5]; break;
                    case 10: v.cor = luz(face[0], fl(w[4])), v.cor1 = luz(face[1], fl(w[5])); break;
                    default: {   // 11 a 14: textura e dois volumes
                        if (tipo & 1) v.u = fl(w[4]), v.v = fl(w[5]), v.u1 = fl(w[8]), v.v1 = fl(w[9]);
                        else uv(4, v.u, v.v), uv(8, v.u1, v.v1);
                        if (tipo < 13) v.cor = w[6], v.ofs = w[7], v.cor1 = w[10], v.ofs1 = w[11];
                        else v.cor = luz(face[0], fl(w[6])), v.ofs = luz(face[0], fl(w[7])), v.cor1 = luz(face[1], fl(w[10])), v.ofs1 = luz(face[1], fl(w[11]));
                    }
                }
                if (n < 2) f[n++] = v;
                else {
                    f[2] = v;
                    if (impar) por(f[1], f[0], f[2], lista, cull, k);
                    else por(f[0], f[1], f[2], lista, cull, k);
                    f[0] = f[1], f[1] = f[2], impar = !impar;
                }
                if (p >> 28 & 1) n = 0, impar = false;
                break;
            }
        }
    }
    for (int j : {1, 3}) if (!tocados_.empty() && lista == j) fechar_volume(j, 0);
    for (uint32_t b : tocados_) ult_[b] = -1;
    tocados_.clear();
}

void Quadro::montar(const ListaTa& l, const uint32_t* reg, const Vram& v) {
    tri.clear(), ver.clear(), pol.clear(), item.clear();
    // O tamanho vem do recorte do quadro de vídeo, desfeita a escala do fim do desenho.
    const uint32_t esc = reg[REscala >> 2], ev = esc & 0xFFFF;
    larg = ((int)(reg[RCorteX >> 2] >> 16 & 0x7FF) + 1) << (esc >> 16 & 1);
    alt = (int)(reg[RCorteY >> 2] >> 16 & 0x3FF) + 1;
    if (ev && ev != 0x400 && ev != 0x401 && !(esc >> 17 & 1)) alt = (int)((int64_t)alt * ev + 512) >> 10;
    if (meios == 4 && (larg > 640 || alt > 512)) meios = 2;   // já é grande: o dobro não cabe
    if (meios != 2) larg = (larg * meios + 1) / 2, alt = (alt * meios + 1) / 2;
    larg = std::clamp(larg, 1, 1280), alt = std::clamp(alt, 1, 1024);
    bx_ = (larg + 31) / 32, by_ = (alt + 31) / 32;
    cull_ = std::fabs(limpo(fl(reg[RCull >> 2])));
    const int nb = bx_ * by_;
    ult_.assign((size_t)nb, -1), tocados_.clear();

    // As passadas, do primeiro bloco da lista de regiões.
    const bool seis = reg[RFpuCfg >> 2] >> 21 & 1;
    const uint32_t reg0 = reg[RRegiao >> 2] & 0xFFFFFC, passo = seis ? 24 : 20;
    uint32_t marcas[16];
    int np = 0;
    for (uint32_t a = reg0, um = 0; np < 16; np++, a += passo) {
        const uint32_t c = v.ler32(a);
        if (!np) um = c & 0x3FFC;
        else if ((c & 0x3FFC) != um) break;
        marcas[np] = ((c >> 30 & 1) ? 0u : 1u) | (seis ? c >> 28 & 2 : (reg[RFeed >> 2] & 1) << 1);
        if (c >> 31) { np++; break; }
    }
    const int nl = (int)l.passadas.size() + 1;
    np = std::clamp(np, 1, nl);
    q.assign((size_t)(16 + 16 + np * 5 * nb + 1), 0);
    q[0] = larg, q[1] = alt, q[2] = bx_, q[3] = nb, q[4] = np, q[5] = (int32_t)(reg[RPtRef >> 2] & 255);
    q[6] = (int32_t)reg[RNevoaTab >> 2], q[7] = (int32_t)reg[RNevoaVert >> 2], q[8] = (int32_t)(reg[RNevoaDens >> 2] & 0xFFFF);
    q[9] = (int32_t)reg[RLimMax >> 2], q[10] = (int32_t)reg[RLimMin >> 2], q[11] = (int32_t)(reg[RSombra >> 2] & 0x1FF), q[12] = (int32_t)reg[RTexCtl >> 2];
    for (int k = 0; k < np; k++) {
        for (auto& e : ent_) e.clear();
        q[(size_t)(16 + k)] = (int32_t)marcas[k];
        if (!k) fundo(reg, v);
        const size_t de = k ? l.passadas[(size_t)k - 1] : 0, ate = k + 1 < nl ? l.passadas[(size_t)k] : l.d.size();
        passada(l.d.data() + de, l.d.data() + ate, reg);
        // Por bloco, sem mudar a ordem.
        for (int j = 0; j < 5; j++) {
            conta_.assign((size_t)nb + 1, 0);
            for (const Entrada& e : ent_[j]) conta_[e.bloco + 1] += 2;
            uint32_t soma = (uint32_t)item.size();
            for (int b = 0; b <= nb; b++) soma += conta_[(size_t)b], conta_[(size_t)b] = soma;
            int32_t* ls = &q[(size_t)(32 + (k * 5 + j) * nb)];
            for (int b = 0; b <= nb; b++) ls[b] = (int32_t)conta_[(size_t)b];
            item.resize(item.size() + ent_[j].size() * 2);
            for (const Entrada& e : ent_[j]) { uint32_t& o = conta_[e.bloco]; item[o] = e.tri, item[o + 1] = e.caixa, o += 2; }
        }
    }

    // Paleta, névoa e tabelas.
    x.resize(1152 + 336);
    const uint32_t fmt = reg[RPalCtl >> 2] & 3;
    for (uint32_t k = 0; k < 1024; k++) {
        const uint32_t c = reg[(RPaleta >> 2) + k];
        const auto b5 = [](uint32_t t) { t &= 31; return t << 3 | t >> 2; };
        uint32_t r = c;
        if (fmt == 0) r = (c >> 15 & 1 ? 0xFF000000u : 0) | b5(c >> 10) << 16 | b5(c >> 5) << 8 | b5(c);
        else if (fmt == 1) r = 0xFF000000u | b5(c >> 11) << 16 | ((c >> 5 & 63) << 2 | (c >> 9 & 3)) << 8 | b5(c);
        else if (fmt == 2) r = ((c & 0xF000) << 12 | (c & 0xF00) << 8 | (c & 0xF0) << 4 | (c & 15)) * 17;
        x[k] = (int32_t)r;
    }
    for (uint32_t k = 0; k < 128; k++) x[1024 + k] = (int32_t)(reg[(RNevoa >> 2) + k] & 0xFFFF);
    for (int k = 0; k < 320; k++) x[(size_t)(1152 + k)] = (int32_t)std::lround(std::sin(k * 3.14159265358979 / 128) * 16384);
    for (int k = 0; k < 16; k++) x[(size_t)(1472 + k)] = k ? (int32_t)std::lround(std::log2(k / 4.0) * 256) : 0;
}
}  // namespace rhemu::dc
