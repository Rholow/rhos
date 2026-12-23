// RH-Emu — desenhista 3D por software (S5, D-89). Cada linha de um triângulo passa inteira por cada etapa (interpolar,
// textura, testes, mistura, gravar): os desvios ficam fora dos laços e o compilador vetoriza o que dá.
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "g3d.hpp"

namespace rhemu::g3d {

namespace {

constexpr int kMaxLinha = 1024;

bool compara(int f, uint32_t a, uint32_t b) {
    switch (f) {
        case Nunca: return false;
        case Igual: return a == b;
        case Diferente: return a != b;
        case Menor: return a < b;
        case MenorIgual: return a <= b;
        case Maior: return a > b;
        case MaiorIgual: return a >= b;
        default: return true;
    }
}
template <class F> void com_teste(int f, F&& fn) {
    switch (f) {
        case Nunca: fn([](uint32_t, uint32_t) { return false; }); break;
        case Igual: fn([](uint32_t a, uint32_t b) { return a == b; }); break;
        case Diferente: fn([](uint32_t a, uint32_t b) { return a != b; }); break;
        case Menor: fn([](uint32_t a, uint32_t b) { return a < b; }); break;
        case MenorIgual: fn([](uint32_t a, uint32_t b) { return a <= b; }); break;
        case Maior: fn([](uint32_t a, uint32_t b) { return a > b; }); break;
        case MaiorIgual: fn([](uint32_t a, uint32_t b) { return a >= b; }); break;
        default: break;
    }
}
int borda(int modo, int x, int t) {
    if (modo == Prende) return std::clamp(x, 0, t - 1);
    if (modo == Espelha) return x & t ? t - 1 - (x & (t - 1)) : x & (t - 1);
    return x & (t - 1);
}
uint32_t mult_estencil(int formato) { return formato == F5551 ? 255 : formato == F4444 ? 0x11 : 1; }
uint32_t op_estencil(int op, uint32_t v, uint32_t ref, int formato) {
    switch (op) {
        case Zerar: return 0;
        case Trocar: return ref & 255;
        case Inverter: return ~v & 255;
        // Em 5551 e 4444 o passo é um nível do formato.
        case Aumentar: return formato == F565 ? v : std::min(v + mult_estencil(formato), 255u);
        case Diminuir: return formato == F565 ? v : (uint32_t)std::max((int)v - (int)mult_estencil(formato), 0);
        default: return v;
    }
}
uint32_t logica(int op, uint32_t s, uint32_t d) {
    switch (op) {
        case 0: return 0;
        case 1: return s & d;
        case 2: return s & ~d;
        case 3: return s;
        case 4: return ~s & d;
        case 5: return d;
        case 6: return s ^ d;
        case 7: return s | d;
        case 8: return ~(s | d);
        case 9: return ~(s ^ d);
        case 10: return ~d;
        case 11: return s | ~d;
        case 12: return ~s;
        case 13: return ~s | d;
        case 14: return ~(s & d);
        default: return ~0u;
    }
}

struct Grad {
    float v, dx;
};

class Software final : public Desenhista {
public:
    const char* nome() const override { return "processador"; }
    void alvo(const Alvo& a) override { a_ = a; }
    void terminar() override {}
    void desenhar(const Estado& e, const Textura& t, Prim p, const Vertice* v, uint32_t n) override {
        if (!a_.cor || !a_.passo) return;
        e_ = &e, t_ = &t;
        tem_tex_ = e.textura && t.px && !e.limpar;
        if (p == Prim::Triangulos)
            for (uint32_t i = 0; i + 2 < n; i += 3) triangulo(v[i], v[i + 1], v[i + 2]);
        else if (p == Prim::Linhas)
            for (uint32_t i = 0; i + 1 < n; i += 2) linha(v[i], v[i + 1]);
        else
            for (uint32_t i = 0; i < n; i++) ponto(v[i]);
    }

private:
    Alvo a_;
    const Estado* e_ = nullptr;
    const Textura* t_ = nullptr;
    bool tem_tex_ = false, linear_ = false;
    // Uma linha de pixels em cada etapa.
    alignas(16) int32_t r_[kMaxLinha], g_[kMaxLinha], b_[kMaxLinha], al_[kMaxLinha], nb_[kMaxLinha], e2_[3][kMaxLinha];
    alignas(16) float u_[kMaxLinha], v_[kMaxLinha];
    alignas(16) uint32_t z_[kMaxLinha], tx_[kMaxLinha], d_[kMaxLinha], s_[kMaxLinha];
    alignas(16) uint8_t m_[kMaxLinha];

