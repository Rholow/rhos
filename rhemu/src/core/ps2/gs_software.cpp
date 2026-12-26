// RH-Emu — GS do PS2 desenhado pelo processador (S6): a referência. O sombreador gs.comp faz as mesmas contas, na mesma
// ordem: mudou aqui, muda lá.
#include "gs.hpp"

namespace rhemu::ps2 {
namespace {
// A posição na textura presa a uma faixa que cabe nas contas. A ordem importa: um NaN (0/0 no S, T e Q) vira o limite de
// baixo em todo processador, em vez de passar adiante.
inline float na_faixa(float x) { return std::min(65536.f, std::max(-65536.f, x)); }

struct Pintor {
    const EstadoGs& e;
    const PrimGs& p;
    uint8_t* m;
    const uint32_t* pal;
    // estado aberto
    const uint32_t bits = bits_gs(e.fpsm), zbits = bits_gs(e.zpsm);
    const bool tex = e.prim & 16, neblina = e.prim & 32, mistura = e.prim & 64, fst = e.prim & 256;
    const uint32_t psm = e.tex0_lo >> 20 & 63, tw = std::min(e.tex0_lo >> 26 & 15, 10u), th = std::min((e.tex0_lo >> 30 | (e.tex0_hi & 3) << 2), 10u);
    const uint32_t tcc = e.tex0_hi >> 2 & 1, tfx = e.tex0_hi >> 3 & 3;
    const uint32_t mxl = e.tex1_lo >> 2 & 7, mmag = e.tex1_lo >> 5 & 1, mmin = e.tex1_lo >> 6 & 7, lcm = e.tex1_lo & 1, L = e.tex1_lo >> 19 & 3;
    const int32_t K = (int32_t)(e.tex1_k << 20) >> 20;
    const uint32_t wms = e.clamp_lo & 3, wmt = e.clamp_lo >> 2 & 3, minu = e.clamp_lo >> 4 & 1023, maxu = e.clamp_lo >> 14 & 1023,
                   minv = (e.clamp_lo >> 24 | e.clamp_hi << 8) & 1023, maxv = e.clamp_hi >> 2 & 1023;

