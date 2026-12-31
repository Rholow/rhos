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

}  // namespace
}  // namespace rhemu::ps2

#include "gs_rapido.hpp"   // usa o Pintor

namespace rhemu::ps2 {
namespace {
class Software final : public Desenhista {
public:
    explicit Software(bool rapido) : rapido_(rapido) {}
    const char* nome() const override { return "processador"; }
    void primitiva(const EstadoGs& e, const VerticeGs* v, int tipo) override {
        PrimGs p;
        if (!preparar_gs(e, v, tipo, p)) return;
        const Pintor k{e, p, m_.data(), tx_.cores()};
        if (!rapido_) return void(pixels += k.tudo());
        Rapido r{k, pl_, tx_};
        if (!pl_.pronto || !(pl_.e == e)) pl_.e = e, r.por_estado();
        if (r.cabe()) return void((pixels += r.tudo(), envios++));   // aqui, `envios` conta as do caminho rápido
        // Pelo Pintor: o que ele escreve também muda as texturas abertas.
        tx_.mudou(paginas(e.fpsm, e.fbp, e.fbw, (uint32_t)p.x1, (uint32_t)p.y0, (uint32_t)p.y1));
        if (!e.zmsk) tx_.mudou(paginas(e.zpsm, e.zbp, e.fbw, (uint32_t)p.x1, (uint32_t)p.y0, (uint32_t)p.y1));
        pl_.pronto = false;
        pixels += k.tudo();
    }
    uint32_t paleta(const uint32_t* c) override { tx_.paleta(c), pl_.pronto = false; return 0; }
    uint8_t* para_cpu(bool escreve, uint32_t ini, uint32_t n) override {
        if (escreve && n) {
            for (uint32_t q = ini >> 13, np = std::min(512u, ((ini & 8191) + n + 8191) >> 13); np--; q++) tx_.mudou(q);
            pl_.pronto = false;
        }
        return m_.data();
    }

private:
    std::vector<uint8_t> m_ = std::vector<uint8_t>(kVram + 80);   // o caminho rápido lê até 72 bytes de uma vez
    Texturas tx_{m_.data()};
    Plano pl_;
    const bool rapido_;
};
}  // namespace
std::unique_ptr<Desenhista> desenhista_software(bool rapido) { return std::make_unique<Software>(rapido); }
}  // namespace rhemu::ps2