    static int64_t aresta(int64_t ax, int64_t ay, int64_t bx, int64_t by, int64_t px, int64_t py) {
        return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
    }

    void triangulo(const Vertice& a, const Vertice& b0, const Vertice& c0) {
        const Vertice *b = &b0, *c = &c0;
        const uint32_t cor_plana = c0.cor, cor2_plana = c0.cor2;
        int64_t X[3], Y[3];
        const auto fixo = [](float f) { return (int64_t)std::lrintf(std::clamp(f, -8192.f, 8192.f) * 16.f); };
        X[0] = fixo(a.x), Y[0] = fixo(a.y), X[1] = fixo(b->x), Y[1] = fixo(b->y), X[2] = fixo(c->x), Y[2] = fixo(c->y);
        int64_t area = aresta(X[0], Y[0], X[1], Y[1], X[2], Y[2]);
        if (!area) return;
        if (area < 0) std::swap(b, c), std::swap(X[1], X[2]), std::swap(Y[1], Y[2]), area = -area;
        const Estado& e = *e_;
        const int x0 = (int)std::max<int64_t>((std::min({X[0], X[1], X[2]}) + 7) >> 4, std::max(e.tes_x0, 0));
        const int x1 = (int)std::min<int64_t>((std::max({X[0], X[1], X[2]}) + 7) >> 4, std::min({e.tes_x1, (int)a_.passo - 1, kMaxLinha - 1}));
        const int y0 = (int)std::max<int64_t>((std::min({Y[0], Y[1], Y[2]}) + 7) >> 4, std::max(e.tes_y0, 0));
        const int y1 = (int)std::min<int64_t>((std::max({Y[0], Y[1], Y[2]}) + 7) >> 4, std::min(e.tes_y1, (int)a_.linhas - 1));
        if (x0 > x1 || y0 > y1) return;
        triangulos++;

        // Arestas: w0 oposta a `a`, w1 a `b`, w2 a `c`. Pontas de cima e da esquerda incluem o pixel.
        int64_t dx[3], dy[3], w[3];
        const int ia[3] = {1, 2, 0}, ib[3] = {2, 0, 1};
        const int64_t px = ((int64_t)x0 << 4) + 8, py = ((int64_t)y0 << 4) + 8;
        for (int i = 0; i < 3; i++) {
            const int64_t ex = X[ib[i]] - X[ia[i]], ey = Y[ib[i]] - Y[ia[i]];
            const bool inclui = ey < 0 || (ey == 0 && ex > 0);
            w[i] = aresta(X[ia[i]], Y[ia[i]], X[ib[i]], Y[ib[i]], px, py) - (inclui ? 0 : 1);
            dx[i] = -ey * 16, dy[i] = ex * 16;
        }
        // Gradientes na tela.
        const float inv = 1.0f / (float)area;
        const float gx1 = (float)dx[1] * inv, gx2 = (float)dx[2] * inv, gy1 = (float)dy[1] * inv, gy2 = (float)dy[2] * inv;
        const float l1 = (float)aresta(X[2], Y[2], X[0], Y[0], px, py) * inv, l2 = (float)aresta(X[0], Y[0], X[1], Y[1], px, py) * inv;
        struct Plano { float v, dx, dy; };
        const auto plano = [&](float p, float q, float r) {
            return Plano{p + (q - p) * l1 + (r - p) * l2, (q - p) * gx1 + (r - p) * gx2, (q - p) * gy1 + (r - p) * gy2};
        };
        const Plano z = plano(a.z, b->z, c->z);
        const auto canal = [](uint32_t k, int s) { return (float)(k >> s & 255); };
        Plano cor[4], cor2[3];
        const uint32_t ca = e.plano ? cor_plana : a.cor, cb = e.plano ? cor_plana : b->cor, cc = e.plano ? cor_plana : c->cor;
        const uint32_t sa = e.plano ? cor2_plana : a.cor2, sb = e.plano ? cor2_plana : b->cor2, sc = e.plano ? cor2_plana : c->cor2;
        const bool cor_fixa = ca == cb && cb == cc, tem2 = (sa | sb | sc) & 0xFFFFFF;
        for (int i = 0; i < 4; i++) cor[i] = plano(canal(ca, 8 * i), canal(cb, 8 * i), canal(cc, 8 * i));
        for (int i = 0; i < 3; i++) cor2[i] = plano(canal(sa, 8 * i), canal(sb, 8 * i), canal(sc, 8 * i));
        const Plano neb = plano(a.neblina * 255, b->neblina * 255, c->neblina * 255);
        const bool persp = a.w != b->w || b->w != c->w;
        const float qa = persp ? 1 / a.w : 1, qb = persp ? 1 / b->w : 1, qc = persp ? 1 / c->w : 1;
        const Plano q = plano(qa, qb, qc), U = plano(a.u * qa, b->u * qb, c->u * qc), V = plano(a.v * qa, b->v * qb, c->v * qc);
        if (tem_tex_) {
            // Ampliação ou redução: quantos texels por pixel no meio do triângulo.
            const float qm = (qa + qb + qc) / 3, um = (a.u + b->u + c->u) / 3, vm = (a.v + b->v + c->v) / 3;
            const float ux = (U.dx - um * q.dx) / qm, vx = (V.dx - vm * q.dx) / qm, uy = (U.dy - um * q.dy) / qm, vy = (V.dy - vm * q.dy) / qm;
            linear_ = std::max({std::fabs(ux), std::fabs(vx), std::fabs(uy), std::fabs(vy)}) > 1.0f ? e.min_linear : e.mag_linear;
        }

        for (int y = y0; y <= y1; y++, w[0] += dy[0], w[1] += dy[1], w[2] += dy[2]) {
            // Trecho da linha dentro das três arestas.
            int64_t i0 = 0, i1 = x1 - x0;
            for (int k = 0; k < 3; k++) {
                if (dx[k] > 0) {
                    if (w[k] < 0) i0 = std::max(i0, (-w[k] + dx[k] - 1) / dx[k]);
                } else if (dx[k] < 0) {
                    i1 = w[k] < 0 ? -1 : std::min(i1, w[k] / -dx[k]);
                } else if (w[k] < 0) {
                    i1 = -1;
                }
            }
            if (i0 > i1) continue;
            const int n = (int)(i1 - i0) + 1, x = x0 + (int)i0;
            const float fx = (float)i0, fy = (float)(y - y0);
            const auto em = [&](const Plano& p) { return p.v + p.dx * fx + p.dy * fy; };
            const float zi = em(z) + 0.5f;
            for (int i = 0; i < n; i++) z_[i] = (uint32_t)(int32_t)std::clamp(zi + z.dx * (float)i, 0.f, 65535.f);
            if (cor_fixa) {
                std::fill_n(r_, n, (int32_t)(ca & 255)), std::fill_n(g_, n, (int32_t)(ca >> 8 & 255));
                std::fill_n(b_, n, (int32_t)(ca >> 16 & 255)), std::fill_n(al_, n, (int32_t)(ca >> 24));
            } else {
                int32_t* const d[4] = {r_, g_, b_, al_};
                for (int k = 0; k < 4; k++) interpola(d[k], em(cor[k]), cor[k].dx, n);
            }
            if (tem2)
                for (int k = 0; k < 3; k++) interpola(e2_[k], em(cor2[k]), cor2[k].dx, n);
            if (e.neblina) interpola(nb_, em(neb), neb.dx, n);
            if (tem_tex_) {
                const float ui = em(U), vi = em(V);
                if (!persp) {
                    for (int i = 0; i < n; i++) u_[i] = ui + U.dx * (float)i, v_[i] = vi + V.dx * (float)i;
                } else {
                    const float qi = em(q);
                    for (int i = 0; i < n; i++) {
                        const float k = 1.0f / (qi + q.dx * (float)i);
                        u_[i] = (ui + U.dx * (float)i) * k, v_[i] = (vi + V.dx * (float)i) * k;
                    }
                }
            }
            trecho(x, y, n, tem2);
        }
    }
    static void interpola(int32_t* d, float v, float dv, int n) {
        for (int i = 0; i < n; i++) d[i] = (int32_t)std::clamp(v + dv * (float)i + 0.001f, 0.f, 255.f);
    }
    void um_pixel(int x, int y, float z, uint32_t cor, uint32_t cor2, float u, float v, float nb) {
        const Estado& e = *e_;
        if (x < std::max(e.tes_x0, 0) || y < std::max(e.tes_y0, 0) || x > e.tes_x1 || y > e.tes_y1 || x >= (int)a_.passo || y >= (int)a_.linhas) return;
        r_[0] = cor & 255, g_[0] = cor >> 8 & 255, b_[0] = cor >> 16 & 255, al_[0] = (int32_t)(cor >> 24);
        for (int k = 0; k < 3; k++) e2_[k][0] = (int32_t)(cor2 >> 8 * k & 255);
        z_[0] = (uint32_t)std::clamp(z + 0.5f, 0.f, 65535.f), nb_[0] = (int32_t)(std::clamp(nb, 0.f, 1.f) * 255), u_[0] = u, v_[0] = v;
        linear_ = e.mag_linear;
        trecho(x, y, 1, (cor2 & 0xFFFFFF) != 0);
    }
    void ponto(const Vertice& a) { um_pixel((int)std::floor(a.x), (int)std::floor(a.y), a.z, a.cor, a.cor2, a.u, a.v, a.neblina); }
    void linha(const Vertice& a, const Vertice& b) {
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
            um_pixel((int)std::floor(a.x + dx * t), (int)std::floor(a.y + dy * t), a.z * s + b.z * t, e_->plano ? b.cor : mistura(a.cor, b.cor),
                     e_->plano ? b.cor2 : mistura(a.cor2, b.cor2), (a.u * s / a.w + b.u * t / b.w) / q, (a.v * s / a.w + b.v * t / b.w) / q,
                     a.neblina * s + b.neblina * t);
        }
    }