    static float plano(const float (&s)[3], float fx, float fy) {
        const float base = s[0] + s[2] * fy;
        return base + s[1] * fx;
    }
    static int canal(const float (&s)[3], float fx, float fy) { return (int)std::min(std::max(plano(s, fx, fy), 0.f), 255.f); }
    uint32_t le(uint32_t a, uint32_t b) const {   // a em meios bytes
        uint32_t w;
        std::memcpy(&w, m + (a >> 1 & ~3u), 4);
        w >>= 4 * (a & 7);
        return b == 32 ? w : w & ((1u << b) - 1);
    }
    static int borda(uint32_t modo, int x, uint32_t t, uint32_t mn, uint32_t mx) {
        switch (modo) {
            case 0: return x & (int)(t - 1);
            case 1: return std::clamp(x, 0, (int)t - 1);
            case 2: return std::min(std::max(x, (int)mn), (int)mx);
            default: return (int)(((uint32_t)x & mn) | mx);
        }
    }
    uint32_t texel(uint32_t bp, uint32_t bw, int x, int y) const {
        const uint32_t v = le(endereco_gs(psm, bp, bw, (uint32_t)x, (uint32_t)y), bits_gs(psm));
        const uint32_t ta0 = e.texa_lo & 255, aem = e.texa_lo >> 15 & 1;
        switch (bits_gs(psm)) {
            case 32: return v;
            case 24: return v | (aem && !v ? 0 : ta0) << 24;
            case 16: return (abrir16_gs(v) & 0xFFFFFF) | (v >> 15 ? e.texa_hi : aem && !v ? 0 : ta0) << 24;
            default: return pal[v];
        }
    }
    uint32_t amostra(float fx, float fy) const {
        float u = plano(p.s, fx, fy), v = plano(p.t, fx, fy), q = plano(p.q, fx, fy);
        if (!fst && p.tipo != 6) u = u / q, v = v / q;
        uint32_t nivel = 0;
        bool linear = mmag;
        if (mxl || (mmin & 1) != mmag || mmin == 4) {
            int32_t lod = K;
            if (!lcm) {
                uint32_t b = 0x3F800000;
                if (p.tipo == 6 && !fst) b = (uint32_t)p.sobra[0];
                else if (!fst) std::memcpy(&b, &q, 4);
                lod = -(((int32_t)(b >> 19 & 0xFFF) - (127 << 4)) * (1 << L)) + K;
            }
            if (lod > 0) {
                linear = mmin == 1 || mmin >= 4;
                if (mmin >= 2) nivel = std::min({(uint32_t)(lod + 8) >> 4, mxl, 6u});
            }
        }
        uint32_t bp = e.tex0_lo & 0x3FFF, bw = e.tex0_lo >> 14 & 63;
        if (nivel) {
            const uint32_t k = (nivel - 1) % 3, w = (nivel - 1) / 3 * 2, m0 = e.mip[w], m1 = e.mip[w + 1];
            bp = k == 0 ? m0 & 0x3FFF : k == 1 ? (m0 >> 20 | m1 << 12) & 0x3FFF : m1 >> 8 & 0x3FFF;
            bw = k == 0 ? m0 >> 14 & 63 : k == 1 ? m1 >> 2 & 63 : m1 >> 22 & 63;
            const float esc = 1.f / (float)(1u << nivel);
            u = u * esc, v = v * esc;
        }
        const uint32_t l = std::max(1u, (1u << tw) >> nivel), a = std::max(1u, (1u << th) >> nivel);
        u = na_faixa(u), v = na_faixa(v);
        const auto bu = [&](int x) { return borda(wms, x, l, minu >> nivel, maxu >> nivel); };
        const auto bv = [&](int y) { return borda(wmt, y, a, minv >> nivel, maxv >> nivel); };
        if (!linear) return texel(bp, bw, bu((int)std::floor(u)), bv((int)std::floor(v)));
        const int iu = (int)std::floor(u * 16.f) - 8, iv = (int)std::floor(v * 16.f) - 8, fu = iu & 15, fv = iv & 15;
        const int u0 = bu(iu >> 4), u1 = bu((iu >> 4) + 1), v0 = bv(iv >> 4), v1 = bv((iv >> 4) + 1);
        const uint32_t t00 = texel(bp, bw, u0, v0), t10 = texel(bp, bw, u1, v0), t01 = texel(bp, bw, u0, v1), t11 = texel(bp, bw, u1, v1);
        uint32_t r = 0;
        for (int s = 0; s < 32; s += 8)
            r |= (((t00 >> s & 255) * (uint32_t)((16 - fu) * (16 - fv)) + (t10 >> s & 255) * (uint32_t)(fu * (16 - fv)) + (t01 >> s & 255) * (uint32_t)((16 - fu) * fv) + (t11 >> s & 255) * (uint32_t)(fu * fv)) >> 8) << s;
        return r;
    }
    void pixel(int x, int y) const {
        const float fx = (float)(x - p.x0), fy = (float)(y - p.y0);
        if (p.tipo == 1) {
            const float k = p.ini + p.inc * (p.a[0] ? fy : fx) + 0.5f;
            if ((p.a[0] ? x : y) != (int)std::floor(k)) return;
        }
        // profundidade
        uint32_t z = p.z;
        if (p.tipo == 1 || p.tipo == 3) {
            const float d = plano(p.dz, fx, fy), alto = std::floor(d * (1.f / 256));
            const uint32_t dz = ((uint32_t)(int32_t)alto << 8) + (uint32_t)(int32_t)std::floor(d - alto * 256.f);
            z += dz;
            if (d < 0 ? z > p.z : z < p.z) z = d < 0 ? 0 : ~0u;
        }
        if (zbits != 32) z = std::min(z, (1u << zbits) - 1);
        int c[4] = {canal(p.r, fx, fy), canal(p.g, fx, fy), canal(p.bl, fx, fy), canal(p.al, fx, fy)};
        if (tex) {
            const uint32_t t = amostra(fx, fy);
            const int ta = (int)(t >> 24), fa = c[3];
            for (int k = 0; k < 3; k++) {
                const int v = (int)(t >> 8 * k & 255);
                c[k] = tfx == 1 ? v : tfx == 0 ? std::min(v * c[k] >> 7, 255) : std::min((v * c[k] >> 7) + fa, 255);
            }
            if (tcc) c[3] = tfx == 0 ? std::min(ta * fa >> 7, 255) : tfx == 2 ? std::min(ta + fa, 255) : ta;
        }
        if (neblina) {
            const int f = canal(p.fog, fx, fy);
            for (int k = 0; k < 3; k++) c[k] = (c[k] * f + (int)(e.fogcol >> 8 * k & 255) * (255 - f)) >> 8;
        }
        // testes
        bool grava_cor = true, grava_z = !e.zmsk, so_rgb = false;
        if (e.test_lo & 1) {
            const int ref = (int)(e.test_lo >> 4 & 255), a = c[3];
            bool ok = true;
            switch (e.test_lo >> 1 & 7) {
                case 0: ok = false; break;
                case 2: ok = a < ref; break;
                case 3: ok = a <= ref; break;
                case 4: ok = a == ref; break;
                case 5: ok = a >= ref; break;
                case 6: ok = a > ref; break;
                case 7: ok = a != ref; break;
                default: break;
            }
            if (!ok) switch (e.test_lo >> 12 & 3) {
                case 0: return;
                case 1: grava_z = false; break;
                case 2: grava_cor = false; break;
                default: grava_z = false, so_rgb = bits == 32;
            }
        }
        const uint32_t onde = endereco_gs(e.fpsm, e.fbp, e.fbw, (uint32_t)x, (uint32_t)y), d = le(onde, bits == 24 ? 32 : bits);
        if ((e.test_lo >> 14 & 1) && bits != 24 && ((bits == 32 ? d >> 31 : d >> 15 & 1) != (e.test_lo >> 15 & 1))) return;
        const uint32_t zonde = endereco_gs(e.zpsm, e.zbp, e.fbw, (uint32_t)x, (uint32_t)y);
        if (e.test_lo >> 16 & 1) {
            const uint32_t zt = e.test_lo >> 17 & 3;
            if (zt == 0) return;
            if (zt >= 2) {
                const uint32_t zd = le(zonde, zbits);
                if (zt == 2 ? z < zd : z <= zd) return;
            }
        }
        if (grava_z) {
            if (zbits == 24) std::memcpy(m + (zonde >> 1), &z, 3);
            else std::memcpy(m + (zonde >> 1), &z, zbits / 8);
        }
        if (!grava_cor) return;
        const uint32_t dc = bits == 16 ? abrir16_gs(d) : bits == 24 ? (d & 0xFFFFFF) | 0x80000000u : d;
        if (mistura && !(e.pabe && c[3] < 128)) {
            const uint32_t A = e.alpha_lo & 3, B = e.alpha_lo >> 2 & 3, C = e.alpha_lo >> 4 & 3, D = e.alpha_lo >> 6 & 3;
            const int f = C == 0 ? c[3] : C == 1 ? (int)(dc >> 24) : (int)e.fix;
            for (int k = 0; k < 3; k++) {
                const int v[4] = {c[k], (int)(dc >> 8 * k & 255), 0, 0};
                c[k] = ((v[A] - v[B]) * f >> 7) + v[D];
            }
        }
        if (e.dthe && bits == 16) {
            const int s = 4 * (x & 3) + 16 * (y & 1), k = (int)((y & 2 ? e.dimx_hi : e.dimx_lo) >> s & 7);
            for (int q = 0; q < 3; q++) c[q] += k >= 4 ? k - 8 : k;
        }
        uint32_t s = 0;
        for (int k = 0; k < 3; k++) s |= (uint32_t)(e.colclamp ? std::clamp(c[k], 0, 255) : c[k] & 255) << 8 * k;
        s |= (uint32_t)(c[3] | (e.fba ? 128 : 0)) << 24;
        uint32_t masc = e.fbmsk | (so_rgb || bits == 24 ? 0xFF000000u : 0);
        if (bits == 16) {
            const auto fecha = [](uint32_t v) { return (v >> 3 & 31) | (v >> 6 & 0x3E0) | (v >> 9 & 0x7C00) | (v >> 16 & 0x8000); };
            masc = fecha(masc), s = fecha(s);
        }
        s = (s & ~masc) | (d & masc);
        std::memcpy(m + (onde >> 1), &s, bits == 16 ? 2 : 4);
    }
    uint64_t tudo() const {
        uint64_t n = 0;
        for (int y = p.y0; y <= p.y1; y++) {
            if (p.tipo != 3) {
                for (int x = p.x0; x <= p.x1; x++) pixel(x, y);
                n += (uint64_t)(p.x1 - p.x0 + 1);
                continue;
            }
            int w[3];
            for (int k = 0; k < 3; k++) w[k] = p.a[k] * p.x0 + p.b[k] * y + p.c[k];
            for (int x = p.x0; x <= p.x1; x++) {
                if ((w[0] | w[1] | w[2]) >= 0) pixel(x, y), n++;
                for (int k = 0; k < 3; k++) w[k] += p.a[k];
            }
        }
        return n;
    }
};

// ---------------------------------------------------------------- caminho rápido
// As mesmas contas do Pintor, um trecho de linha de cada vez (D-373): cada passo é um laço simples que o compilador põe em
// SIMD, e o endereço de um pixel é a soma de um pedaço que só depende de x e um que só depende de y. Vale para retângulos e
// triângulos que não leem a própria memória que escrevem; o resto fica com o Pintor. O teste ps2-gs confere um contra o outro.
constexpr int kTrecho = 64;
struct Faixa { uint32_t ini, n; };
Faixa paginas(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x1, uint32_t y0, uint32_t y1) {   // em blocos de 256 bytes
    const bool t84 = psm == PSMT8 || psm == PSMT4;
    const uint32_t alt = psm == PSMT4 ? 7 : psm == PSMT8 || bits_gs(psm) == 16 ? 6 : 5, por = t84 ? bw >> 1 : bw;
    const uint32_t a = (y0 >> alt) * por, b = (y1 >> alt) * por + (x1 >> (t84 ? 7 : 6)) + 1;
    return {(bp + (a << 5)) & 0x3FFF, (b - a) << 5};
}
bool cruza(const Faixa& a, const Faixa& b) { return ((b.ini - a.ini) & 0x3FFF) < a.n || ((a.ini - b.ini) & 0x3FFF) < b.n; }

struct Rapido {
    Pintor k;
    const EstadoGs& e = k.e;
    const PrimGs& p = k.p;
    uint8_t* const m = k.m;
    bool nivel_fixo = false, linear = false;
    uint32_t nivel = 0;
    // Num retângulo, u só depende de x e v só de y: as colunas se calculam uma vez, e cada linha da textura (já misturada na
    // horizontal) serve para todas as linhas da tela que caem nela.
    struct LinhaTex { int32_t v = -1; uint32_t rb[2048], ga[2048]; };
    struct Rasc { int32_t u0[2048], u1[2048], fu[2048]; LinhaTex l[2]; };
    static Rasc& rasc() { static thread_local Rasc r; return r; }

