#include "raster.hpp"

#include <algorithm>
#include <cstdlib>
#include <random>

namespace rhemu::nds {

namespace {
using std::abs;
using std::clamp;
using std::max;
using std::min;
typedef unsigned uint;

struct Conta {
    const int32_t *tr, *po, *qu;
    const uint8_t* tex[32];
    const uint8_t* pal[6];
    int ler_tex(int i) const { i &= (int)kTamTex - 1; return tex[i >> 14][i & 0x3FFF]; }
    int ler_pal(int i) const {
        i *= 2;
        if (i >= (int)kTamPal) i &= 0xFFFF;
        const uint8_t* q = pal[i >> 14] + (i & 0x3FFF);
        return (q[0] | q[1] << 8) & 0x7FFF;
    }
    static uint div_ds(uint a, uint b) { return a / b; }
#define S(k) tr[k]
#define P(k) po[k]
#define G(k) qu[k]
#define SAI(t) t&
#define ENTRA_SAI(t) t&
#include "raster_conta.inc"
#undef S
#undef P
#undef G
#undef SAI
#undef ENTRA_SAI
};
static_assert(sizeof(Trechos::quadro) / 4 == G_TAM);
}  // namespace

// ------------------------------------------------------------------ trechos
namespace {
struct Ponta {              // o que muda ao longo de uma aresta
    int64_t z;
    int32_t w, cor[3], st[2];
};
struct Aresta {
    const Vertice *a = nullptr, *b = nullptr;   // de cima e de baixo
    int32_t wa = 0, wb = 0;                     // W em 16 bits
    int64_t passo = 0;                          // x por linha, 18 bits de fração
    bool deitada = false;                       // mais de um pixel por linha
    bool fora = false;                          // de um pixel para cima, o valor da ponta é o do lado de fora
    int64_t x(int t) const { return ((int64_t)a->x << 18) + passo * t + (deitada ? 1 << 17 : passo < 0 ? -1 : 0); }
    int pixel(int t) const {                    // sem sair do que a aresta ocupa
        const int m = std::min(a->x, b->x), n = std::max(a->x, b->x);
        return std::clamp((int)(x(t) >> 18), m, std::max(n - 1, m));
    }
    // Pixels desta linha numa aresta deitada: do primeiro até antes do último.
    void faixa(int t, int& x0, int& x1) const {
        x0 = pixel(t), x1 = x0 + 1;
        if (!deitada) return;
        const auto borda = [&](int k) { return k <= 0 ? (int)a->x : k >= b->y - a->y ? (int)b->x : (int)((((int64_t)a->x << 18) + passo * k + (1 << 17)) >> 18); };
        x0 = borda(t), x1 = borda(t + 1);
        if (x1 < x0) std::swap(x0, x1);
        const int m = std::min(a->x, b->x), n = std::max(a->x, b->x);
        x0 = std::clamp(x0, m, n - 1), x1 = std::clamp(x1, x0, n);
    }
    // Quanto de cada pixel da borda o polígono cobre: 10 bits no primeiro pixel e 10 bits a mais por pixel. Nas arestas em
    // pé é um valor só, de 0 a 31, medido no meio da linha.
    int32_t cobertura(int t, int x0, bool direita) const {
        if (!passo) return 31 << 5;
        if (deitada) {
            const int larg = std::abs(b->x - a->x), alt = b->y - a->y, k = x0 - std::min(a->x, b->x);
            const int ini = ((k << 10) + 0x1FF) * alt / larg & 0x3FF;
            return (ini == 0x3FF ? 0 : ini) | (((alt << 10) / larg) & 0x3FF) << 10;
        }
        const int c = (int)std::clamp<int64_t>((x(t) + passo / 2 - ((int64_t)x0 << 18)) >> 13, 0, 31);
        return (direita ? c : 31 - c) << 5;
    }
    void ligar(const Vertice& p, const Vertice& q, int32_t wp, int32_t wq) {
        a = &p, b = &q, wa = wp, wb = wq;
        const int dx = b->x - a->x, dy = std::max(b->y - a->y, 1);
        // O console multiplica por 1/dy, já truncado; a diagonal exata é um caso à parte.
        passo = std::abs(dx) == dy && dy > 1 ? (dx < 0 ? -1 : 1) * (1 << 18) : (int64_t)dx * ((1 << 18) / dy);
        deitada = passo > 1 << 18 || passo < -(1 << 18);
        fora = passo >= 1 << 18 || passo <= -(1 << 18);
    }
    Ponta em(int t, bool por_w, int sobe, int desce) const {
        const int dy = std::max(b->y - a->y, 1);
        t = std::clamp(t, 0, dy);
        // Na vertical o W perde o último bit; só é reta com os dois iguais e os bits de baixo zerados.
        const bool reta = wa == wb && !(wa & 0x7E);
        const int64_t n = (int64_t)t * (wa >> 1), d = (int64_t)t * ((wa + (wa & ~wb & 1)) >> 1) + (int64_t)(dy - t) * (wb >> 1), f = d ? (n << 9) / d : 0;
        const auto entre = [&](int64_t p, int64_t q) {
            if (reta) return p <= q ? p + (q - p) * t / dy : q + (p - q) * (dy - t) / dy;
            return p + ((q - p) * f >> 9);
        };
        Ponta r;
        r.z = por_w ? ((int64_t)wa + ((int64_t)(wb - wa) * f >> 9)) << desce >> sobe : a->z + (int64_t)(b->z - a->z) * t / dy;
        r.w = (int32_t)entre(wa, wb);
        for (int k = 0; k < 3; k++) r.cor[k] = (int32_t)entre(a->cor[k], b->cor[k]);
        for (int k = 0; k < 2; k++) r.st[k] = (int32_t)entre(a->st[k], b->st[k]);
        return r;
    }
};
}  // namespace

void Trechos::montar(const Quadro3d& q) {
    trecho.clear(), poligono.clear(), celula_.clear();
    int32_t* g = quadro;
    std::memset(g, 0, sizeof quadro);
    g[G_CONTROLE] = (int32_t)q.controle, g[G_FUNDO] = (int32_t)q.cor_fundo, g[G_PROF] = (int32_t)q.prof_fundo, g[G_NEVOA] = (int32_t)q.cor_nevoa;
    g[G_DESL] = (int32_t)q.desl_nevoa, g[G_ALFA] = (int32_t)q.alfa_ref, g[G_POR_W] = q.por_w;
    std::memcpy(g + G_BORDA, q.borda, 16), std::memcpy(g + G_DENS, q.nevoa, 32), std::memcpy(g + G_TOON, q.toon, 64);
    std::fill(std::begin(inicio), std::end(inicio), 0);

    for (const Poligono& p : q.poligonos) {
        const uint32_t np = (uint32_t)(poligono.size() / P_TAM), fmt = p.tex >> 26 & 7;
        poligono.insert(poligono.end(), {(int32_t)p.atrib, (int32_t)p.tex, (int32_t)(p.pal * (fmt == 2 ? 4 : 8)), (int32_t)(p.sombra | (uint32_t)p.de_frente << 2 | (uint32_t)p.grupo << 3)});
        if (p.ymin >= p.ymax) continue;
        const int n = p.n;
        const Vertice* v[10];
        int32_t w[10], maior = 0, topo = 0;
        for (int k = 0; k < n; k++) {
            v[k] = &q.vertices[p.v[k]], maior = std::max(maior, v[k]->w);
            if (v[k]->y < v[topo]->y || (v[k]->y == v[topo]->y && v[k]->x < v[topo]->x)) topo = k;
        }
        int desce = 0;
        while (maior >> desce > 0xFFFF) desce += 4;
        while (!desce && maior && maior << 4 <= 0xFFFF) maior <<= 4, desce -= 4;
        const int sobe = desce < 0 ? -desce : 0;
        if (desce < 0) desce = 0;
        for (int k = 0; k < n; k++) w[k] = std::max(v[k]->w << sobe >> desce, 1);

        const uint32_t alfa = p.atrib >> 16 & 31;
        // Sem suavização nem borda marcada, o polígono opaco deixa a borda de baixo e da direita para o vizinho.
        const bool inteiro = !alfa || (p.translucido && (q.controle & 8)) || (q.controle & 0x30);
        const auto por = [&](int y, int xa, int xb, int ne, int nd, int32_t ce, int32_t cd, bool linha_borda, int ia, int ib, const Ponta& e, const Ponta& d) {
            // Numa borda que começa fora da tela, a cobertura já andou.
            if (xa < 0) ce += (ce >> 10) * -xa, ne = std::max(ne + xa, 0), xa = 0;
            if (xb > 256) nd = std::max(nd - (xb - 256), 0), xb = 256;
            if (xa >= xb) return;
            const uint32_t k = (uint32_t)(trecho.size() / S_TAM);
            const auto cor = [](const Ponta& a) { return a.cor[0] | a.cor[1] << 9 | a.cor[2] << 18; };
            const auto st = [](const Ponta& a) { return (int32_t)((uint32_t)(a.st[0] & 0xFFFF) | (uint32_t)a.st[1] << 16); };
            trecho.insert(trecho.end(), {(int32_t)((uint32_t)xa | (uint32_t)xb << 9 | np << 18), ne | nd << 9 | (int)linha_borda << 18,
                (int32_t)((uint32_t)e.w | (uint32_t)d.w << 16), (int32_t)e.z, (int32_t)d.z, cor(e), cor(d), st(e), st(d), std::clamp(ia, 0, 511) | std::clamp(ib, 0, 511) << 9, ce, cd});
            for (int c = xa / kPorColuna; c <= (xb - 1) / kPorColuna; c++) {
                const uint32_t cel = (uint32_t)(y * kColunas + c);
                inicio[cel + 1]++;
                celula_.push_back(cel), celula_.push_back(k);
            }
        };
        bool chato = true;
        for (int k = 0; k < n; k++) chato &= v[k]->y == v[0]->y;
        if (chato) {   // uma linha só, do vértice mais à esquerda ao mais à direita
            int a = 0, b = 0;
            for (int k = 1; k < n; k++) { if (v[k]->x < v[a]->x) a = k; if (v[k]->x > v[b]->x) b = k; }
            Aresta e, d;
            e.ligar(*v[a], *v[a], w[a], w[a]), d.ligar(*v[b], *v[b], w[b], w[b]);
            por(p.ymin, v[a]->x, std::max<int>(v[b]->x, v[a]->x + 1), 511, 0, 31 << 5, 31 << 5, true, v[a]->x, v[b]->x, e.em(0, q.por_w, sobe, desce), d.em(0, q.por_w, sobe, desce));
            continue;
        }
        // 0 = esquerda e 1 = direita, pelo lado para o qual o polígono está virado. Se elas se cruzam, trocam.
        Aresta ar[2];
        int em[2] = {topo, topo};
        const auto anda = [&](int lado, int y) {
            const int s = (lado == 0) == (p.de_frente != 0) ? 1 : n - 1;
            for (int volta = 0; volta < n; volta++) {
                const int i = em[lado], j = (i + s) % n;
                if (v[j]->y > y && v[i]->y <= y) { ar[lado].ligar(*v[i], *v[j], w[i], w[j]); return; }
                em[lado] = j;
            }
        };
        anda(0, p.ymin), anda(1, p.ymin);
        for (int y = p.ymin; y < p.ymax; y++) {
            for (int l = 0; l < 2; l++) if (!ar[l].b || y >= ar[l].b->y) anda(l, y);
            if (!ar[0].b || !ar[1].b) break;
            const Aresta *e = &ar[0], *d = &ar[1];
            const auto primeiro = [&](const Aresta& a, bool direita) {
                int x0, x1;
                a.faixa(y - a.a->y, x0, x1);
                return a.deitada && direita ? std::max(x1 - 1, x0) : x0;
            };
            int xa = primeiro(*e, false), xu = primeiro(*d, true);
            // Uma borda direita em pé fica um pixel antes, menos quando o trecho é uma linha só.
            if (!d->passo && (e->passo || xa != xu) && xu) xu--;
            const bool trocadas = xa > xu;
            if (trocadas) std::swap(e, d), std::swap(xa, xu);
            const int te = y - e->a->y, td = y - d->a->y;
            int x0, x1, ne = 1, nd = 1;
            if (e->deitada && !trocadas) e->faixa(te, x0, x1), ne = std::max(x1 - x0, 1);
            if (d->deitada && !trocadas) d->faixa(td, x0, x1), nd = std::max(x1 - x0, 1);
            const int xb = xu + 1;
            // O valor de cada ponta é o do lado de fora da borda.
            const Ponta pe = e->em(te + (e->fora && (trocadas ? e->passo > 0 : e->passo < 0)), q.por_w, sobe, desce), pd = d->em(td + (d->fora && (trocadas ? d->passo < 0 : d->passo > 0)), q.por_w, sobe, desce);
            const int32_t ce = trocadas && e->deitada ? 31 << 5 : e->cobertura(te, xa, false), cd = trocadas && d->deitada ? 31 << 5 : d->cobertura(td, xb - nd, true);
            const int ia = xa, ib = xb;
            int va = xa, vb = xb;
            if (!inteiro) {   // quais bordas um polígono opaco pinta: as que não são do vizinho
                const bool base = y == p.ymax - 1 && e->b->x != d->b->x;
                bool pe_, pd_;
                if (trocadas) {
                    pe_ = e->passo < 0 || !e->deitada || (base && e->deitada);
                    pd_ = (d->passo > 0 && d->deitada) || (!(d->passo < 0 && d->deitada) && !e->passo) || (base && d->deitada);
                } else {
                    pe_ = e->passo < 0 || !e->deitada || (base && e->deitada) || (e->passo == d->passo && xa + ne == xb);
                    pd_ = (d->passo > 0 && d->deitada) || !d->passo || (base && d->deitada);
                }
                if (!pe_) va = std::min(xa + ne, xb);
                if (!pd_) vb = std::max(xb - nd, pe_ ? std::min(xa + ne, xb) : va);
            }
            por(y, va, vb, std::min(std::max(xa + ne - va, 0), 511), std::min(std::max(vb - (xb - nd), 0), 511), ce, cd, y == p.ymin || y == p.ymax - 1, ia, ib, pe, pd);
        }
    }
    for (int k = 0; k < kAlt3d * kColunas; k++) inicio[k + 1] += inicio[k];
    itens.resize(celula_.size() / 2);
    static thread_local uint32_t aqui[kAlt3d * kColunas];
    std::copy(inicio, inicio + kAlt3d * kColunas, aqui);
    for (size_t k = 0; k < celula_.size(); k += 2) itens[aqui[celula_[k]]++] = celula_[k + 1];
}

// ------------------------------------------------------------------ processador
namespace {
void terminar_linha(Conta& c, const int32_t* m, int y, uint32_t* sai) {
    const int32_t* g = c.qu;
    for (int x = 0; x < kLarg3d; x++, m += 6) {
        int cor = m[0], atr = m[2];
        if ((g[G_CONTROLE] & 0x20) && (atr & A_BORDA)) {   // vale também com um translúcido por cima
            // Borda marcada: algum vizinho é de outro polígono e está mais longe. Fora da tela vale o fundo.
            int fc, fp, fa;
            const int id = atr & 63;
            const auto outro = [&](const int32_t* v, bool dentro) {
                if (!dentro) c.fundo_ds(x, y, fc, fp, fa);
                return ((dentro ? v[2] : fa) & 63) != id && m[1] < (dentro ? v[1] : fp);
            };
            if (outro(m - 6, x > 0) || outro(m + 6, x < 255) || outro(m - 6 * kLarg3d, y > 0) || outro(m + 6 * kLarg3d, y < 191)) {
                cor = (cor & (31 << 24)) | c.cor_de15(c.meia(g[G_BORDA + (id >> 4)], id >> 3) & 0x7FFF);
                atr = (atr & ~(31 << A_COBRE)) | 16 << A_COBRE;
            }
        }
        sai[x] = (uint32_t)c.fim_ds(cor, m[1], atr, m[3], m[4], m[5]);
    }
}

class Software final : public Desenhista3d {
public:
    const char* nome() const override { return "processador"; }
    void desenhar(const Trechos& t, const Vram& v) override {
        Conta c;
        c.qu = t.quadro;
        for (uint32_t k = 0; k < 32; k++) c.tex[k] = v.pag(VisTex, k);
        for (uint32_t k = 0; k < 6; k++) c.pal[k] = v.pag(VisTexPal, k);
        const bool depois = t.quadro[G_CONTROLE] & 0x20;
        int32_t est[kPorColuna];
        for (int y = 0; y < kAlt3d; y++)
            for (int col = 0; col < kColunas; col++) {
                const int x0 = col * kPorColuna;
                int32_t* m = &camadas_[(size_t)(6 * (y * kLarg3d + x0))];
                for (int k = 0; k < kPorColuna; k++) {
                    int32_t* w = m + 6 * k;
                    c.fundo_ds(x0 + k, y, w[0], w[1], w[2]);
                    w[3] = w[0], w[4] = w[1], w[5] = w[2], est[k] = 0;
                }
                const uint32_t cel = (uint32_t)(y * kColunas + col);
                for (uint32_t i = t.inicio[cel]; i < t.inicio[cel + 1]; i++) {
                    c.tr = &t.trecho[t.itens[i] * S_TAM];
                    c.po = &t.poligono[((uint32_t)c.tr[S_X] >> 18) * P_TAM];
                    const int a = std::max((c.tr[S_X] & 511) - x0, 0), b = std::min((c.tr[S_X] >> 9 & 511) - x0, kPorColuna);
                    for (int k = a; k < b; k++) {
                        int32_t* w = m + 6 * k;
                        c.ponto_ds(x0 + k, w[0], w[1], w[2], w[3], w[4], w[5], est[k]);
                    }
                }
                if (!depois)
                    for (int k = 0; k < kPorColuna; k++) { const int32_t* w = m + 6 * k; tela_[(size_t)(y * kLarg3d + x0 + k)] = (uint32_t)c.fim_ds(w[0], w[1], w[2], w[3], w[4], w[5]); }
            }
        if (depois) for (int y = 0; y < kAlt3d; y++) terminar_linha(c, &camadas_[(size_t)(6 * y * kLarg3d)], y, &tela_[(size_t)(y * kLarg3d)]);
    }
    const uint32_t* pronto() override { return tela_.data(); }

private:
    std::vector<int32_t> camadas_ = std::vector<int32_t>(6 * kLarg3d * kAlt3d);
    std::vector<uint32_t> tela_ = std::vector<uint32_t>(kLarg3d * kAlt3d);
};
}  // namespace

void terminar_quadro(const int32_t* quadro, const int32_t* camadas, const Vram& v, uint32_t* sai) {
    Conta c;
    c.qu = quadro;
    for (uint32_t k = 0; k < 32; k++) c.tex[k] = v.pag(VisTex, k);
    for (uint32_t k = 0; k < 6; k++) c.pal[k] = v.pag(VisTexPal, k);
    for (int y = 0; y < kAlt3d; y++) terminar_linha(c, camadas + 6 * y * kLarg3d, y, sai + y * kLarg3d);
}
std::unique_ptr<Desenhista3d> raster_software() { return std::make_unique<Software>(); }

}  // namespace rhemu::nds