    void ler_alvo(int x, int y, int n) {
        const uint32_t k = (uint32_t)y * a_.passo + (uint32_t)x;
        if (a_.formato == F8888) return void(std::memcpy(d_, a_.cor + 4 * k, 4 * (size_t)n));
        const uint16_t* p = reinterpret_cast<const uint16_t*>(a_.cor) + k;
        if (a_.formato == F565) for (int i = 0; i < n; i++) d_[i] = abrir565(p[i]);
        else if (a_.formato == F5551) for (int i = 0; i < n; i++) d_[i] = abrir5551(p[i]);
        else for (int i = 0; i < n; i++) d_[i] = abrir4444(p[i]);
    }
    void gravar(int x, int y, int n) {
        const uint32_t k = (uint32_t)y * a_.passo + (uint32_t)x;
        if (a_.formato == F8888) {
            uint32_t* p = reinterpret_cast<uint32_t*>(a_.cor) + k;
            for (int i = 0; i < n; i++) p[i] = m_[i] ? s_[i] : p[i];
            return;
        }
        uint16_t* p = reinterpret_cast<uint16_t*>(a_.cor) + k;
        if (a_.formato == F565) for (int i = 0; i < n; i++) p[i] = m_[i] ? fechar565(s_[i]) : p[i];
        else if (a_.formato == F5551) for (int i = 0; i < n; i++) p[i] = m_[i] ? fechar5551(s_[i]) : p[i];
        else for (int i = 0; i < n; i++) p[i] = m_[i] ? fechar4444(s_[i]) : p[i];
    }