    // Dá para usar? Só quando nada do que a primitiva escreve é lido por outro pixel dela.
    bool cabe() {
        if (p.tipo != 3 && p.tipo != 6) return false;
        if (p.x1 > 2047 || p.y1 > 2047 || p.x0 < 0 || p.y0 < 0) return false;
        switch (e.fpsm) { case PSMCT32: case PSMCT24: case PSMCT16: case PSMCT16S: case PSMZ32: case PSMZ24: case PSMZ16: case PSMZ16S: break; default: return false; }
        const Faixa cor = paginas(e.fpsm, e.fbp, e.fbw, (uint32_t)p.x1, (uint32_t)p.y0, (uint32_t)p.y1), z = paginas(e.zpsm, e.zbp, e.fbw, (uint32_t)p.x1, (uint32_t)p.y0, (uint32_t)p.y1);
        if (cor.n > 0x4000 || z.n > 0x4000) return false;
        const bool usa_z = !e.zmsk || ((e.test_lo >> 16 & 1) && (e.test_lo >> 17 & 3) >= 2);
        if (usa_z && cruza(cor, z)) return false;
        if (!k.tex) return true;
        nivel_fixo = true, linear = k.mmag, nivel = 0;
        if (k.mxl || (k.mmin & 1) != k.mmag || k.mmin == 4) {
            int32_t lod = k.K;
            if (!k.lcm) {
                uint32_t b = 0x3F800000;
                if (p.tipo == 6 && !k.fst) b = (uint32_t)p.sobra[0];
                else if (!k.fst) nivel_fixo = false;
                lod = -(((int32_t)(b >> 19 & 0xFFF) - (127 << 4)) * (1 << k.L)) + k.K;
            }
            if (nivel_fixo && lod > 0) {
                linear = k.mmin == 1 || k.mmin >= 4;
                if (k.mmin >= 2) nivel = std::min({(uint32_t)(lod + 8) >> 4, k.mxl, 6u});
            }
        }
        // A textura: o pedaço que os cantos alcançam, quando dá para saber; senão ela toda.
        const auto livre = [&](const Faixa& t) { return t.n <= 0x4000 && !cruza(cor, t) && (e.zmsk || !cruza(z, t)); };
        const auto alcance = [&](const float (&s)[3], uint32_t modo, uint32_t t, uint32_t mn, uint32_t mx, uint32_t& a, uint32_t& b) {
            a = 0, b = modo == 2 ? std::max(mn, mx) : modo == 3 ? (mn | mx) : t - 1;
            if (!nivel_fixo || nivel || (!k.fst && p.tipo != 6)) return;
            const float w = (float)(p.x1 - p.x0), h = (float)(p.y1 - p.y0), c[4] = {s[0], s[0] + s[1] * w, s[0] + s[2] * h, s[0] + s[1] * w + s[2] * h};
            const float lo = std::min({c[0], c[1], c[2], c[3]}) - 2, hi = std::max({c[0], c[1], c[2], c[3]}) + 2;
            if (!(lo > -60000.f && hi < 60000.f)) return;
            const int l = (int)lo - 1, u = (int)hi + 1;
            if (modo == 0 && (l < 0 || u >= (int)t)) return;
            if (modo == 3) return;
            a = (uint32_t)std::clamp(l, modo == 2 ? (int)std::min(mn, mx) : 0, (int)b), b = (uint32_t)std::clamp(u, (int)a, (int)b);
        };
        uint32_t u0, u1, v0, v1;
        alcance(p.s, k.wms, 1u << k.tw, k.minu, k.maxu, u0, u1), alcance(p.t, k.wmt, 1u << k.th, k.minv, k.maxv, v0, v1);
        if ((!nivel_fixo || nivel == 0) && !livre(paginas(k.psm, e.tex0_lo & 0x3FFF, e.tex0_lo >> 14 & 63, u1, v0, v1))) return false;
        if (!nivel_fixo || nivel) {
            const uint32_t um = std::max({(1u << k.tw) - 1, k.maxu, k.minu}), vm = std::max({(1u << k.th) - 1, k.maxv, k.minv});
            for (uint32_t n = 1; n <= std::min(k.mxl, 6u); n++) {
                const uint32_t q = (n - 1) % 3, w = (n - 1) / 3 * 2, m0 = e.mip[w], m1 = e.mip[w + 1];
                const uint32_t bp = q == 0 ? m0 & 0x3FFF : q == 1 ? (m0 >> 20 | m1 << 12) & 0x3FFF : m1 >> 8 & 0x3FFF, bw = q == 0 ? m0 >> 14 & 63 : q == 1 ? m1 >> 2 & 63 : m1 >> 22 & 63;
                if (!livre(paginas(k.psm, bp, bw, um >> n, 0, vm >> n))) return false;
            }
        }
        return true;
    }

