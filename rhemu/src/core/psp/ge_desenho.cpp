// RH-Emu — PSP: GE, da lista de vértices aos triângulos (S5).
#include <algorithm>
#include <cmath>

#include "ge.hpp"

namespace rhemu::psp {

namespace {
float f24(uint32_t v) {
    v <<= 8;
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
// O chip calcula potências com log2 e 2^x por partes retas (medido pelo gpu/lighting/specular).
float potencia(float x, float e) {
    if (x <= 0) return e == 0 ? 1.f : 0.f;
    int k;
    const float m = std::frexp(x, &k) * 2, l = ((float)(k - 1) + m - 1) * e, i = std::floor(l);
    return std::ldexp(1 + l - i, (int)std::clamp(i, -120.f, 120.f));
}
uint32_t junta(float r, float g, float b, uint32_t a) {
    const auto k = [](float x) { return (uint32_t)std::clamp((int)(x + 0.01f), 0, 255); };
    return k(r) | k(g) << 8 | k(b) << 16 | a << 24;
}
void vezes43(const float* m, const float* v, float* s) {
    for (int i = 0; i < 3; i++) s[i] = v[0] * m[i] + v[1] * m[3 + i] + v[2] * m[6 + i] + m[9 + i];
}
void vezes33(const float* m, const float* v, float* s) {
    for (int i = 0; i < 3; i++) s[i] = v[0] * m[i] + v[1] * m[3 + i] + v[2] * m[6 + i];
}
float escalar(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void normaliza(float* v) {
    const float k = std::sqrt(escalar(v, v));
    if (k > 0) v[0] /= k, v[1] /= k, v[2] /= k;
    else v[0] = v[1] = 0, v[2] = 1;
}
uint32_t abre_cor(int f, const uint8_t* b) {
    if (f == 7) {
        uint32_t c;
        std::memcpy(&c, b, 4);
        return c;
    }
    uint16_t c;
    std::memcpy(&c, b, 2);
    return f == 4 ? g3d::abrir565(c) | 0xFF000000 : f == 5 ? g3d::abrir5551(c) : g3d::abrir4444(c);
}
uint64_t resumir(const uint8_t* d, size_t n) {
    uint64_t h = 0x9E3779B97F4A7C15ull ^ n, k;
    for (; n >= 8; d += 8, n -= 8) std::memcpy(&k, d, 8), h = (h ^ k) * 0xD6E8FEB86659FD93ull, h ^= h >> 32;
    k = 0;
    std::memcpy(&k, d, n);
    h = (h ^ k) * 0xD6E8FEB86659FD93ull;
    return h ^ h >> 29;
}
constexpr uint8_t kBitsTex[16] = {16, 16, 16, 32, 4, 8, 16, 32, 4, 8, 8, 0, 0, 0, 0, 0};
}  // namespace

// ------------------------------------------------------------------ estado
void Ge::preparar() {
    using namespace g3d;
    if (!sujo) return;
    sujo = false;
    const auto lig = [&](int c) { return (int32_t)(cmd[c] & 1); };
    const auto b = [&](int c, int s) { return (int32_t)(cmd[c] >> s & 255); };
    e = {};
    Alvo a;
    const uint32_t cor = cmd[0x9C] & 0x1FFFF0, z = cmd[0x9E] & 0x1FFFF0;
    a.formato = (int32_t)(cmd[0xD2] & 3);
    a.passo = cmd[0x9D] & 0x7FC, a.passo_z = cmd[0x9F] & 0x7FC;
    if (!a.passo) a.passo = 512;
    a.cor = p.vram.data() + cor;
    a.linhas = (kVram - cor) / (a.passo * (a.formato == F8888 ? 4 : 2));
    if (a.passo_z) a.z = reinterpret_cast<uint16_t*>(p.vram.data() + z), a.linhas_z = (kVram - z) / (a.passo_z * 2);
    d.alvo(a), alvo = a, faixa_nova = true;
    e.formato = a.formato;
    e.alfa_estencil = 1;
    const auto corte = [&](int c, int s) { return (int32_t)(cmd[c] >> s & 0x3FF); };
    e.tes_x0 = std::max(corte(0xD4, 0), corte(0x15, 0)), e.tes_y0 = std::max(corte(0xD4, 10), corte(0x15, 10));
    e.tes_x1 = std::min(corte(0xD5, 0), corte(0x16, 0)), e.tes_y1 = std::min(corte(0xD5, 10), corte(0x16, 10));
    e.plano = !lig(0x50);
    const bool limpa = lig(0xD3);
    e.limpar = limpa;
    if (lig(0x20)) {
        e.pontilha = 1;
        for (int i = 0; i < 4; i++) e.pont[i] = (int32_t)(cmd[0xE2 + i] & 0xFFFF);
    }
    if (limpa) {
        e.limpa_cor = cmd[0xD3] >> 8 & 1, e.limpa_alfa = cmd[0xD3] >> 9 & 1, e.limpa_z = cmd[0xD3] >> 10 & 1;
        return;
    }
    if (!(cmd[0x12] >> 23 & 1)) e.z_min = (int32_t)(cmd[0xD6] & 0xFFFF), e.z_max = (int32_t)(cmd[0xD7] & 0xFFFF);
    if (lig(0x1E)) preparar_textura();
    else tex = {};
    if (e.textura) {
        e.func = std::min((int32_t)(cmd[0xC9] & 7), (int32_t)Soma);
        e.usa_alfa = cmd[0xC9] >> 8 & 1;
        e.cor_ambiente = (int32_t)(cmd[0xCA] & 0xFFFFFF);
        e.min_linear = cmd[0xC6] & 1, e.mag_linear = cmd[0xC6] >> 8 & 1;
        e.borda_s = cmd[0xC7] & 1, e.borda_t = cmd[0xC7] >> 8 & 1;
        e.tex_larg = (int32_t)tex.larg, e.tex_alt = (int32_t)tex.alt;
        e.dobra = cmd[0xC9] >> 16 & 1;
    }
    if (lig(0x22)) e.testa_alfa = (int32_t)(cmd[0xDB] & 7), e.ref_alfa = b(0xDB, 8), e.masc_alfa = b(0xDB, 16);
    if (lig(0x27)) e.testa_cor = (int32_t)(cmd[0xD8] & 3), e.ref_cor = (int32_t)(cmd[0xD9] & 0xFFFFFF), e.masc_cor = (int32_t)(cmd[0xDA] & 0xFFFFFF);
    if (lig(0x1F) && !(cmd[0x12] >> 23 & 1)) e.neblina = 1, e.cor_neblina = (int32_t)(cmd[0xCF] & 0xFFFFFF);
    if (lig(0x23) && a.z) e.testa_z = (int32_t)(cmd[0xDE] & 7), e.grava_z = !(cmd[0xE7] & 1);
    if (lig(0x24)) {
        e.estencil = 1, e.est_func = (int32_t)(cmd[0xDC] & 7), e.est_ref = b(0xDC, 8), e.est_masc = b(0xDC, 16);
        e.est_falha = (int32_t)(cmd[0xDD] & 7), e.est_zfalha = (int32_t)(cmd[0xDD] >> 8 & 7), e.est_passa = (int32_t)(cmd[0xDD] >> 16 & 7);
    }
    if (lig(0x21)) {
        e.mistura = 1, e.fator_s = std::min((int32_t)(cmd[0xDF] & 15), (int32_t)Fixo), e.fator_d = std::min((int32_t)(cmd[0xDF] >> 4 & 15), (int32_t)Fixo);
        e.eq = (int32_t)(cmd[0xDF] >> 8 & 7), e.fixo_s = (int32_t)(cmd[0xE0] & 0xFFFFFF), e.fixo_d = (int32_t)(cmd[0xE1] & 0xFFFFFF);
    }
    if (lig(0x28) && (cmd[0xE6] & 15) != 3) e.logica = (int32_t)(cmd[0xE6] & 15);
    e.protege = (int32_t)((cmd[0xE8] & 0xFFFFFF) | cmd[0xE9] << 24);
}

void Ge::carregar_clut() {
    const uint32_t end = (cmd[0xB0] & 0xFFFFF0) | (cmd[0xB1] & 0x0F0000) << 8, n = std::min((cmd[0xC4] & 63) * 32, 1024u);
    if (const uint8_t* b = n ? ler_mem(end, n) : nullptr) std::memcpy(clut, b, n);
    clut_resumo = resumir(clut, sizeof clut);
    custo += n / 8;
}

void Ge::preparar_textura() {
    // Sem mipmaps interpolados: o nível é o fixo pedido pelo jogo, ou o 0 (D-89).
    const uint32_t maxn = cmd[0xC2] >> 16 & 7;
    uint32_t nv = 0;
    if ((cmd[0xC8] & 3) == 1 && maxn) nv = (uint32_t)std::clamp((int)(int8_t)(cmd[0xC8] >> 16 & 255) >> 4, 0, (int)maxn);
    const uint32_t end = (cmd[0xA0 + nv] & 0xFFFFF0) | (cmd[0xA8 + nv] & 0x0F0000) << 8, f = cmd[0xC3] & 15;
    uint32_t passo = cmd[0xA8 + nv] & 0x7FF;
    const uint32_t L = 1u << std::min(cmd[0xB8 + nv] & 15, 9u), A = 1u << std::min(cmd[0xB8 + nv] >> 8 & 15, 9u);
    tex_escala[0] = (float)(1u << (cmd[0xB8 + nv] & 15)), tex_escala[1] = (float)(1u << (cmd[0xB8 + nv] >> 8 & 15));
    const bool emb = cmd[0xC2] & 1;
    tex = {};
    if (!kBitsTex[f]) return;
    if (f >= 8) passo = (passo + 3) & ~3u;
    if (!passo) passo = L;
    const bool usa_clut = f >= 4 && f <= 7;
    const uint32_t linha = f >= 8 ? passo * kBitsTex[f] / 2 : passo * kBitsTex[f] / 8;
    // No embaralhado as linhas andam em blocos de 16 bytes por 8 linhas.
    const uint32_t linhas = f >= 8 ? (A + 3) / 4 : emb ? (A + 7) & ~7u : A;
    uint32_t bytes = linha * linhas;
    const uint8_t* src = ler_mem(end, bytes);
    if (!src) {
        // A textura passa do fim da memória: usa o que existe.
        const uint32_t e29 = end & 0x3FFFFFFF;
        if (!p.ptr_cru(end)) return;
        const uint32_t fim = e29 >= 0x08000000 ? 0x0A000000 : 0x04200000;
        if (e29 >= fim) return;
        static thread_local std::vector<uint8_t> t;
        t.assign(bytes, 0);
        const uint32_t tem = std::min(bytes, fim - e29);
        if (const uint8_t* q = ler_mem(end, tem)) std::memcpy(t.data(), q, tem);
        src = t.data();
    }
    const bool na_vram = (end & 0x3F000000) == 0x04000000;
    const uint32_t cf = cmd[0xC5] & 0xFFFFFF;
    uint64_t chave = resumir(reinterpret_cast<const uint8_t*>(&end), 4);
    const uint64_t resto[2] = {(uint64_t)f | (uint64_t)passo << 8 | (uint64_t)L << 24 | (uint64_t)A << 40 | (uint64_t)emb << 56, usa_clut ? clut_resumo ^ cf : 0};
    chave ^= resumir(reinterpret_cast<const uint8_t*>(resto), 16);
    Guardada& g = cache[chave];
    g.uso = epoca;
    e.textura = 1;
    const auto entrega = [&] { tex.px = g.px.data(), tex.larg = g.larg, tex.alt = g.alt, tex.id = g.id, tex.versao = g.versao; };
    if (!g.px.empty() && g.epoca == epoca && !na_vram) return entrega();
    // D-481: com o cache preguiçoso, a que não mudou nas últimas conferências só é conferida de novo daqui a alguns quadros.
    if (ot && ot->texturas && !g.px.empty() && !na_vram && g.calma >= 3 && quadros - g.conferida < Otimiza::kQuadrosTextura) return g.epoca = epoca, entrega();
    const uint64_t r = resumir(src, bytes);
    g.epoca = epoca;
    const bool igual = !g.px.empty() && g.resumo == r;
    if (!igual) g.calma = 0;
    else if (g.conferida != quadros) g.calma++;
    g.conferida = quadros;
    if (igual) return entrega();
    if (!g.id) g.id = prox_tex++;
    if (!g.px.empty()) d.fila.esperar();   // um desenho pendente pode estar lendo a versão de antes
    g.resumo = r, g.larg = L, g.alt = A, g.versao++;
    g.px.assign((size_t)L * A, 0);

    std::vector<uint8_t> solto;
    if (emb && f < 8) {
        solto.assign(std::max<size_t>((size_t)linha * linhas, 16), 0);
        const uint32_t bl = linha / 16;
        const uint8_t* q = src;
        for (uint32_t y = 0; y + 8 <= linhas; y += 8)
            for (uint32_t x = 0; x < bl; x++)
                for (uint32_t k = 0; k < 8; k++, q += 16) std::memcpy(&solto[(y + k) * linha + x * 16], q, 16);
        src = solto.data();
    }
    // A CLUT toda aberta.
    uint32_t pal[256] = {};
    const uint32_t desl = cf >> 2 & 31, masc = cf >> 8 & 255, base = (cf >> 16 & 31) << 4, fc = cf & 3;
    if (usa_clut)
        for (uint32_t i = 0; i < 256; i++) {
            const uint32_t k = (i | base) & (fc == 3 ? 255 : 511);
            pal[i] = abre_cor(4 + (int)fc, clut + (fc == 3 ? 4 * k : 2 * k));
        }
    const auto indice = [&](uint32_t v) { return pal[(v >> desl) & masc]; };
    const uint32_t lu = std::min(L, passo);
    for (uint32_t y = 0; y < A && f < 8; y++) {
        const uint8_t* l_ = src + y * linha;
        uint32_t* o = &g.px[(size_t)y * L];
        for (uint32_t x = 0; x < lu; x++) {
            uint16_t c16;
            uint32_t c32;
            switch (f) {
                case 0: case 1: case 2: o[x] = abre_cor(4 + (int)f, l_ + 2 * x); break;
                case 3: std::memcpy(&o[x], l_ + 4 * x, 4); break;
                case 4: o[x] = indice(l_[x / 2] >> 4 * (x & 1) & 15); break;
                case 5: o[x] = indice(l_[x]); break;
                case 6: std::memcpy(&c16, l_ + 2 * x, 2), o[x] = indice(c16); break;
                default: std::memcpy(&c32, l_ + 4 * x, 4), o[x] = indice(c32);
            }
        }
        for (uint32_t x = lu; x < L; x++) o[x] = o[x % lu];
    }
    if (f >= 8) {
        // DXT com a ordem do PSP: índices primeiro, depois as duas cores, depois o alfa.
        const uint32_t tb = f == 8 ? 8 : 16;
        for (uint32_t by = 0; by < A; by += 4)
            for (uint32_t bx = 0; bx < L; bx += 4) {
                const size_t q = ((size_t)(by / 4) * (passo / 4) + bx / 4) * tb;
                if (q + tb > bytes) continue;
                const uint8_t* b = src + q;
                uint16_t c0, c1;
                std::memcpy(&c0, b + 4, 2), std::memcpy(&c1, b + 6, 2);
                // As cores do DXT são BGR, ao contrário do resto do PSP.
                const auto abre = [](uint16_t c) { return (uint32_t)(c >> 11 << 3) | (uint32_t)(c >> 5 & 63) << 10 | (uint32_t)(c & 31) << 19; };
                uint32_t k[4] = {abre(c0) | 0xFF000000, abre(c1) | 0xFF000000, 0, 0};
                const auto mix = [&](uint32_t p1, uint32_t p2, uint32_t dv) {
                    uint32_t s = 0xFF000000;
                    for (int i = 0; i < 24; i += 8) s |= (((k[0] >> i & 255) * p1 + (k[1] >> i & 255) * p2) / dv) << i;
                    return s;
                };
                if (c0 > c1) k[2] = mix(2, 1, 3), k[3] = mix(1, 2, 3);
                else k[2] = mix(1, 1, 2), k[3] = 0;
                uint8_t al[8] = {};
                uint64_t ia = 0;
                if (f == 9) std::memcpy(&ia, b + 8, 8);
                if (f == 10) {
                    std::memcpy(&ia, b + 8, 6);
                    al[0] = b[14], al[1] = b[15];
                    for (int i = 0; i < 6; i++)
                        if (al[0] > al[1]) al[2 + i] = (uint8_t)((al[0] * (6 - i) + al[1] * (1 + i)) / 7);
                        else al[2 + i] = i < 4 ? (uint8_t)((al[0] * (4 - i) + al[1] * (1 + i)) / 5) : i == 4 ? 0 : 255;
                }
                for (uint32_t y = 0; y < 4; y++)
                    for (uint32_t x = 0; x < 4; x++) {
                        if (bx + x >= L || by + y >= A) continue;
                        uint32_t c = k[b[y] >> 2 * x & 3];
                        const uint32_t i = y * 4 + x;
                        if (f == 9) c = (c & 0xFFFFFF) | (uint32_t)(ia >> 4 * i & 15) * 0x11 << 24;
                        if (f == 10) c = (c & 0xFFFFFF) | (uint32_t)al[ia >> 3 * i & 7] << 24;
                        g.px[(size_t)(by + y) * L + bx + x] = c;
                    }
            }
    }
    entrega();
    if (cache.size() > 1500) d.fila.esperar();
    if (cache.size() > 1500)
        for (auto it = cache.begin(); it != cache.end();) it = it->second.uso + 120 < epoca ? cache.erase(it) : std::next(it);
    tex.px = cache[chave].px.data();
}

// ------------------------------------------------------------------ vértices
Ge::FormatoVert Ge::formato() const {
    const uint32_t v = cmd[0x12];
    FormatoVert f;
    f.uv = v & 3, f.cor = v >> 2 & 7, f.n = v >> 5 & 3, f.p = v >> 7 & 3, f.peso = v >> 9 & 3, f.idx = v >> 11 & 3;
    f.pesos = (uint8_t)((v >> 14 & 7) + 1), f.morfo = (uint8_t)((v >> 18 & 7) + 1), f.direto = v >> 23 & 1;
    static const uint32_t t[4] = {0, 1, 2, 4}, tc[8] = {0, 1, 1, 1, 2, 2, 2, 4};
    uint32_t o = 0, m = 1;
    const auto por = [&](uint32_t tam, uint32_t n) {
        if (!tam) return o;
        o = (o + tam - 1) & ~(tam - 1), m = std::max(m, tam);
        const uint32_t r = o;
        o += tam * n;
        return r;
    };
    por(t[f.peso], f.pesos);
    f.o_uv = por(t[f.uv], 2), f.o_cor = por(tc[f.cor], 1), f.o_n = por(t[f.n], 3), f.o_p = por(t[f.p], 3);
    f.um = (o + m - 1) & ~(m - 1);
    f.tam = f.um * f.morfo;
    return f;
}
void Ge::ler_vertice(const FormatoVert& f, const uint8_t* b, VertLido& v) const {
    const auto num = [&](int t, const uint8_t* q, int i, bool sinal, bool cru) -> float {
        if (t == 1) return sinal ? (float)(int8_t)q[i] * (cru ? 1.f : 1 / 128.f) : (float)q[i] * (cru ? 1.f : 1 / 128.f);
        if (t == 2) {
            uint16_t x;
            std::memcpy(&x, q + 2 * i, 2);
            return sinal ? (float)(int16_t)x * (cru ? 1.f : 1 / 32768.f) : (float)x * (cru ? 1.f : 1 / 32768.f);
        }
        float x;
        std::memcpy(&x, q + 4 * i, 4);
        return x;
    };
    v = {};
    float cor[4] = {};
    for (int m = 0; m < f.morfo; m++, b += f.um) {
        const float k = f.morfo == 1 ? 1.f : f24(cmd[0x2C + m]);
        if (f.uv)
            for (int i = 0; i < 2; i++) v.uv[i] += k * num(f.uv, b + f.o_uv, i, false, f.direto);
        if (f.n)
            for (int i = 0; i < 3; i++) v.n[i] += k * num(f.n, b + f.o_n, i, true, false);
        if (f.p) {
            for (int i = 0; i < 2; i++) v.p[i] += k * num(f.p, b + f.o_p, i, true, f.direto);
            v.p[2] += k * num(f.p, b + f.o_p, 2, !f.direto, f.direto);
        }
        if (f.cor >= 4) {
            const uint32_t c = abre_cor(f.cor, b + f.o_cor);
            if (f.morfo == 1) v.cor = c;
            else for (int i = 0; i < 4; i++) cor[i] += k * (float)(c >> 8 * i & 255);
        }
        if (f.peso && m == 0)
            for (int i = 0; i < f.pesos; i++) v.peso[i] = num(f.peso, b, i, false, false);
    }
    if (f.cor < 4) v.cor = (cmd[0x55] & 0xFFFFFF) | cmd[0x58] << 24;
    else if (f.morfo > 1) v.cor = junta(cor[0], cor[1], cor[2], (uint32_t)std::clamp((int)cor[3], 0, 255));
    if (cmd[0x51] & 1) v.n[0] = -v.n[0], v.n[1] = -v.n[1], v.n[2] = -v.n[2];
}

void Ge::iluminar(const float pos[3], const float n[3], uint32_t cor, uint32_t& c1, uint32_t& c2) const {
    const auto rgb = [&](uint32_t c, float* o) { o[0] = (float)(c & 255), o[1] = (float)(c >> 8 & 255), o[2] = (float)(c >> 16 & 255); };
    const uint32_t at = cmd[0x53] & 7;
    float ma[3], md[3], ms[3], ga[3], soma[3], esp[3] = {};
    rgb(at & 1 ? cor : cmd[0x55], ma), rgb(at & 2 ? cor : cmd[0x56], md), rgb(at & 4 ? cor : cmd[0x57], ms), rgb(cmd[0x5C], ga);
    float em[3];
    rgb(cmd[0x54], em);
    const float alfa = (float)(at & 1 ? cor >> 24 : cmd[0x58] & 255) * (float)(cmd[0x5D] & 255) / 255.f;
    for (int i = 0; i < 3; i++) soma[i] = em[i] + ma[i] * ga[i] / 255.f;
    // A câmera olha pelo eixo z da matriz de visão.
    const float olho[3] = {camera[2], camera[5], camera[8]};
    for (int k = 0; k < 4; k++) {
        if (!(cmd[0x18 + k] & 1)) continue;
        const int tipo = cmd[0x5F + k] >> 8 & 3, modo = cmd[0x5F + k] & 3;
        float L[3] = {f24(cmd[0x63 + 3 * k]), f24(cmd[0x64 + 3 * k]), f24(cmd[0x65 + 3 * k])};
        float at_ = 1, foco = 1;
        if (tipo) {
            for (int i = 0; i < 3; i++) L[i] -= pos[i];
            const float dist = std::sqrt(escalar(L, L));
            const float q = f24(cmd[0x7B + 3 * k]) + f24(cmd[0x7C + 3 * k]) * dist + f24(cmd[0x7D + 3 * k]) * dist * dist;
            at_ = q != 0 ? std::clamp(1 / q, 0.f, 1.f) : 1;
            if (dist > 0) L[0] /= dist, L[1] /= dist, L[2] /= dist;
            if (tipo == 2) {
                float dir[3] = {f24(cmd[0x6F + 3 * k]), f24(cmd[0x70 + 3 * k]), f24(cmd[0x71 + 3 * k])};
                normaliza(dir);
                const float ang = escalar(dir, L);
                foco = ang >= f24(cmd[0x8B + k]) ? potencia(std::max(ang, 0.f), std::max(f24(cmd[0x87 + k]), 0.f)) : 0;
            }
        } else {
            normaliza(L);
        }
        const float f = at_ * foco;
        float la[3], ld[3], ls[3];
        rgb(cmd[0x8F + 3 * k], la), rgb(cmd[0x90 + 3 * k], ld), rgb(cmd[0x91 + 3 * k], ls);
        float dif = std::max(escalar(L, n), 0.f);
        if (modo == 2 && dif > 0) dif = potencia(dif, f24(cmd[0x5B]));
        for (int i = 0; i < 3; i++) soma[i] += (ma[i] * la[i] + md[i] * ld[i] * dif) * f / 255.f;
        if (modo == 1) {
            float h[3] = {L[0] + olho[0], L[1] + olho[1], L[2] + olho[2]};
            normaliza(h);
            const float s = escalar(h, n);
            if (dif > 0 && s > 0) {
                const float g = potencia(s, f24(cmd[0x5B])) * f;
                for (int i = 0; i < 3; i++) esp[i] += ms[i] * ls[i] * g / 255.f;
            }
        }
    }
    const bool sep = cmd[0x5E] & 1;
    c1 = junta(soma[0] + (sep ? 0 : esp[0]), soma[1] + (sep ? 0 : esp[1]), soma[2] + (sep ? 0 : esp[2]), (uint32_t)std::clamp((int)alfa, 0, 255));
    c2 = sep ? junta(esp[0], esp[1], esp[2], 0) : 0;
}

Ge::VertRec Ge::transformar(const FormatoVert& f, const VertLido& v) const {
    VertRec s{};
    s.cor = v.cor, s.neb = 1;
    if (f.direto) {
        s.x = v.p[0], s.y = v.p[1], s.z = v.p[2], s.w = 1, s.u = v.uv[0], s.v = v.uv[1];
        return s;
    }
    float pos[3] = {v.p[0], v.p[1], v.p[2]}, n[3] = {v.n[0], v.n[1], v.n[2]};
    if (f.peso) {
        float a[3] = {}, b[3] = {}, t[3];
        for (int i = 0; i < f.pesos; i++) {
            if (v.peso[i] == 0) continue;
            vezes43(osso + 12 * i, v.p, t);
            for (int k = 0; k < 3; k++) a[k] += t[k] * v.peso[i];
            vezes33(osso + 12 * i, v.n, t);
            for (int k = 0; k < 3; k++) b[k] += t[k] * v.peso[i];
        }
        std::copy(a, a + 3, pos), std::copy(b, b + 3, n);
    }
    float m[3], nm[3], c[3];
    vezes43(mundo, pos, m);
    vezes33(mundo, n, nm);
    normaliza(nm);
    vezes43(camera, m, c);
    if (cmd[0x17] & 1) iluminar(m, nm, v.cor, s.cor, s.cor2);
    for (int i = 0; i < 4; i++) (&s.x)[i] = c[0] * proj[i] + c[1] * proj[4 + i] + c[2] * proj[8 + i] + proj[12 + i];
    if (e.neblina) s.neb = std::clamp((c[2] + f24(cmd[0xCD])) * f24(cmd[0xCE]), 0.f, 1.f);
    if (e.textura) {
        const float L = tex_escala[0], A = tex_escala[1];
        switch (cmd[0xC0] & 3) {
            case 1: {
                float o[3], t[3];
                switch (cmd[0xC0] >> 8 & 3) {
                    case 0: std::copy(pos, pos + 3, o); break;
                    case 1: o[0] = v.uv[0], o[1] = v.uv[1], o[2] = 0; break;
                    case 2: std::copy(n, n + 3, o), normaliza(o); break;
                    default: std::copy(n, n + 3, o);
                }
                vezes43(mtex, o, t);
                const float q = t[2] != 0 ? 1 / t[2] : 1;
                s.u = t[0] * q * L, s.v = t[1] * q * A;
                break;
            }
            case 2: {
                const auto luz = [&](uint32_t k) {
                    float L3[3] = {f24(cmd[0x63 + 3 * k]), f24(cmd[0x64 + 3 * k]), f24(cmd[0x65 + 3 * k])};
                    if (L3[0] != 0 || L3[1] != 0 || L3[2] != 0) normaliza(L3);
                    if ((cmd[0x5F + k] & 3) == 1) {  // luz com brilho: vale o vetor do meio
                        L3[0] += camera[2], L3[1] += camera[5], L3[2] += camera[8];
                        normaliza(L3);
                    }
                    return (1 + escalar(L3, nm)) * 0.5f;
                };
                s.u = luz(cmd[0xC1] & 3) * L, s.v = luz(cmd[0xC1] >> 8 & 3) * A;
                break;
            }
            default:
                s.u = (v.uv[0] * f24(cmd[0x48]) + f24(cmd[0x4A])) * L, s.v = (v.uv[1] * f24(cmd[0x49]) + f24(cmd[0x4B])) * A;
        }
    }
    return s;
}

bool Ge::ler_vertices(uint32_t n, std::vector<VertLido>& s, FormatoVert& f) {
    f = formato();
    if (!f.p) return false;
    s.resize(n);
    static const uint32_t ti[4] = {0, 1, 2, 4};
    const uint8_t* ix = nullptr;
    if (f.idx && !(ix = ler_mem(iaddr, n * ti[f.idx]))) return false;
    uint32_t ultimo = ~0u;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t k = i;
        if (f.idx == 1) k = ix[i];
        else if (f.idx == 2) k = ix[2 * i] | ix[2 * i + 1] << 8;
        else if (f.idx == 3) k = ix[4 * i] | ix[4 * i + 1] << 8;  // só 16 bits valem
        if (k == ultimo) { s[i] = s[i - 1]; continue; }
        const uint8_t* b = ler_mem(vaddr + k * f.tam, f.tam);
        if (!b) return false;
        ler_vertice(f, b, s[i]);
        // Sem coordenada de textura vale a do último vértice que teve.
        if (f.uv) uv_ant[0] = s[i].uv[0], uv_ant[1] = s[i].uv[1];
        else s[i].uv[0] = uv_ant[0], s[i].uv[1] = uv_ant[1];
        ultimo = k;
    }
    return true;
}

// ------------------------------------------------------------------ montagem
void Ge::emitir(const VertRec& a, bool direto) {
    g3d::Vertice s{};
    if (direto) {
        s.x = a.x, s.y = a.y, s.z = a.z, s.w = 1;
    } else {
        const float q = 1 / a.w;
        s.x = a.x * q * f24(cmd[0x42]) + f24(cmd[0x45]) - (float)(cmd[0x4C] & 0xFFFF) / 16.f;
        s.y = a.y * q * f24(cmd[0x43]) + f24(cmd[0x46]) - (float)(cmd[0x4D] & 0xFFFF) / 16.f;
        s.z = std::clamp(a.z * q * f24(cmd[0x44]) + f24(cmd[0x47]), 0.f, 65535.f);
        s.w = a.w;
    }
    s.u = a.u, s.v = a.v, s.neblina = a.neb, s.cor = a.cor, s.cor2 = a.cor2;
    saida.push_back(s);
}
// Tudo além do mesmo lado do volume de visão: o GE nem desenha.
bool Ge::fora_dos_lados(std::initializer_list<const VertRec*> v) {
    int k = 15;
    for (const auto* p : v) k &= (p->x > p->w) | (p->x < -p->w) << 1 | (p->y > p->w) << 2 | (p->y < -p->w) << 3;
    return k != 0;
}
void Ge::tri(const VertRec& a, const VertRec& b, const VertRec& c, bool inverte, bool direto, bool culling) {
    const auto oculta = [&](const auto& p0, const auto& p1, const auto& p2) {
        if (!culling || !(cmd[0x1D] & 1) || e.limpar) return false;
        const float area = (p1.x - p0.x) * (p2.y - p0.y) - (p2.x - p0.x) * (p1.y - p0.y);
        return ((area > 0) != inverte) != ((cmd[0x9B] & 1) != 0);
    };
    if (direto) {
        if (oculta(a, b, c)) return;
        emitir(a, true), emitir(b, true), emitir(c, true);
        return;
    }
    if (fora_dos_lados({&a, &b, &c})) return;
    // Recorte pelo plano da frente (z = -w); os outros lados ficam com a tesoura.
    const VertRec* v[3] = {&a, &b, &c};
    float dd[3];
    int fora = 0, longe = 0;
    for (int i = 0; i < 3; i++) dd[i] = v[i]->z + v[i]->w, fora += dd[i] < 0, longe += v[i]->z > v[i]->w;
    if (fora == 3 || ((cmd[0x1C] & 1) && longe == 3)) return;
    if ((fora || longe) && !(cmd[0x1C] & 1)) return;  // sem recorte o GE descarta
    VertRec poli[4];
    int n = 0;
    if (!fora) {
        for (int i = 0; i < 3; i++) poli[n++] = *v[i];
    } else {
        const auto mix = [](const VertRec& x, const VertRec& y, float t) {
            VertRec r;
            const float *fx = &x.x, *fy = &y.x;
            for (int i = 0; i < 7; i++) (&r.x)[i] = fx[i] + (fy[i] - fx[i]) * t;
            const auto cor = [&](uint32_t p1, uint32_t q1) {
                uint32_t k = 0;
                for (int i = 0; i < 32; i += 8) k |= (uint32_t)((float)(p1 >> i & 255) + ((float)(q1 >> i & 255) - (float)(p1 >> i & 255)) * t) << i;
                return k;
            };
            r.cor = cor(x.cor, y.cor), r.cor2 = cor(x.cor2, y.cor2);
            return r;
        };
        for (int i = 0; i < 3; i++) {
            const int j = (i + 1) % 3;
            if (dd[i] >= 0) poli[n++] = *v[i];
            if ((dd[i] >= 0) != (dd[j] >= 0)) poli[n++] = mix(*v[i], *v[j], dd[i] / (dd[i] - dd[j]));
        }
        if (e.plano)
            for (int i = 0; i < n; i++) poli[i].cor = c.cor, poli[i].cor2 = c.cor2;
    }
    for (int i = 0; i < n; i++)
        if (poli[i].w <= 0) return;
    const size_t ini = saida.size();
    for (int i = 0; i < n; i++) emitir(poli[i], false);
    g3d::Vertice q[4];
    std::copy(saida.begin() + (long)ini, saida.end(), q);
    saida.resize(ini);
    // Fora da área de 4096 × 4096 o GE descarta o triângulo inteiro.
    const float ox = (float)(cmd[0x4C] & 0xFFFF) / 16.f, oy = (float)(cmd[0x4D] & 0xFFFF) / 16.f;
    for (int i = 0; i < n; i++)
        if (q[i].x + ox < 0 || q[i].x + ox >= 4096 || q[i].y + oy < 0 || q[i].y + oy >= 4096) return;
    if (oculta(q[0], q[1], q[2])) return;
    for (int i = 1; i + 1 < n; i++) saida.push_back(q[0]), saida.push_back(q[i]), saida.push_back(q[i + 1]);
}
void Ge::mandar(g3d::Prim q) {
    if (saida.empty()) return;
    prender_vram();
    primitivas++;
    if (alvo.passo >= 480) ultimo = {0x04000000 | (cmd[0x9C] & 0x1FFFF0), alvo.passo, (uint32_t)alvo.formato};
    d.desenhar(e, tex, q, saida.data(), (uint32_t)saida.size());
    custo_pintado += saida.size() * 4;
    custo += saida.size() * 4;   // e os pixels, que quem pinta conta
    saida.clear();
}
void Ge::montar(uint32_t tipo, const FormatoVert& f) {
    const size_t n = verts.size();
    const bool D = f.direto;
    const auto fora = [&](const VertRec& a) { return !D && (a.w <= 0 || a.z < -a.w); };
    switch (tipo) {
        case 0:
            for (auto& a : verts)
                if (!fora(a) && (D || !fora_dos_lados({&a}))) emitir(a, D);
            return mandar(g3d::Prim::Pontos);
        case 1: case 2:
            for (size_t i = 0; i + 1 < n; i += tipo == 1 ? 2 : 1)
                if (!fora(verts[i]) && !fora(verts[i + 1]) && (D || !fora_dos_lados({&verts[i], &verts[i + 1]}))) emitir(verts[i], D), emitir(verts[i + 1], D);
            return mandar(g3d::Prim::Linhas);
        case 3:
            for (size_t i = 0; i + 2 < n; i += 3) tri(verts[i], verts[i + 1], verts[i + 2], false, D);
            break;
        case 4:
            for (size_t i = 0; i + 2 < n; i++) tri(verts[i], verts[i + 1], verts[i + 2], i & 1, D);
            break;
        case 5:
            for (size_t i = 1; i + 1 < n; i++) tri(verts[0], verts[i], verts[i + 1], false, D);
            break;
        case 6:
            // Retângulos: a cor, o z e a neblina são do segundo vértice; os cantos trocados giram a textura.
            for (size_t i = 0; i + 1 < n; i += 2) {
                if (fora(verts[i]) || fora(verts[i + 1]) || (!D && fora_dos_lados({&verts[i], &verts[i + 1]}))) continue;
                emitir(verts[i], D), emitir(verts[i + 1], D);
                g3d::Vertice b = saida.back();
                saida.pop_back();
                g3d::Vertice a = saida.back();
                saida.pop_back();
                a.cor = b.cor, a.cor2 = b.cor2, a.z = b.z, a.neblina = b.neblina, a.w = b.w = 1;
                g3d::Vertice c = a, g = b;   // c = (x2, y1), g = (x1, y2)
                c.x = b.x, g.x = a.x;
                if ((a.x < b.x) == (a.y < b.y)) c.u = b.u, c.v = a.v, g.u = a.u, g.v = b.v;
                else c.u = a.u, c.v = b.v, g.u = b.u, g.v = a.v;
                for (const auto& q : {a, c, b, a, b, g}) saida.push_back(q);
            }
            break;
    }
    mandar(g3d::Prim::Triangulos);
}
// D-476: o alvo é uma das telas do jogo e este quadro não vai ser pintado; D-478: é mais estreito que a tela e os efeitos estão
// desligados.
bool Ge::fica_de_fora() const {
    if (!ot || (!ot->pulo.ligado() && !ot->efeitos)) return false;
    const uint32_t alvo_ = cmd[0x9C] & 0x1FFFF0, passo = cmd[0x9D] & 0x7FC;
    const bool tela = ot->pulo.achar([&](uint32_t t) { return t == alvo_; }) != PuloTrocas::kFora;
    if (!tela && passo >= 480) return !ot->pulo.grande(alvo_);
    if (!tela && passo && ot->efeitos) return true;
    return !ot->pulo.pinta(alvo_);
}
uint64_t Ge::custo_medio(uint64_t n) const { return vertices_pintados ? (custo_pintado + tercos_antes) * n / vertices_pintados : n * 40; }
void Ge::primitiva(uint32_t tipo, uint32_t n) {
    static thread_local std::vector<VertLido> lidos;
    static const uint32_t ti[4] = {0, 1, 2, 4};
    if (tipo == 7) tipo = prim_ant;
    else prim_ant = (uint8_t)tipo;
    if (!n) return;
    const FormatoVert f0 = formato();
    if (fica_de_fora()) {
        if (f0.idx) iaddr += n * ti[f0.idx];
        else vaddr += n * f0.tam;
        custo += n * 10 + custo_medio(n);
        return;
    }
    vertices_pintados += n;
    preparar();
    FormatoVert f;
    if (e.tes_x0 <= e.tes_x1 && e.tes_y0 <= e.tes_y1 && ler_vertices(n, lidos, f)) {
        verts.resize(n);
        for (uint32_t i = 0; i < n; i++) verts[i] = transformar(f, lidos[i]);
        montar(tipo, f);
    }
    if (f0.idx) iaddr += n * ti[f0.idx];
    else vaddr += n * f0.tam;
    custo += n * 10;
}

// Bézier e spline: os pontos de controle viram uma malha de triângulos.
void Ge::curva(bool spline) {
    static const uint32_t ti[4] = {0, 1, 2, 4};
    const uint32_t v = cmd[spline ? 6 : 5];
    const int nu = v & 255, nv = v >> 8 & 255, bu = v >> 16 & 3, bv = v >> 18 & 3;
    std::vector<VertLido> c;
    FormatoVert f;
    const FormatoVert f0 = formato();
    if (fica_de_fora()) {
        const uint32_t n = (uint32_t)(nu * nv);
        if (f0.idx) iaddr += n * ti[f0.idx];
        else vaddr += n * f0.tam;
        custo += n * 200 + custo_medio(n * 6);
        return;
    }
    preparar();
    if (nu >= 4 && nv >= 4 && ler_vertices((uint32_t)(nu * nv), c, f)) {
        const int du = std::max<int>(cmd[0x36] & 127, 1), dv = std::max<int>(cmd[0x36] >> 8 & 127, 1);
        const int pu = spline ? nu - 3 : (nu - 1) / 3, pv = spline ? nv - 3 : (nv - 1) / 3;
        if (!f.uv)
            for (int j = 0; j < nv; j++)
                for (int i = 0; i < nu; i++) c[(size_t)(j * nu + i)].uv[0] = (float)i / 3.f, c[(size_t)(j * nu + i)].uv[1] = (float)j / 3.f;
        // Nós da spline: pontas presas repetem o nó.
        const auto nos = [](int n, int b) {
            std::vector<float> k((size_t)n + 4);
            for (int i = 0; i < n + 4; i++) k[(size_t)i] = (float)(i - 3);
            if (b & 1) k[0] = k[1] = k[2] = 0;
            if (b & 2) k[(size_t)n + 1] = k[(size_t)n + 2] = k[(size_t)n + 3] = (float)(n - 3);
            return k;
        };
        const auto pesos = [&](const std::vector<float>& k, int s, float t, float* w, float* dw) {
            if (!spline) {
                const float r = 1 - t;
                w[0] = r * r * r, w[1] = 3 * t * r * r, w[2] = 3 * t * t * r, w[3] = t * t * t;
                dw[0] = -3 * r * r, dw[1] = 3 * r * r - 6 * t * r, dw[2] = 6 * t * r - 3 * t * t, dw[3] = 3 * t * t;
                return;
            }
            const auto base = [&](float x, float* o) {
                float N[4] = {1, 0, 0, 0}, e0[4], d0[4];
                for (int j = 1; j <= 3; j++) {
                    e0[j] = x - k[(size_t)(s + 4 - j)], d0[j] = k[(size_t)(s + 3 + j)] - x;
                    float g = 0;
                    for (int r = 0; r < j; r++) {
                        const float q = d0[r + 1] + e0[j - r], z = q != 0 ? N[r] / q : 0;
                        N[r] = g + d0[r + 1] * z, g = e0[j - r] * z;
                    }
                    N[j] = g;
                }
                std::copy(N, N + 4, o);
            };
            float a[4], b[4];
            const float x = (float)s + t, h = 0.001f, x0 = std::max(x - h, (float)s), x1 = std::min(x + h, (float)s + 1);
            base(x, w), base(x0, a), base(x1, b);
            for (int i = 0; i < 4; i++) dw[i] = (b[i] - a[i]) / (x1 - x0);
        };
        const auto ku = nos(nu, bu), kv = nos(nv, bv);
        const int L = pu * du + 1, A = pv * dv + 1;
        verts.assign((size_t)(L * A), {});
        vertices_pintados += (uint64_t)(L * A);
        for (int j = 0; j < A; j++) {
            const int sv = std::min(j / dv, pv - 1);
            float wv[4], ev[4];
            pesos(kv, sv, (float)(j - sv * dv) / (float)dv, wv, ev);
            for (int i = 0; i < L; i++) {
                const int su = std::min(i / du, pu - 1);
                float wu[4], eu[4], cor[4] = {}, tu[3] = {}, tv[3] = {};
                pesos(ku, su, (float)(i - su * du) / (float)du, wu, eu);
                VertLido s{};
                for (int b = 0; b < 4; b++)
                    for (int a = 0; a < 4; a++) {
                        const VertLido& q = c[(size_t)((sv * (spline ? 1 : 3) + b) * nu + su * (spline ? 1 : 3) + a)];
                        const float w = wu[a] * wv[b];
                        for (int k = 0; k < 3; k++) s.p[k] += q.p[k] * w, tu[k] += q.p[k] * eu[a] * wv[b], tv[k] += q.p[k] * wu[a] * ev[b];
                        for (int k = 0; k < 2; k++) s.uv[k] += q.uv[k] * w;
                        for (int k = 0; k < 4; k++) cor[k] += (float)(q.cor >> 8 * k & 255) * w;
                        for (int k = 0; k < 8; k++) s.peso[k] += q.peso[k] * w;
                    }
                s.cor = junta(cor[0] + .5f, cor[1] + .5f, cor[2] + .5f, (uint32_t)std::clamp((int)(cor[3] + .5f), 0, 255));
                s.n[0] = tu[1] * tv[2] - tu[2] * tv[1], s.n[1] = tu[2] * tv[0] - tu[0] * tv[2], s.n[2] = tu[0] * tv[1] - tu[1] * tv[0];
                normaliza(s.n);
                if (cmd[0x38] & 1) s.n[0] = -s.n[0], s.n[1] = -s.n[1], s.n[2] = -s.n[2];
                verts[(size_t)(j * L + i)] = transformar(f, s);
            }
        }
        const uint32_t pr = cmd[0x37] & 3;
        for (int j = 0; j + 1 < A; j++)
            for (int i = 0; i + 1 < L; i++) {
                const VertRec &a = verts[(size_t)(j * L + i)], &b = verts[(size_t)(j * L + i + 1)], &g = verts[(size_t)((j + 1) * L + i)], &h = verts[(size_t)((j + 1) * L + i + 1)];
                if (pr == 0) tri(a, g, b, false, f.direto), tri(b, g, h, false, f.direto);
                else if (pr == 1) emitir(a, f.direto), emitir(b, f.direto), emitir(a, f.direto), emitir(g, f.direto);
                else emitir(a, f.direto);
            }
        mandar(pr == 0 ? g3d::Prim::Triangulos : pr == 1 ? g3d::Prim::Linhas : g3d::Prim::Pontos);
        custo += (uint64_t)(L * A) * 30;
    }
    if (f0.idx) iaddr += (uint32_t)(nu * nv) * ti[f0.idx];
    else vaddr += (uint32_t)(nu * nv) * f0.tam;
}

// Caixa de conferência: diz ao BJUMP se tudo ficou fora da tela.
void Ge::caixa(uint32_t n) {
    static const uint32_t ti[4] = {0, 1, 2, 4};
    std::vector<VertLido> c;
    FormatoVert f;
    const FormatoVert f0 = formato();
    fora_da_tela = 0;
    if (n && ler_vertices(n, c, f) && !f.direto) {
        uint32_t todos = 63;
        for (auto& v : c) {
            float m[3], q[3], w[4];
            vezes43(mundo, v.p, m), vezes43(camera, m, q);
            for (int i = 0; i < 4; i++) w[i] = q[0] * proj[i] + q[1] * proj[4 + i] + q[2] * proj[8 + i] + proj[12 + i];
            const float sx = w[0] * f24(cmd[0x42]) + (f24(cmd[0x45]) - (float)(cmd[0x4C] & 0xFFFF) / 16.f) * w[3];
            const float sy = w[1] * f24(cmd[0x43]) + (f24(cmd[0x46]) - (float)(cmd[0x4D] & 0xFFFF) / 16.f) * w[3];
            uint32_t k = 0;
            if (sx < (float)(cmd[0xD4] & 1023) * w[3]) k |= 1;
            if (sx > (float)((cmd[0xD5] & 1023) + 1) * w[3]) k |= 2;
            if (sy < (float)(cmd[0xD4] >> 10 & 1023) * w[3]) k |= 4;
            if (sy > (float)((cmd[0xD5] >> 10 & 1023) + 1) * w[3]) k |= 8;
            if (w[2] < -w[3]) k |= 16;
            todos &= k;
        }
        fora_da_tela = todos != 0;
    }
    if (f0.idx) iaddr += n * ti[f0.idx];
    else vaddr += n * f0.tam;
    custo += n * 20;
}

void Ge::copiar_bloco() {
    const uint32_t src = (cmd[0xB2] & 0xFFFFF0) | (cmd[0xB3] & 0xFF0000) << 8, dst = (cmd[0xB4] & 0xFFFFF0) | (cmd[0xB5] & 0xFF0000) << 8;
    const uint32_t ps = cmd[0xB3] & 0x7F8, pd = cmd[0xB5] & 0x7F8, bpp = cmd[0xEA] & 1 ? 4 : 2;
    const uint32_t sx = cmd[0xEB] & 1023, sy = cmd[0xEB] >> 10 & 1023, dx = cmd[0xEC] & 1023, dy = cmd[0xEC] >> 10 & 1023;
    const uint32_t L = (cmd[0xEE] & 1023) + 1, A = (cmd[0xEE] >> 10 & 1023) + 1;
    // D-480: a cópia de um desenho pendente para a memória principal leva o que houver lá, sem esperar por ele.
    const bool sem_espera = ot && ot->leituras && (src & 0x1F000000) == 0x04000000 && (dst & 0x1C000000) == 0x08000000;
    if (!sem_espera) vram_pronta();
    if (ot && (dst & 0x1F000000) == 0x04000000) {   // um quadro inteiro trazido por cópia também é imagem (D-476)
        const uint32_t ini = dst & 0x1FFFF0;
        ot->pulo.escreveu(ini, L * A / 32);   // 480x272 = 4096
    }
    for (uint32_t y = 0; y < A; y++) {
        const uint8_t* s = sem_espera ? p.ptr_cru(src + ((sy + y) * ps + sx) * bpp, L * bpp) : p.ptr(src + ((sy + y) * ps + sx) * bpp, L * bpp);
        const uint32_t ed = dst + ((dy + y) * pd + dx) * bpp;
        uint8_t* o = p.ptr(ed, L * bpp);
        if (!s || !o) continue;
        std::memmove(o, s, L * bpp);
        p.mudou(ed, L * bpp);
    }
    d.memoria_mudou();
    epoca++;
    sujo = true;
    custo += (uint64_t)L * A * bpp / 4;
}

}  // namespace rhemu::psp