    void amostrar(int n) {
        const int L = (int)t_->larg, A = (int)t_->alt;
        const uint32_t* px = t_->px;
        const int bs = e_->borda_s, bt = e_->borda_t;
        if (!linear_) {
            for (int i = 0; i < n; i++) {
                const int u = (int)std::floor(u_[i]), v = (int)std::floor(v_[i]);
                tx_[i] = m_[i] ? px[borda(bt, v, A) * L + borda(bs, u, L)] : 0;
            }
            return;
        }
        for (int i = 0; i < n; i++) {
            if (!m_[i]) { tx_[i] = 0; continue; }
            // 4 bits de fração, como nos chips da época.
            const int u = (int)std::floor(u_[i] * 16.f) - 8, v = (int)std::floor(v_[i] * 16.f) - 8;
            const int fu = u & 15, fv = v & 15, u0 = borda(bs, u >> 4, L), u1 = borda(bs, (u >> 4) + 1, L);
            const uint32_t *l0 = px + borda(bt, v >> 4, A) * L, *l1 = px + borda(bt, (v >> 4) + 1, A) * L;
            const uint32_t w11 = (uint32_t)(fu * fv), w10 = (uint32_t)(fu * (16 - fv)), w01 = (uint32_t)((16 - fu) * fv), w00 = (uint32_t)((16 - fu) * (16 - fv));
            const auto par = [&](int s) {
                const uint32_t k = 0x00FF00FF;
                return (((l0[u0] >> s & k) * w00 + (l0[u1] >> s & k) * w10 + (l1[u0] >> s & k) * w01 + (l1[u1] >> s & k) * w11) >> 8) & k;
            };
            tx_[i] = par(0) | par(8) << 8;
        }
    }