    static void rampa(const float (&s)[3], float fy, float fx0, int n, float* o) {
        const float base = s[0] + s[2] * fy;
        for (int i = 0; i < n; i++) o[i] = base + s[1] * (fx0 + (float)i);
    }
    static void canais(const float (&s)[3], float fy, float fx0, int n, int32_t* o) {
        if (s[1] == 0.f) {
            const int32_t v = Pintor::canal(s, 0.f, fy);
            for (int i = 0; i < n; i++) o[i] = v;
            return;
        }
        const float base = s[0] + s[2] * fy;
        for (int i = 0; i < n; i++) o[i] = (int32_t)std::min(std::max(base + s[1] * (fx0 + (float)i), 0.f), 255.f);
    }
    // Um texel já em 32 bits, pelo formato da textura.
    template <int B>
    uint32_t cor_texel(uint32_t a) const {
        uint32_t v;
        std::memcpy(&v, m + (a >> 1 & ~3u), 4);
        if constexpr (B == 32) return v;
        v >>= 4 * (a & 7);
        const uint32_t ta0 = e.texa_lo & 255, aem = e.texa_lo >> 15 & 1;
        if constexpr (B == 24) return v &= 0xFFFFFF, v | (aem && !v ? 0 : ta0) << 24;
        if constexpr (B == 16) return v &= 0xFFFF, (abrir16_gs(v) & 0xFFFFFF) | (v >> 15 ? e.texa_hi : aem && !v ? 0 : ta0) << 24;
        if constexpr (B == 8) return k.pal[v & 255];
        return k.pal[v & 15];
    }
    static void bordas(uint32_t modo, int32_t* x, int n, uint32_t t, uint32_t mn, uint32_t mx) {
        const int a = (int)mn, b = (int)mx, u = (int)t - 1;
        switch (modo) {
            case 0: for (int i = 0; i < n; i++) x[i] &= u; break;
            case 1: for (int i = 0; i < n; i++) x[i] = std::min(std::max(x[i], 0), u); break;
            case 2: for (int i = 0; i < n; i++) x[i] = std::min(std::max(x[i], a), b); break;
            default: for (int i = 0; i < n; i++) x[i] = (x[i] & a) | b;
        }
    }
    void base_nivel(uint32_t& bp, uint32_t& bw) const {
        bp = e.tex0_lo & 0x3FFF, bw = e.tex0_lo >> 14 & 63;
        if (!nivel) return;
        const uint32_t c = (nivel - 1) % 3, w = (nivel - 1) / 3 * 2, m0 = e.mip[w], m1 = e.mip[w + 1];
        bp = c == 0 ? m0 & 0x3FFF : c == 1 ? (m0 >> 20 | m1 << 12) & 0x3FFF : m1 >> 8 & 0x3FFF;
        bw = c == 0 ? m0 >> 14 & 63 : c == 1 ? m1 >> 2 & 63 : m1 >> 22 & 63;
    }
    void colunas() const {
        Rasc& r = rasc();
        r.l[0].v = r.l[1].v = -1;
        const int n = p.x1 - p.x0 + 1;
        const uint32_t l = std::max(1u, (1u << k.tw) >> nivel);
        const float esc = nivel ? 1.f / (float)(1u << nivel) : 1.f;
        for (int i = 0; i < n; i++) {
            float u = (p.s[0] + p.s[2] * 0.f) + p.s[1] * (float)i;
            if (nivel) u = u * esc;
            u = na_faixa(u);
            const int32_t x = linear ? (int32_t)std::floor(u * 16.f) - 8 : (int32_t)std::floor(u);
            r.fu[i] = x & 15, r.u0[i] = linear ? x >> 4 : x, r.u1[i] = (x >> 4) + 1;
        }
        bordas(k.wms, r.u0, n, l, k.minu >> nivel, k.maxu >> nivel);
        if (linear) bordas(k.wms, r.u1, n, l, k.minu >> nivel, k.maxu >> nivel);
    }
    template <int B>
    const LinhaTex& linha_tex(int32_t v, int guardar) const {
        Rasc& r = rasc();
        if (r.l[0].v == v) return r.l[0];
        if (r.l[1].v == v) return r.l[1];
        LinhaTex& o = r.l[r.l[0].v == guardar ? 1 : 0];
        o.v = v;
        uint32_t bp, bw;
        base_nivel(bp, bw);
        LinhaGs li;
        li.por(k.psm, bp, bw, (uint32_t)v);
        const int n = p.x1 - p.x0 + 1;
        constexpr uint32_t M = 0xFF00FF;
        if (!linear) for (int i = 0; i < n; i++) o.rb[i] = cor_texel<B>(li.em((uint32_t)r.u0[i]));
        else for (int i = 0; i < n; i++) {
            const uint32_t a = cor_texel<B>(li.em((uint32_t)r.u0[i])), b = cor_texel<B>(li.em((uint32_t)r.u1[i])), f = (uint32_t)r.fu[i];
            o.rb[i] = (a & M) * (16 - f) + (b & M) * f, o.ga[i] = (a >> 8 & M) * (16 - f) + (b >> 8 & M) * f;
        }
        return o;
    }
    template <int B>
    void amostras_ret(int de, float fy, int n, uint32_t* o) const {
        float v = p.t[0] + p.t[2] * fy;
        v = v + p.t[1] * 0.f;
        if (nivel) v = v * (1.f / (float)(1u << nivel));
        v = na_faixa(v);
        const uint32_t a = std::max(1u, (1u << k.th) >> nivel), vn = k.minv >> nivel, vx = k.maxv >> nivel;
        if (!linear) {
            const int32_t y = Pintor::borda(k.wmt, (int)std::floor(v), a, vn, vx);
            std::memcpy(o, linha_tex<B>(y, -1).rb + de, 4 * (size_t)n);
            return;
        }
        const int32_t y = (int32_t)std::floor(v * 16.f) - 8, y0 = Pintor::borda(k.wmt, y >> 4, a, vn, vx), y1 = Pintor::borda(k.wmt, (y >> 4) + 1, a, vn, vx);
        const uint32_t f = (uint32_t)y & 15, g = 16 - f;
        const LinhaTex& c = linha_tex<B>(y0, y1);
        const LinhaTex& d = linha_tex<B>(y1, y0);
        const uint32_t *r0 = c.rb + de, *g0 = c.ga + de, *r1 = d.rb + de, *g1 = d.ga + de;
        for (int i = 0; i < n; i++) o[i] = ((r0[i] * g + r1[i] * f) >> 8 & 0xFF00FF) | ((g0[i] * g + g1[i] * f) & 0xFF00FF00);
    }
    template <int B>
    void amostras(float fx0, float fy, int n, uint32_t* o) const {
        alignas(16) float u[kTrecho], v[kTrecho], q[kTrecho];
        rampa(p.s, fy, fx0, n, u), rampa(p.t, fy, fx0, n, v);
        if (!k.fst && p.tipo != 6) {
            rampa(p.q, fy, fx0, n, q);
            for (int i = 0; i < n; i++) u[i] = u[i] / q[i], v[i] = v[i] / q[i];
        }
        uint32_t bp, bw;
        base_nivel(bp, bw);
        if (nivel) {
            const float esc = 1.f / (float)(1u << nivel);
            for (int i = 0; i < n; i++) u[i] = u[i] * esc, v[i] = v[i] * esc;
        }
        for (int i = 0; i < n; i++) u[i] = na_faixa(u[i]), v[i] = na_faixa(v[i]);
        const uint32_t l = std::max(1u, (1u << k.tw) >> nivel), a = std::max(1u, (1u << k.th) >> nivel);
        const uint32_t un = k.minu >> nivel, ux = k.maxu >> nivel, vn = k.minv >> nivel, vx = k.maxv >> nivel;
        alignas(16) int32_t iu[kTrecho], iv[kTrecho];
        LinhaGs li, lj;
        int32_t yi = -1, yj = -1;
        const auto linha = [&](LinhaGs& x, int32_t& ja, int32_t y) { if (y != ja) x.por(k.psm, bp, bw, (uint32_t)y), ja = y; };
        if (!linear) {
            for (int i = 0; i < n; i++) iu[i] = (int32_t)std::floor(u[i]), iv[i] = (int32_t)std::floor(v[i]);
            bordas(k.wms, iu, n, l, un, ux), bordas(k.wmt, iv, n, a, vn, vx);
            for (int i = 0; i < n; i++) linha(li, yi, iv[i]), o[i] = cor_texel<B>(li.em((uint32_t)iu[i]));
            return;
        }
        alignas(16) int32_t iu1[kTrecho], iv1[kTrecho], fu[kTrecho], fv[kTrecho];
        for (int i = 0; i < n; i++) {
            const int32_t x = (int32_t)std::floor(u[i] * 16.f) - 8, y = (int32_t)std::floor(v[i] * 16.f) - 8;
            fu[i] = x & 15, fv[i] = y & 15, iu[i] = x >> 4, iv[i] = y >> 4, iu1[i] = iu[i] + 1, iv1[i] = iv[i] + 1;
        }
        bordas(k.wms, iu, n, l, un, ux), bordas(k.wms, iu1, n, l, un, ux), bordas(k.wmt, iv, n, a, vn, vx), bordas(k.wmt, iv1, n, a, vn, vx);
        for (int i = 0; i < n; i++) {
            linha(li, yi, iv[i]), linha(lj, yj, iv1[i]);
            const uint32_t t00 = cor_texel<B>(li.em((uint32_t)iu[i])), t10 = cor_texel<B>(li.em((uint32_t)iu1[i])), t01 = cor_texel<B>(lj.em((uint32_t)iu[i])), t11 = cor_texel<B>(lj.em((uint32_t)iu1[i]));
            const uint32_t w11 = (uint32_t)(fu[i] * fv[i]), w10 = (uint32_t)(fu[i] * 16) - w11, w01 = (uint32_t)(fv[i] * 16) - w11, w00 = 256 - w11 - w10 - w01;
            constexpr uint32_t M = 0xFF00FF;
            const uint32_t rb = (t00 & M) * w00 + (t10 & M) * w10 + (t01 & M) * w01 + (t11 & M) * w11;
            const uint32_t ga = (t00 >> 8 & M) * w00 + (t10 >> 8 & M) * w10 + (t01 >> 8 & M) * w01 + (t11 >> 8 & M) * w11;
            o[i] = (rb >> 8 & M) | (ga & ~M);
        }
    }

