// RH-Emu — o VDP1 do Saturn pelo processador: a referência da placa e o que roda sem ela. Ver vdp1.hpp.
#include <algorithm>
#include <cstdlib>

#include "vdp1.hpp"

namespace rhemu::sat {
namespace {
struct Conta {   // soma 1 a cada vez que o erro passa
    int v = 0, soma = 0, erro = 0, mais = 0, menos = 0;
    void abrir(int n, int a, int b) {
        const int d = b - a, q = std::abs(d), neg = d < 0;
        v = a, soma = neg ? -1 : 1;
        if (n <= q) mais = (q + 1) * 2, menos = n * 2, erro = q + 1 - (n * 2 + neg);
        else mais = q * 2, menos = (n - 1) * 2, erro = neg - n;
    }
    void acertar() { while (erro >= 0 && menos) v += soma, erro -= menos; }
    void andar() { erro += mais; }
};

class Software final : public DesenhistaVdp1 {
public:
    const char* nome() const override { return "processador"; }
    void esperar() override {}
    void desenhar(const Lista1& l, const uint8_t* vram, uint8_t* fb) override {
        v_ = vram, fb_ = fb, tv_ = l.tv, entre_ = l.entre;
        for (const Reta& r : l.reta) reta(r, l.cmd[(size_t)r.cmd]);
    }

private:
    const uint8_t* v_ = nullptr;
    uint8_t* fb_ = nullptr;
    int tv_ = 0, entre_ = 0;
    int v16(int a) const { a = (a & 0x3FFFF) << 1; return v_[a] << 8 | v_[a + 1]; }

    // Um ponto da textura; -1 = transparente.
    int texel(const Comando& c, int base, int x) const {
        const int cm = c.modo >> 3 & 7;
        const bool ecd = c.modo & 0x80, spd = c.modo & 0x40;
        int p, cor;
        if (cm < 2) {
            p = v16(base + (x >> 2)) >> ((~x & 3) * 4) & 15;
            if (!ecd && p == 15) return -1;
            cor = cm ? v16(c.clut | p) : c.cor | p;
        } else if (cm < 5) {
            p = v16(base + (x >> 1)) >> ((~x & 1) * 8) & 255;
            if (!ecd && p == 255) return -1;
            cor = c.cor | (p & (cm == 2 ? 63 : cm == 3 ? 127 : 255));
        } else {
            cor = p = cm == 5 ? v16(base + x) : v16(0);
            if (!ecd && (p & 0xC000) == 0x4000) return -1;
            if (!spd && p < 0x4000) return -1;
            return cor;
        }
        return !spd && !p ? -1 : cor;
    }

    void ponto(const Comando& c, int x, int y, int cor, const Conta* g) {
        const int sx = c.sis & 0xFFFF, sy = c.sis >> 16;
        if (x < 0 || y < 0 || x > sx || y > sy) return;
        if (c.modo & 0x400) {
            const bool dentro = x >= (c.u0 & 0xFFFF) && y >= c.u0 >> 16 && x <= (c.u1 & 0xFFFF) && y <= c.u1 >> 16;
            if (dentro == (bool)(c.modo & 0x200)) return;
        }
        if ((c.modo & 0x100) && ((x ^ y) & 1)) return;
        if (entre_) {
            if ((y & 1) != entre_ >> 1) return;
            y >>= 1;
        }
        if (tv_) {
            uint8_t& p = tv_ == 2 ? fb_[(y & 255) << 10 | (y & 256) << 1 | (x & 511)] : fb_[(y & 255) << 10 | (x & 1023)];
            if (c.modo & 0x8000) p |= x & 1 ? 0 : 0x80;
            else p = (uint8_t)cor;
            return;
        }
        uint8_t* const p = &fb_[(y & 255) << 10 | (x & 511) << 1];
        const int tem = p[0] << 8 | p[1];
        if (c.modo & 0x8000) cor = tem | 0x8000;
        else {
            const bool meia_f = c.modo & 2, meia_b = c.modo & 1;
            if (g) {
                int s = cor & 0x8000;
                for (int k = 0; k < 3; k++) s |= std::clamp((cor >> (k * 5) & 31) + g[k].v - 16, 0, 31) << (k * 5);
                cor = s;
            }
            if (meia_b) {
                if (tem & 0x8000) cor = meia_f ? ((cor + tem) - ((cor ^ tem) & 0x8421)) >> 1 : g ? 0 : (tem & 0x7BDE) >> 1 | 0x8000;
                else if (!meia_f) cor = g ? 0 : tem;
            } else if (meia_f) cor = (cor & 0x7BDE) >> 1 | (cor & 0x8000);
        }
        p[0] = (uint8_t)(cor >> 8), p[1] = (uint8_t)cor;
    }

    void reta(const Reta& r, const Comando& c) {
        int x = (int16_t)r.p, y = r.p >> 16;
        const int dx = (int16_t)r.d, dy = r.d >> 16, qx = std::abs(dx), qy = std::abs(dy), n = std::max(qx, qy) + 1;
        const int ix = dx >= 0 ? 1 : -1, iy = dy >= 0 ? 1 : -1;
        const bool vert = qy > qx, tex = c.marcas & 1, aa = c.marcas & 2, gour = (c.modo & 0x8004) == 4, sem = (c.modo & 0xC0) == 0xC0;
        const int menor = 2 * std::min(qx, qy), maior = 2 * (n - 1), limite = !aa && (vert ? dy : dx) < 0 ? -1 : 0;
        int erro = -n - menor;
        Conta t, g[3];
        if (tex) t.abrir(n, (int16_t)r.t, r.t >> 16);
        if (gour) for (int k = 0; k < 3; k++) g[k].abrir(n, r.g >> (k * 5) & 31, r.g >> (16 + k * 5) & 31);
        if (vert) y -= iy;
        else x -= ix;
        // o ponto a mais que tapa o buraco entre dois degraus: do lado de trás ou da frente, conforme a direção
        const bool atras = vert ? (iy < 0 ? ix < 0 : ix >= 0) : (ix < 0 ? iy >= 0 : iy < 0);
        int cor = c.cor;
        for (int k = 0; k < n; k++) {
            if (tex) {
                t.acertar();
                if (r.fim >= 0 && (t.soma > 0 ? t.v >= r.fim : t.v <= r.fim)) return;
                cor = texel(c, r.base, r.mais & 1 ? t.v * 2 | r.mais >> 1 : t.v);
                t.andar();
            } else if (c.marcas & 4) cor = -1;
            if (gour) for (auto& q : g) q.acertar(), q.andar();
            const bool some = cor < 0 && !sem;
            const int ax = x, ay = y;
            if (vert) y += iy;
            else x += ix;
            if ((erro += menor) >= limite) {
                erro -= maior;
                if (vert) x += ix;
                else y += iy;
                if (aa && !some) {
                    if (vert ? atras : !atras) ponto(c, x, ay, cor & 0xFFFF, gour ? g : nullptr);
                    else ponto(c, ax, y, cor & 0xFFFF, gour ? g : nullptr);
                }
            }
            if (!some) ponto(c, x, y, cor & 0xFFFF, gour ? g : nullptr);
        }
    }
};
}  // namespace

std::unique_ptr<DesenhistaVdp1> vdp1_software() { return std::make_unique<Software>(); }
}  // namespace rhemu::sat