    void combinar(int n) {
        const Estado& e = *e_;
        const int dobro = e.dobra ? 1 : 0;
        const auto faz = [&](auto fn) {
            for (int i = 0; i < n; i++) {
                const int tr = tx_[i] & 255, tg = tx_[i] >> 8 & 255, tb = tx_[i] >> 16 & 255, ta = (int)(tx_[i] >> 24);
                fn(i, tr, tg, tb, ta);
            }
        };
        const bool A = e.usa_alfa;
        switch (e.func) {
            case Modula:
                faz([&](int i, int tr, int tg, int tb, int ta) {
                    r_[i] = std::min(((r_[i] + 1) * tr << dobro) >> 8, 255), g_[i] = std::min(((g_[i] + 1) * tg << dobro) >> 8, 255);
                    b_[i] = std::min(((b_[i] + 1) * tb << dobro) >> 8, 255);
                    if (A) al_[i] = (al_[i] + 1) * ta >> 8;
                });
                break;
            case Decalque:
                faz([&](int i, int tr, int tg, int tb, int ta) {
                    const int k = A ? ta : 255, j = 255 - k;
                    const auto m = [&](int p, int t) { return std::min((((p + 1) * j + (t + 1) * k) << dobro) >> 8, 255); };
                    r_[i] = A ? m(r_[i], tr) : std::min(tr << dobro, 255), g_[i] = A ? m(g_[i], tg) : std::min(tg << dobro, 255);
                    b_[i] = A ? m(b_[i], tb) : std::min(tb << dobro, 255);
                });
                break;
            case Mistura: {
                const int er = e.cor_ambiente & 255, eg = e.cor_ambiente >> 8 & 255, eb = e.cor_ambiente >> 16 & 255;
                faz([&](int i, int tr, int tg, int tb, int ta) {
                    const auto m = [&](int p, int t, int q) { return std::min((((255 - t) * p + t * q + 255) << dobro) >> 8, 255); };
                    r_[i] = m(r_[i], tr, er), g_[i] = m(g_[i], tg, eg), b_[i] = m(b_[i], tb, eb);
                    if (A) al_[i] = (al_[i] + 1) * ta >> 8;
                });
                break;
            }
            case Troca:
                faz([&](int i, int tr, int tg, int tb, int ta) {
                    r_[i] = std::min(tr << dobro, 255), g_[i] = std::min(tg << dobro, 255), b_[i] = std::min(tb << dobro, 255);
                    if (A) al_[i] = ta;
                });
                break;
            default:
                faz([&](int i, int tr, int tg, int tb, int ta) {
                    r_[i] = std::min((r_[i] + tr) << dobro, 255), g_[i] = std::min((g_[i] + tg) << dobro, 255), b_[i] = std::min((b_[i] + tb) << dobro, 255);
                    if (A) al_[i] = (al_[i] + 1) * ta >> 8;
                });
        }
    }