    template <int B>
    void amostrar(int de, float fx0, float fy, int n, uint32_t* o) const {
        if (p.tipo == 6) amostras_ret<B>(de, fy, n, o);
        else amostras<B>(fx0, fy, n, o);
    }

    void trecho(int x0, int y, int n, const LinhaGs& lc, const LinhaGs& lz) const {
        const float fx0 = (float)(x0 - p.x0), fy = (float)(y - p.y0);
        alignas(16) int32_t c[4][kTrecho], vai[kTrecho], vz[kTrecho], sorgb[kTrecho];
        alignas(16) uint32_t z[kTrecho], t[kTrecho], d[kTrecho], dc[kTrecho], s[kTrecho];
        // profundidade
        if (p.tipo == 3) {
            const float base = p.dz[0] + p.dz[2] * fy;
            for (int i = 0; i < n; i++) {
                const float f = base + p.dz[1] * (fx0 + (float)i), alto = std::floor(f * (1.f / 256));
                const uint32_t q = p.z + ((uint32_t)(int32_t)alto << 8) + (uint32_t)(int32_t)std::floor(f - alto * 256.f);
                z[i] = f < 0 ? (q > p.z ? 0u : q) : (q < p.z ? ~0u : q);
            }
        } else {
            for (int i = 0; i < n; i++) z[i] = p.z;
        }
        if (k.zbits != 32) for (int i = 0; i < n; i++) z[i] = std::min(z[i], (1u << k.zbits) - 1);
        canais(p.r, fy, fx0, n, c[0]), canais(p.g, fy, fx0, n, c[1]), canais(p.bl, fy, fx0, n, c[2]), canais(p.al, fy, fx0, n, c[3]);
        if (k.tex) {
            if (!nivel_fixo) for (int i = 0; i < n; i++) t[i] = k.amostra(fx0 + (float)i, fy);
            else switch (bits_gs(k.psm)) {
                case 32: amostrar<32>(x0 - p.x0, fx0, fy, n, t); break;
                case 24: amostrar<24>(x0 - p.x0, fx0, fy, n, t); break;
                case 16: amostrar<16>(x0 - p.x0, fx0, fy, n, t); break;
                case 8: amostrar<8>(x0 - p.x0, fx0, fy, n, t); break;
                default: amostrar<4>(x0 - p.x0, fx0, fy, n, t);
            }
            for (int q = 0; q < 3; q++) {
                int32_t* o = c[q];
                const int b = 8 * q;
                if (k.tfx == 1) for (int i = 0; i < n; i++) o[i] = (int32_t)(t[i] >> b & 255);
                else if (k.tfx == 0) for (int i = 0; i < n; i++) o[i] = std::min((int32_t)(t[i] >> b & 255) * o[i] >> 7, 255);
                else for (int i = 0; i < n; i++) o[i] = std::min(((int32_t)(t[i] >> b & 255) * o[i] >> 7) + c[3][i], 255);
            }
            if (k.tcc) {
                if (k.tfx == 0) for (int i = 0; i < n; i++) c[3][i] = std::min((int32_t)(t[i] >> 24) * c[3][i] >> 7, 255);
                else if (k.tfx == 2) for (int i = 0; i < n; i++) c[3][i] = std::min((int32_t)(t[i] >> 24) + c[3][i], 255);
                else for (int i = 0; i < n; i++) c[3][i] = (int32_t)(t[i] >> 24);
            }
        }
        if (k.neblina) {
            canais(p.fog, fy, fx0, n, vai);
            for (int q = 0; q < 3; q++) {
                const int fc = (int)(e.fogcol >> 8 * q & 255);
                for (int i = 0; i < n; i++) c[q][i] = (c[q][i] * vai[i] + fc * (255 - vai[i])) >> 8;
            }
        }
        // testes: máscaras de 0 ou −1
        for (int i = 0; i < n; i++) vai[i] = -1;
        const int32_t z0 = e.zmsk ? 0 : -1;
        for (int i = 0; i < n; i++) vz[i] = z0;
        bool rgb = false;
        if (e.test_lo & 1) {
            const int32_t ref = (int32_t)(e.test_lo >> 4 & 255), *a = c[3];
            alignas(16) int32_t ok[kTrecho];
            switch (e.test_lo >> 1 & 7) {
                case 0: for (int i = 0; i < n; i++) ok[i] = 0; break;
                case 1: for (int i = 0; i < n; i++) ok[i] = -1; break;
                case 2: for (int i = 0; i < n; i++) ok[i] = -(int32_t)(a[i] < ref); break;
                case 3: for (int i = 0; i < n; i++) ok[i] = -(int32_t)(a[i] <= ref); break;
                case 4: for (int i = 0; i < n; i++) ok[i] = -(int32_t)(a[i] == ref); break;
                case 5: for (int i = 0; i < n; i++) ok[i] = -(int32_t)(a[i] >= ref); break;
                case 6: for (int i = 0; i < n; i++) ok[i] = -(int32_t)(a[i] > ref); break;
                default: for (int i = 0; i < n; i++) ok[i] = -(int32_t)(a[i] != ref);
            }
            switch (e.test_lo >> 12 & 3) {
                case 0: for (int i = 0; i < n; i++) vai[i] = ok[i], vz[i] &= ok[i]; break;
                case 1: for (int i = 0; i < n; i++) vz[i] &= ok[i]; break;
                case 2: for (int i = 0; i < n; i++) vai[i] = ok[i]; break;
                default:
                    rgb = k.bits == 32;
                    for (int i = 0; i < n; i++) vz[i] &= ok[i], sorgb[i] = ok[i];
            }
        }
        uint32_t masc = e.fbmsk | (k.bits == 24 ? 0xFF000000u : 0);
        const auto fecha = [](uint32_t v) { return (v >> 3 & 31) | (v >> 6 & 0x3E0) | (v >> 9 & 0x7C00) | (v >> 16 & 0x8000); };
        const bool date = (e.test_lo >> 14 & 1) && k.bits != 24;
        const bool le_cor = date || k.mistura || (k.bits == 16 ? fecha(masc) : masc) || rgb;
        const uint32_t* xc = lc.x_ + x0;
        const uint32_t* xz = lz.x_ + x0;
        constexpr uint32_t W = 2 * kVram - 1;
        if (le_cor) {
            if (k.bits == 16) for (int i = 0; i < n; i++) { uint16_t h; std::memcpy(&h, m + (((lc.base + xc[i]) & W) >> 1), 2), d[i] = h; }
            else for (int i = 0; i < n; i++) std::memcpy(&d[i], m + (((lc.base + xc[i]) & W) >> 1), 4);
        }
        if (date) {
            const int b = k.bits == 32 ? 31 : 15;
            const int32_t quer = -(int32_t)(e.test_lo >> 15 & 1);
            for (int i = 0; i < n; i++) { const int32_t passa = ~(-(int32_t)(d[i] >> b & 1) ^ quer); vai[i] &= passa, vz[i] &= passa; }
        }
        if (e.test_lo >> 16 & 1) {
            const uint32_t zt = e.test_lo >> 17 & 3;
            if (zt == 0) return;
            if (zt >= 2) {
                alignas(16) uint32_t zd[kTrecho];
                if (k.zbits == 16) for (int i = 0; i < n; i++) { uint16_t h; std::memcpy(&h, m + (((lz.base + xz[i]) & W) >> 1), 2), zd[i] = h; }
                else {
                    const uint32_t mz = k.zbits == 24 ? 0xFFFFFFu : ~0u;
                    for (int i = 0; i < n; i++) std::memcpy(&zd[i], m + (((lz.base + xz[i]) & W) >> 1), 4), zd[i] &= mz;
                }
                if (zt == 2) for (int i = 0; i < n; i++) { const int32_t passa = -(int32_t)(z[i] >= zd[i]); vai[i] &= passa, vz[i] &= passa; }
                else for (int i = 0; i < n; i++) { const int32_t passa = -(int32_t)(z[i] > zd[i]); vai[i] &= passa, vz[i] &= passa; }
            }
        }
        if (!e.zmsk) {
            if (k.zbits == 16) { for (int i = 0; i < n; i++) if (vz[i]) std::memcpy(m + (((lz.base + xz[i]) & W) >> 1), &z[i], 2); }
            else if (k.zbits == 24) { for (int i = 0; i < n; i++) if (vz[i]) std::memcpy(m + (((lz.base + xz[i]) & W) >> 1), &z[i], 3); }
            else for (int i = 0; i < n; i++) if (vz[i]) std::memcpy(m + (((lz.base + xz[i]) & W) >> 1), &z[i], 4);
        }
        int32_t algum = 0;
        for (int i = 0; i < n; i++) algum |= vai[i];
        if (!algum) return;
        if (k.mistura) {
            if (k.bits == 16) for (int i = 0; i < n; i++) dc[i] = abrir16_gs(d[i]);
            else if (k.bits == 24) for (int i = 0; i < n; i++) dc[i] = (d[i] & 0xFFFFFF) | 0x80000000u;
            else for (int i = 0; i < n; i++) dc[i] = d[i];
            const uint32_t A = e.alpha_lo & 3, B = e.alpha_lo >> 2 & 3, C = e.alpha_lo >> 4 & 3, D = e.alpha_lo >> 6 & 3;
            static constexpr int32_t zero[kTrecho] = {};
            alignas(16) int32_t f[kTrecho], cd[kTrecho], r[kTrecho];
            if (C == 0) for (int i = 0; i < n; i++) f[i] = c[3][i];
            else if (C == 1) for (int i = 0; i < n; i++) f[i] = (int32_t)(dc[i] >> 24);
            else for (int i = 0; i < n; i++) f[i] = (int32_t)e.fix;
            for (int q = 0; q < 3; q++) {
                for (int i = 0; i < n; i++) cd[i] = (int32_t)(dc[i] >> 8 * q & 255);
                const int32_t* const v[4] = {c[q], cd, zero, zero};
                const int32_t *va = v[A], *vb = v[B], *vd = v[D];
                for (int i = 0; i < n; i++) r[i] = ((va[i] - vb[i]) * f[i] >> 7) + vd[i];
                if (e.pabe) for (int i = 0; i < n; i++) c[q][i] = c[3][i] < 128 ? c[q][i] : r[i];
                else for (int i = 0; i < n; i++) c[q][i] = r[i];
            }
        }
        if (e.dthe && k.bits == 16)
            for (int i = 0; i < n; i++) {
                const int x = x0 + i, b = 4 * (x & 3) + 16 * (y & 1), g = (int)((y & 2 ? e.dimx_hi : e.dimx_lo) >> b & 7);
                for (int q = 0; q < 3; q++) c[q][i] += g >= 4 ? g - 8 : g;
            }
        if (e.colclamp) { for (int q = 0; q < 3; q++) for (int i = 0; i < n; i++) c[q][i] = std::min(std::max(c[q][i], 0), 255); }
        else for (int q = 0; q < 3; q++) for (int i = 0; i < n; i++) c[q][i] &= 255;
        const uint32_t fba = e.fba ? 0x80000000u : 0;
        for (int i = 0; i < n; i++) s[i] = (uint32_t)c[0][i] | (uint32_t)c[1][i] << 8 | (uint32_t)c[2][i] << 16 | (uint32_t)c[3][i] << 24 | fba;
        if (k.bits == 16) {
            masc = fecha(masc);
            for (int i = 0; i < n; i++) s[i] = fecha(s[i]);
        }
        if (masc) for (int i = 0; i < n; i++) s[i] = (s[i] & ~masc) | (d[i] & masc);
        if (rgb) for (int i = 0; i < n; i++) { const uint32_t a = ~(uint32_t)sorgb[i] & 0xFF000000u; s[i] = (s[i] & ~a) | (d[i] & a); }
        if (k.bits == 16) { for (int i = 0; i < n; i++) if (vai[i]) std::memcpy(m + (((lc.base + xc[i]) & W) >> 1), &s[i], 2); }
        else for (int i = 0; i < n; i++) if (vai[i]) std::memcpy(m + (((lc.base + xc[i]) & W) >> 1), &s[i], 4);
    }
    uint64_t tudo() const {
        uint64_t n = 0;
        if (k.tex && p.tipo == 6) colunas();
        for (int y = p.y0; y <= p.y1; y++) {
            int xa = p.x0, xb = p.x1;
            if (p.tipo == 3) {   // o triângulo é convexo: em cada linha, um trecho só
                for (int j = 0; j < 3 && xa <= xb; j++) {
                    const int64_t w = (int64_t)(int32_t)((uint32_t)p.a[j] * (uint32_t)p.x0 + (uint32_t)p.b[j] * (uint32_t)y + (uint32_t)p.c[j]), a = p.a[j];
                    if (a == 0) { if (w < 0) xb = xa - 1; }
                    else if (a > 0) { if (w < 0) xa = (int)std::max<int64_t>(xa, std::min<int64_t>(p.x0 + (-w + a - 1) / a, (int64_t)p.x1 + 1)); }
                    else xb = w < 0 ? xa - 1 : (int)std::min<int64_t>(xb, p.x0 + w / -a);
                }
                if (xa > xb) continue;
            }
            LinhaGs lc, lz;
            lc.por(e.fpsm, e.fbp, e.fbw, (uint32_t)y), lz.por(e.zpsm, e.zbp, e.fbw, (uint32_t)y);
            for (int x = xa; x <= xb; x += kTrecho) trecho(x, y, std::min(kTrecho, xb - x + 1), lc, lz);
            n += (uint64_t)(xb - xa + 1);
        }
        return n;
    }
};

class Software final : public Desenhista {
public:
    explicit Software(bool rapido) : rapido_(rapido) {}
    const char* nome() const override { return "processador"; }
    void primitiva(const EstadoGs& e, const VerticeGs* v, int tipo) override {
        PrimGs p;
        if (!preparar_gs(e, v, tipo, p)) return;
        if (Rapido r{Pintor{e, p, m_.data(), pal_}}; rapido_ && r.cabe()) pixels += r.tudo(), envios++;   // aqui, `envios` conta as do caminho rápido
        else pixels += r.k.tudo();
    }
    uint32_t paleta(const uint32_t* c) override { std::memcpy(pal_, c, sizeof pal_); return 0; }
    uint8_t* para_cpu(bool, uint32_t, uint32_t) override { return m_.data(); }

private:
    std::vector<uint8_t> m_ = std::vector<uint8_t>(kVram + 16);
    uint32_t pal_[256] = {};
    const bool rapido_;
};
}  // namespace
std::unique_ptr<Desenhista> desenhista_software(bool rapido) { return std::make_unique<Software>(rapido); }
}  // namespace rhemu::ps2