    void misturar(int n) {
        const Estado& e = *e_;
        const auto fator = [&](int f, uint32_t outra, int as, int ad, uint32_t fixo, int k) -> int {
            switch (f) {
                case OutraCor: return (int)(outra >> 8 * k & 255);
                case UmMenosOutraCor: return 255 - (int)(outra >> 8 * k & 255);
                case AlfaFonte: return as;
                case UmMenosAlfaFonte: return 255 - as;
                case AlfaDestino: return ad;
                case UmMenosAlfaDestino: return 255 - ad;
                case DobroAlfaFonte: return 2 * as;
                case DobroUmMenosAlfaFonte: return 255 - std::min(2 * as, 255);
                case DobroAlfaDestino: return 2 * ad;
                case DobroUmMenosAlfaDestino: return 255 - std::min(2 * ad, 255);
                default: return (int)(fixo >> 8 * k & 255);
            }
        };
        int32_t* const c[3] = {r_, g_, b_};
        // O caso de quase todo jogo, sem desvios por pixel.
        if (e.eq == Somar && e.fator_s == AlfaFonte && (e.fator_d == UmMenosAlfaFonte || e.fator_d == Fixo)) {
            for (int k = 0; k < 3; k++) {
                const int fx = e.fixo_d >> 8 * k & 255;
                const bool inv = e.fator_d == UmMenosAlfaFonte;
                for (int i = 0; i < n; i++) {
                    const int fd = inv ? 255 - al_[i] : fx, d = (int)(d_[i] >> 8 * k & 255);
                    c[k][i] = std::min(((c[k][i] * 2 + 1) * (al_[i] * 2 + 1) >> 10) + ((d * 2 + 1) * (fd * 2 + 1) >> 10), 255);
                }
            }
            return;
        }
        for (int i = 0; i < n; i++) {
            if (!m_[i]) continue;
            const uint32_t s = (uint32_t)(r_[i] | g_[i] << 8 | b_[i] << 16);
            const int as = al_[i], ad = (int)(d_[i] >> 24);
            for (int k = 0; k < 3; k++) {
                const int cs = c[k][i], cd = (int)(d_[i] >> 8 * k & 255);
                const auto vezes = [](int v, int f) { return (v * 2 + 1) * (f * 2 + 1) >> 10; };
                const int ps = vezes(cs, fator(e.fator_s, d_[i], as, ad, (uint32_t)e.fixo_s, k));
                const int pd = vezes(cd, fator(e.fator_d, s, as, ad, (uint32_t)e.fixo_d, k));
                int r;
                switch (e.eq) {
                    case Subtrair: r = ps - pd; break;
                    case SubtrairInverso: r = pd - ps; break;
                    case Minimo: r = std::min(cs, cd); break;
                    case Maximo: r = std::max(cs, cd); break;
                    case Diferenca: r = std::abs(cs - cd); break;
                    default: r = ps + pd;
                }
                c[k][i] = std::clamp(r, 0, 255);
            }
        }
    }

    void pontilhar(int x, int y, int n) {
        for (int i = 0; i < n; i++) {
            int k = e_->pont[y & 3] >> 4 * ((x + i) & 3) & 15;
            k = k >= 8 ? k - 16 : k;
            r_[i] = std::clamp(r_[i] + k, 0, 255), g_[i] = std::clamp(g_[i] + k, 0, 255), b_[i] = std::clamp(b_[i] + k, 0, 255);
        }
    }

    void trecho(int x, int y, int n, bool tem2) {
        const Estado& e = *e_;
        pixels += (uint64_t)n;
        uint16_t* zp = a_.z && (uint32_t)y < a_.linhas_z && (uint32_t)(x + n) <= a_.passo_z ? a_.z + (uint32_t)y * a_.passo_z + x : nullptr;
        if (e.limpar) {
            std::memset(m_, 1, (size_t)n);
            if (e.limpa_z && zp) for (int i = 0; i < n; i++) zp[i] = (uint16_t)z_[i];
            if (!e.limpa_cor && !e.limpa_alfa) return;
            const uint32_t masc = (e.limpa_cor ? 0xFFFFFFu : 0) | (e.limpa_alfa ? 0xFF000000u : 0);
            if (masc != ~0u) ler_alvo(x, y, n);
            if (e.pontilha) pontilhar(x, y, n);
            for (int i = 0; i < n; i++) {
                const uint32_t c = (uint32_t)(r_[i] | g_[i] << 8 | b_[i] << 16) | (uint32_t)al_[i] << 24;
                s_[i] = masc == ~0u ? c : (c & masc) | (d_[i] & ~masc);
            }
            return gravar(x, y, n);
        }
        std::memset(m_, 1, (size_t)n);
        const auto algum = [&] {
            uint8_t k = 0;
            for (int i = 0; i < n; i++) k |= m_[i];
            return k != 0;
        };
        if (e.z_min > 0 || e.z_max < 65535)
            for (int i = 0; i < n; i++) m_[i] &= (int)z_[i] >= e.z_min && (int)z_[i] <= e.z_max;
        const bool testa_z = e.testa_z != Sempre && zp;
        // Sem estêncil o teste de profundidade pode vir antes de tudo: o resultado é o mesmo e poupa a textura.
        if (testa_z && !e.estencil) {
            com_teste(e.testa_z, [&](auto f) { for (int i = 0; i < n; i++) m_[i] &= (uint8_t)f(z_[i], zp[i]); });
            if (!algum()) return;
        }
        if (tem_tex_) amostrar(n), combinar(n);
        else if (e.dobra)
            for (int i = 0; i < n; i++) r_[i] = std::min(2 * r_[i], 255), g_[i] = std::min(2 * g_[i], 255), b_[i] = std::min(2 * b_[i], 255);
        if (tem2)
            for (int i = 0; i < n; i++) r_[i] = std::min(r_[i] + e2_[0][i], 255), g_[i] = std::min(g_[i] + e2_[1][i], 255), b_[i] = std::min(b_[i] + e2_[2][i], 255);
        if (e.testa_cor != Sempre) {
            const uint32_t k = (uint32_t)e.masc_cor & 0xFFFFFF, ref = (uint32_t)e.ref_cor & k;
            for (int i = 0; i < n; i++) m_[i] &= (uint8_t)compara(e.testa_cor, (uint32_t)(r_[i] | g_[i] << 8 | b_[i] << 16) & k, ref);
        }
        if (e.testa_alfa != Sempre) {
            const uint32_t k = (uint32_t)e.masc_alfa, ref = (uint32_t)e.ref_alfa & k;
            com_teste(e.testa_alfa, [&](auto f) { for (int i = 0; i < n; i++) m_[i] &= (uint8_t)f((uint32_t)al_[i] & k, ref); });
        }
        if ((e.testa_alfa != Sempre || e.testa_cor != Sempre) && !algum()) return;
        if (e.neblina) {
            const int fr = e.cor_neblina & 255, fg = e.cor_neblina >> 8 & 255, fb = e.cor_neblina >> 16 & 255;
            for (int i = 0; i < n; i++) {
                const int k = nb_[i], j = 255 - k;
                r_[i] = (r_[i] * k + fr * j + 255) >> 8, g_[i] = (g_[i] * k + fg * j + 255) >> 8, b_[i] = (b_[i] * k + fb * j + 255) >> 8;
            }
        }
        ler_alvo(x, y, n);
        // O alfa que fica no alvo: no PSP ele é o estêncil e só as operações de estêncil mexem nele.
        if (e.estencil) {
            const uint32_t k = (uint32_t)e.est_masc, ref = (uint32_t)e.est_ref & k;
            for (int i = 0; i < n; i++) {
                s_[i] = d_[i];
                if (!m_[i]) continue;
                const uint32_t v = d_[i] >> 24;
                int op = e.est_passa;
                if (!compara(e.est_func, ref, v & k)) op = e.est_falha, m_[i] = 2;
                else if (testa_z && !compara(e.testa_z, z_[i], zp[i])) op = e.est_zfalha, m_[i] = 2;
                s_[i] = op_estencil(op, v, (uint32_t)e.est_ref, a_.formato) << 24 | (d_[i] & 0xFFFFFF);
            }
        } else if (e.alfa_estencil) {
            for (int i = 0; i < n; i++) s_[i] = d_[i];
        } else {
            for (int i = 0; i < n; i++) s_[i] = (uint32_t)al_[i] << 24;
        }
        if (e.grava_z && zp)
            for (int i = 0; i < n; i++) zp[i] = m_[i] == 1 ? (uint16_t)z_[i] : zp[i];
        if (e.mistura) misturar(n);
        if (e.pontilha) pontilhar(x, y, n);
        // Pixels só de estêncil (m = 2) ficam com a cor que tinham.
        for (int i = 0; i < n; i++) {
            const uint32_t c = (uint32_t)(r_[i] | g_[i] << 8 | b_[i] << 16);
            s_[i] = m_[i] == 1 ? (s_[i] & 0xFF000000) | c : s_[i];
        }
        if (e.logica >= 0)
            for (int i = 0; i < n; i++)
                if (m_[i] == 1) s_[i] = (s_[i] & 0xFF000000) | (logica(e.logica, s_[i], d_[i]) & 0xFFFFFF);
        if (e.protege) {
            const uint32_t k = (uint32_t)e.protege;
            for (int i = 0; i < n; i++) s_[i] = (s_[i] & ~k) | (d_[i] & k);
        }
        gravar(x, y, n);
    }
};

}  // namespace

std::unique_ptr<Desenhista> criar_software() { return std::make_unique<Software>(); }

}  // namespace rhemu::g3d
