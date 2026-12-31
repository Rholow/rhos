#include "geometria.hpp"

#include <algorithm>

namespace rhemu::nds {

namespace {
__extension__ typedef __int128 i128;
constexpr int32_t kUm = 0x1000;
int32_t s10(uint32_t v, int d) { return (int32_t)(v >> d << 22) >> 22; }
uint8_t parametros(uint32_t c) {
    switch (c) {
        case 0x16: case 0x18: return 16;
        case 0x17: case 0x19: return 12;
        case 0x1A: return 9;
        case 0x1B: case 0x1C: case 0x70: return 3;
        case 0x23: case 0x71: return 2;
        case 0x34: return 32;
        case 0x10: case 0x12: case 0x13: case 0x14: case 0x20: case 0x21: case 0x22: case 0x24: case 0x25: case 0x26: case 0x27: case 0x28: case 0x29:
        case 0x2A: case 0x2B: case 0x30: case 0x31: case 0x32: case 0x33: case 0x40: case 0x50: case 0x60: case 0x72: return 1;
    }
    return 0;
}
void cor5(uint32_t v, int32_t* c) { for (int k = 0; k < 3; k++) c[k] = (int32_t)(v >> (5 * k) & 31); }
}  // namespace

void Geometria::reiniciar() {
    std::memset(&e, 0, sizeof e);
    for (Matriz* m : {&e.proj, &e.pos, &e.vet, &e.tex, &e.pilha_proj, &e.pilha_tex})
        for (int k = 0; k < 4; k++) m->m[5 * k] = kUm;
    e.visor = 0xBFFF0000, e.um_ponto = 0x7FFF;
    clip_velha_ = true;
    espera_.clear(), verts_.clear(), pols_.clear();
}

// ------------------------------------------------------------------ fila
void Geometria::fila(uint32_t v) {
    if (!e.pacote) {
        e.pacote = v, e.nparam = 0;
    } else {
        comando(e.pacote & 0xFF, v);
        if (++e.nparam < parametros(e.pacote & 0xFF)) return;
        e.pacote >>= 8, e.nparam = 0;
    }
    // Os comandos sem parâmetro (e os vazios) saem na hora.
    while (e.pacote && !parametros(e.pacote & 0xFF)) {
        if (e.pacote & 0xFF) comando(e.pacote & 0xFF, 0);
        e.pacote >>= 8;
    }
}
void Geometria::porta(uint32_t o, uint32_t v) { comando(o >> 2 & 0x7F, v); }
void Geometria::comando(uint32_t c, uint32_t v) {
    if (e.troca) {
        espera_.push_back({c, v});
        return;
    }
    const uint32_t n = parametros(c);
    if (!e.falta) e.comando = c, e.falta = n ? n : 1;
    if (e.comando != c) e.comando = c, e.falta = n ? n : 1;   // só um programa errado mistura as portas
    e.param[(n ? n : 1) - e.falta] = v;
    if (--e.falta == 0) executar(c, e.param);
}

// ------------------------------------------------------------------ matrizes
void Geometria::mult(Matriz& c, const Matriz& m) {   // C = M × C
    const Matriz a = c;
    for (int l = 0; l < 4; l++)
        for (int k = 0; k < 4; k++) {
            int64_t s = 0;
            for (int j = 0; j < 4; j++) s += (int64_t)m.m[4 * l + j] * a.m[4 * j + k];
            c.m[4 * l + k] = (int32_t)(s >> 12);
        }
}
void Geometria::recalcular() const {
    if (!clip_velha_) return;
    clip_ = e.proj;
    mult(clip_, e.pos);
    clip_velha_ = false;
}
void Geometria::por_matriz(const Matriz& m, bool carrega, bool escala) {
    const auto poe = [&](Matriz& c) { if (carrega) c = m; else mult(c, m); };
    switch (e.modo) {
        case 0: poe(e.proj); break;
        case 1: poe(e.pos); break;
        case 2: poe(e.pos); if (!escala) poe(e.vet); break;
        case 3: poe(e.tex); return;
    }
    clip_velha_ = true;
}

void Geometria::executar(uint32_t c, const uint32_t* p) {
    const auto monta = [&](int linhas, int colunas) {
        Matriz m{};
        for (int k = 0; k < 4; k++) m.m[5 * k] = kUm;
        for (int l = 0; l < linhas; l++)
            for (int k = 0; k < colunas; k++) m.m[4 * l + k] = (int32_t)*p++;
        return m;
    };
    switch (c) {
        case 0x10: e.modo = p[0] & 3; break;
        case 0x11:
            if (e.modo == 0) {
                if (e.ponteiro_proj) e.situacao |= 0x8000;
                e.pilha_proj = e.proj, e.ponteiro_proj ^= 1;
            } else if (e.modo == 3) {
                e.pilha_tex = e.tex, e.ponteiro_tex ^= 1;
            } else {
                if (e.ponteiro > 30) e.situacao |= 0x8000;
                e.pilha_pos[e.ponteiro & 31] = e.pos, e.pilha_vet[e.ponteiro & 31] = e.vet;
                e.ponteiro = (e.ponteiro + 1) & 63;
            }
            break;
        case 0x12:
            if (e.modo == 0) {
                if (!e.ponteiro_proj) e.situacao |= 0x8000;
                e.ponteiro_proj ^= 1, e.proj = e.pilha_proj;
            } else if (e.modo == 3) {
                e.ponteiro_tex ^= 1, e.tex = e.pilha_tex;
            } else {
                e.ponteiro = (e.ponteiro - p[0]) & 63;
                if (e.ponteiro > 30) e.situacao |= 0x8000;
                e.pos = e.pilha_pos[e.ponteiro & 31], e.vet = e.pilha_vet[e.ponteiro & 31];
            }
            clip_velha_ = true;
            break;
        case 0x13:
            if (e.modo == 0) e.pilha_proj = e.proj;
            else if (e.modo == 3) e.pilha_tex = e.tex;
            else {
                if ((p[0] & 31) == 31) e.situacao |= 0x8000;
                e.pilha_pos[p[0] & 31] = e.pos, e.pilha_vet[p[0] & 31] = e.vet;
            }
            break;
        case 0x14:
            if (e.modo == 0) e.proj = e.pilha_proj;
            else if (e.modo == 3) e.tex = e.pilha_tex;
            else {
                if ((p[0] & 31) == 31) e.situacao |= 0x8000;
                e.pos = e.pilha_pos[p[0] & 31], e.vet = e.pilha_vet[p[0] & 31];
            }
            clip_velha_ = true;
            break;
        case 0x15: por_matriz(monta(0, 0), true); break;
        case 0x16: por_matriz(monta(4, 4), true); break;
        case 0x17: por_matriz(monta(4, 3), true); break;
        case 0x18: por_matriz(monta(4, 4), false); break;
        case 0x19: por_matriz(monta(4, 3), false); break;
        case 0x1A: por_matriz(monta(3, 3), false); break;
        case 0x1B: {
            Matriz m{};
            for (int k = 0; k < 3; k++) m.m[5 * k] = (int32_t)p[k];
            m.m[15] = kUm;
            por_matriz(m, false, true);
            break;
        }
        case 0x1C: {
            Matriz m{};
            for (int k = 0; k < 4; k++) m.m[5 * k] = kUm;
            for (int k = 0; k < 3; k++) m.m[12 + k] = (int32_t)p[k];
            por_matriz(m, false);
            break;
        }
        case 0x20: cor5(p[0], e.cor); break;
        case 0x21:
            for (int k = 0; k < 3; k++) e.normal[k] = s10(p[0], 10 * k);
            luz();
            break;
        case 0x22: {
            e.s0 = (int16_t)p[0], e.t0 = (int16_t)(p[0] >> 16);
            if ((e.tex_param >> 30) == 1) {
                const int32_t* m = e.tex.m;
                e.s = (int32_t)(((int64_t)e.s0 * m[0] + (int64_t)e.t0 * m[4] + m[8] + m[12]) >> 12);
                e.t = (int32_t)(((int64_t)e.s0 * m[1] + (int64_t)e.t0 * m[5] + m[9] + m[13]) >> 12);
            } else {
                e.s = e.s0, e.t = e.t0;
            }
            break;
        }
        case 0x23: e.vx = (int16_t)p[0], e.vy = (int16_t)(p[0] >> 16), e.vz = (int16_t)p[1]; vertice(); break;
        case 0x24: e.vx = s10(p[0], 0) << 6, e.vy = s10(p[0], 10) << 6, e.vz = s10(p[0], 20) << 6; vertice(); break;
        case 0x25: e.vx = (int16_t)p[0], e.vy = (int16_t)(p[0] >> 16); vertice(); break;
        case 0x26: e.vx = (int16_t)p[0], e.vz = (int16_t)(p[0] >> 16); vertice(); break;
        case 0x27: e.vy = (int16_t)p[0], e.vz = (int16_t)(p[0] >> 16); vertice(); break;
        case 0x28:
            e.vx = (int16_t)(e.vx + s10(p[0], 0)), e.vy = (int16_t)(e.vy + s10(p[0], 10)), e.vz = (int16_t)(e.vz + s10(p[0], 20));
            vertice();
            break;
        case 0x29: e.atrib_novo = p[0]; break;
        case 0x2A: e.tex_param = p[0]; break;
        case 0x2B: e.pal = p[0] & 0x1FFF; break;
        case 0x30:
            cor5(p[0], e.dif), cor5(p[0] >> 16, e.amb);
            if (p[0] & 0x8000) cor5(p[0], e.cor);
            break;
        case 0x31: cor5(p[0], e.esp), cor5(p[0] >> 16, e.emi), e.tabela_brilho = p[0] >> 15 & 1; break;
        case 0x32: {
            int32_t* l = e.luz_vet[p[0] >> 30];
            const int32_t v[3] = {s10(p[0], 0), s10(p[0], 10), s10(p[0], 20)};
            for (int k = 0; k < 3; k++) l[k] = (int32_t)(((int64_t)v[0] * e.vet.m[k] + (int64_t)v[1] * e.vet.m[4 + k] + (int64_t)v[2] * e.vet.m[8 + k]) >> 12);
            break;
        }
        case 0x33: cor5(p[0], e.luz_cor[p[0] >> 30]); break;
        case 0x34: for (int k = 0; k < 128; k++) e.brilho[k] = (uint8_t)(p[k >> 2] >> (8 * (k & 3))); break;
        case 0x40: e.primitiva = p[0] & 3, e.atrib = e.atrib_novo, e.nv = 0, e.primitiva_par = 0; break;
        case 0x41: break;
        case 0x50: e.troca = 1, e.param_troca = p[0]; break;
        case 0x60: e.visor = p[0]; break;
        case 0x70: {   // a caixa está (em parte) à vista?
            recalcular();
            const int32_t x[2] = {(int16_t)p[0], (int16_t)((int16_t)p[0] + (int16_t)(p[1] >> 16))}, y[2] = {(int16_t)(p[0] >> 16), (int16_t)((int16_t)(p[0] >> 16) + (int16_t)p[2])},
                          z[2] = {(int16_t)p[1], (int16_t)((int16_t)p[1] + (int16_t)(p[2] >> 16))};
            int64_t c8[8][4];
            for (int k = 0; k < 8; k++)
                for (int j = 0; j < 4; j++)
                    c8[k][j] = ((int64_t)x[k & 1] * clip_.m[j] + (int64_t)y[k >> 1 & 1] * clip_.m[4 + j] + (int64_t)z[k >> 2] * clip_.m[8 + j] + ((int64_t)clip_.m[12 + j] << 12)) >> 12;
            static const uint8_t face[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
            bool dentro = false;
            for (const auto& f : face) {
                Vert4 v[16], w[16];
                int n = 4;
                for (int k = 0; k < 4; k++) { v[k] = {}; std::copy(c8[f[k]], c8[f[k]] + 4, v[k].p); }
                for (int pl = 0; pl < 6 && n; pl++) {
                    const int eixo = pl >> 1, sinal = pl & 1 ? -1 : 1;
                    int nn = 0;
                    const auto d = [&](const Vert4& a) { return a.p[3] + sinal * a.p[eixo]; };
                    for (int k = 0; k < n; k++) {
                        const Vert4 &a = v[k], &b = v[(k + 1) % n];
                        const int64_t da = d(a), db = d(b);
                        if (da >= 0) w[nn++] = a;
                        if ((da >= 0) != (db >= 0)) {
                            Vert4 r{};
                            for (int j = 0; j < 4; j++) r.p[j] = a.p[j] + (int64_t)((i128)(b.p[j] - a.p[j]) * da / (da - db));
                            w[nn++] = r;
                        }
                    }
                    std::copy(w, w + nn, v), n = nn;
                }
                if (n) dentro = true;
            }
            e.situacao = (e.situacao & ~2u) | (uint32_t)dentro << 1;
            break;
        }
        case 0x71:
            e.vx = (int16_t)p[0], e.vy = (int16_t)(p[0] >> 16), e.vz = (int16_t)p[1];
            recalcular();
            for (int j = 0; j < 4; j++)
                e.resultado_pos[j] = (int32_t)(((int64_t)e.vx * clip_.m[j] + (int64_t)e.vy * clip_.m[4 + j] + (int64_t)e.vz * clip_.m[8 + j] + ((int64_t)clip_.m[12 + j] << 12)) >> 12);
            break;
        case 0x72: {
            const int32_t v[3] = {s10(p[0], 0), s10(p[0], 10), s10(p[0], 20)};
            for (int k = 0; k < 3; k++) {
                const int64_t s = ((int64_t)v[0] * e.vet.m[k] + (int64_t)v[1] * e.vet.m[4 + k] + (int64_t)v[2] * e.vet.m[8 + k]) >> 9;
                e.resultado_vet[k] = (int32_t)((uint32_t)s << 19) >> 19;   // 4 bits de sinal e 12 de fração
            }
            break;
        }
    }
}

void Geometria::luz() {
    if ((e.tex_param >> 30) == 2) {
        const int32_t* m = e.tex.m;
        const int64_t n[3] = {e.normal[0], e.normal[1], e.normal[2]};
        e.s = e.s0 + (int32_t)((n[0] * m[0] + n[1] * m[4] + n[2] * m[8]) >> 21);
        e.t = e.t0 + (int32_t)((n[0] * m[1] + n[1] * m[5] + n[2] * m[9]) >> 21);
    }
    int32_t n[3];
    for (int k = 0; k < 3; k++)
        n[k] = (int32_t)(((int64_t)e.normal[0] * e.vet.m[k] + (int64_t)e.normal[1] * e.vet.m[4 + k] + (int64_t)e.normal[2] * e.vet.m[8 + k]) >> 12);
    int32_t c[3] = {e.emi[0] << 13, e.emi[1] << 13, e.emi[2] << 13};   // 13 bits de fração
    for (int l = 0; l < 4; l++) {
        if (!(e.atrib >> l & 1)) continue;
        const int32_t* v = e.luz_vet[l];
        const int32_t dif = std::clamp(-(v[0] * n[0] + v[1] * n[1] + v[2] * n[2]) >> 10, 0, 255);
        // Metade entre a luz e quem olha (0, 0, -1).
        const int32_t mei = -(v[0] * n[0] + v[1] * n[1] + (v[2] - 0x200) * n[2]) >> 10;
        int32_t bri = 0;
        if (mei > 0) {
            const int32_t h = std::min(mei, 511);
            // cos² do ângulo: |metade|² = (1 - luz.z) / 2.
            const int32_t den = 0x200 - v[2];
            bri = den > 0 ? std::clamp(2 * (h * h) / den - 256, 0, 255) : 0;   // 2cos² - 1
        }
        if (e.tabela_brilho) bri = e.brilho[bri >> 1];
        for (int k = 0; k < 3; k++) {
            const int32_t luz = e.luz_cor[l][k];
            c[k] += e.esp[k] * luz * bri + e.dif[k] * luz * dif + (e.amb[k] * luz << 8);
        }
    }
    // Cada parcela é cor × cor × nível: 5 + 5 + 8 bits; a emissão fica na mesma escala.
    for (int k = 0; k < 3; k++) e.cor[k] = std::min(c[k] >> 13, 31);
}

// ------------------------------------------------------------------ polígonos
void Geometria::vertice() {
    recalcular();
    if (e.nv >= 4) e.nv = 0;
    Vert4& v = e.lista[e.nv];
    for (int j = 0; j < 4; j++)
        v.p[j] = ((int64_t)e.vx * clip_.m[j] + (int64_t)e.vy * clip_.m[4 + j] + (int64_t)e.vz * clip_.m[8 + j] + ((int64_t)clip_.m[12 + j] << 12)) >> 12;
    for (int k = 0; k < 3; k++) v.cor[k] = e.cor[k];
    if ((e.tex_param >> 30) == 3) {
        const int32_t* m = e.tex.m;
        v.st[0] = e.s0 + (int32_t)(((int64_t)e.vx * m[0] + (int64_t)e.vy * m[4] + (int64_t)e.vz * m[8]) >> 24);
        v.st[1] = e.t0 + (int32_t)(((int64_t)e.vx * m[1] + (int64_t)e.vy * m[5] + (int64_t)e.vz * m[9]) >> 24);
    } else {
        v.st[0] = e.s, v.st[1] = e.t;
    }
    for (int32_t& x : v.st) x = (int16_t)x;
    v.onde = -1;
    e.nv++;
    Vert4* l = e.lista;
    static const uint8_t kReta[4] = {0, 1, 2, 3}, kTira[4] = {0, 1, 3, 2};
    switch (e.primitiva) {
        case 0: if (e.nv == 3) fechar_poligono(l, kReta, 3), e.nv = 0; break;
        case 1: if (e.nv == 4) fechar_poligono(l, kReta, 4), e.nv = 0; break;
        case 2:
            if (e.nv == 3) {
                fechar_poligono(l, kReta, 3);
                // O seguinte tem de girar para o mesmo lado: (v1, v2, v3) vira (v2, v1, v3).
                if (e.primitiva_par ^= 1) l[0] = l[2]; else l[1] = l[2];
                e.nv = 2;
            }
            break;
        case 3:
            if (e.nv == 4) {
                fechar_poligono(l, kTira, 4);
                l[0] = l[2], l[1] = l[3], e.nv = 2;
            }
            break;
    }
}

void Geometria::fechar_poligono(Vert4* lista, const uint8_t* ordem, int n) {
    Vert4 o[4];
    for (int k = 0; k < n; k++) o[k] = lista[ordem[k]];
    if (pols_.size() >= kMaxPol) { e.controle |= 0x2000; return; }
    // Frente ou costas: o sinal do determinante de (x, y, w) dos três primeiros vértices.
    const auto det = [&](const Vert4& a, const Vert4& b, const Vert4& c) {
        const i128 x = (i128)a.p[0] * (b.p[1] * (i128)c.p[3] - c.p[1] * (i128)b.p[3]), y = (i128)a.p[1] * (b.p[3] * (i128)c.p[0] - c.p[3] * (i128)b.p[0]),
                   z = (i128)a.p[3] * (b.p[0] * (i128)c.p[1] - c.p[0] * (i128)b.p[1]);
        return x + y + z;
    };
    i128 d = det(o[0], o[1], o[2]);
    if (!d && n == 4) d = det(o[0], o[2], o[3]);
    const bool frente = d > 0, costas = d < 0;
    if ((frente && !(e.atrib & 0x80)) || (costas && !(e.atrib & 0x40))) return;   // o de lado (linha) sempre aparece

    Vert4 a[16], b[16];
    std::copy(o, o + n, a);
    bool cortado = false;
    if (!(e.atrib & 0x1000))
        for (int k = 0; k < n; k++) if (a[k].p[2] > a[k].p[3]) return;   // cruza o plano de trás
    static const uint8_t kPlanos[6] = {5, 4, 3, 2, 1, 0};   // z, y, x; o ímpar é o lado +w
    for (uint8_t pl : kPlanos) {
        const int eixo = pl >> 1, sinal = pl & 1 ? -1 : 1;
        const auto dist = [&](const Vert4& v) { return v.p[3] + sinal * v.p[eixo]; };
        bool todos = true;
        for (int k = 0; k < n; k++) todos &= dist(a[k]) >= 0;
        if (todos) continue;
        int nn = 0;
        for (int k = 0; k < n; k++) {
            const Vert4 &p = a[k], &q = a[(k + 1) % n];
            const int64_t dp = dist(p), dq = dist(q);
            if (dp >= 0) b[nn++] = p;
            if ((dp >= 0) == (dq >= 0)) continue;
            // Sempre do vértice de fora para o de dentro: o corte dá o mesmo nos dois polígonos que dividem a aresta.
            const Vert4 &in = dp >= 0 ? q : p, &fo = dp >= 0 ? p : q;   // de onde e para onde
            const int64_t di = dist(in), den = di - dist(fo);
            Vert4 r;
            for (int j = 0; j < 4; j++) r.p[j] = in.p[j] + (int64_t)((i128)(fo.p[j] - in.p[j]) * di / den);
            r.p[eixo] = -sinal * r.p[3];
            // As cores andam com a fração cheia: cada corte arredonda para baixo a partir de quase um a mais.
            for (int j = 0; j < 3; j++) r.cor[j] = (int32_t)((in.cor[j] * 4096 + 4095 + (int64_t)((i128)((fo.cor[j] - in.cor[j]) * 4096) * di / den)) >> 12);
            for (int j = 0; j < 2; j++) r.st[j] = in.st[j] + (int32_t)((fo.st[j] - in.st[j]) * di / den);
            b[nn++] = r;
        }
        if (nn < 2) return;
        std::copy(b, b + nn, a), n = nn, cortado = true;
        if (n > 10) n = 10;
    }
    if (n < 3 || verts_.size() + (size_t)n > kMaxVert) { if (n >= 3) e.controle |= 0x2000; return; }

    const int32_t x1 = (int32_t)(e.visor & 255), y1 = (int32_t)(e.visor >> 8 & 255), x2 = (int32_t)(e.visor >> 16 & 255), y2 = (int32_t)(e.visor >> 24);
    const int64_t larg = (x2 - x1 + 1) & 511, alt = (y2 - y1 + 1) & 255;
    Poligono p{};
    p.atrib = e.atrib, p.tex = e.tex_param, p.pal = e.pal, p.n = (uint8_t)n, p.de_frente = !costas;
    int32_t ymin = 255, ymax = 0, xa = 511, xb = 0;
    bool perto = false;
    const size_t antes = verts_.size();
    for (int k = 0; k < n; k++) {
        const int64_t w = a[k].p[3];
        Vertice v{};
        if (w > 0) {
            v.x = (int16_t)(((a[k].p[0] + w) * larg / (2 * w) + x1) & 511);
            v.y = (int16_t)(((w - a[k].p[1]) * alt / (2 * w) + (191 - y2)) & 255);
            const int64_t z = ((a[k].p[2] << 14) / w + 0x3FFF) << 9;
            v.z = (int32_t)std::clamp<int64_t>(z, 0, 0xFFFFFF);
        } else {
            v.x = (int16_t)x1, v.y = (int16_t)(191 - y2);
        }
        v.w = (int32_t)std::clamp<int64_t>(w, 0, 0xFFFFFF);
        for (int j = 0; j < 3; j++) v.cor[j] = (int16_t)(a[k].cor[j] ? a[k].cor[j] * 16 + 15 : 0);
        for (int j = 0; j < 2; j++) v.st[j] = (int16_t)a[k].st[j];
        ymin = std::min<int32_t>(ymin, v.y), ymax = std::max<int32_t>(ymax, v.y), xa = std::min<int32_t>(xa, v.x), xb = std::max<int32_t>(xb, v.x);
        if (w <= (int64_t)(e.um_ponto & 0x7FFF) << 9) perto = true;
        // Numa tira, os dois vértices do polígono anterior não ocupam lugar de novo.
        if (!cortado && a[k].onde >= 0) { p.v[k] = (uint16_t)a[k].onde; continue; }
        p.v[k] = (uint16_t)verts_.size();
        if (!cortado) lista[ordem[k]].onde = p.v[k];
        verts_.push_back(v);
    }
    if (xa == xb && ymin == ymax && !(e.atrib & 0x2000) && !perto) {
        verts_.resize(antes);
        for (int k = 0; k < 4; k++) if (lista[k].onde >= (int32_t)antes) lista[k].onde = -1;
        return;
    }
    p.ymin = (uint8_t)std::min(ymin, 192), p.ymax = (uint8_t)std::min(std::max(ymax, ymin + 1), 192);
    const uint32_t alfa = e.atrib >> 16 & 31, fmt = e.tex_param >> 26 & 7, modo = e.atrib >> 4 & 3;
    p.translucido = (alfa && alfa < 31) || ((fmt == 1 || fmt == 6) && (modo == 0 || modo == 2) && (e.controle & 1)) || modo == 3;
    if (modo == 3) p.sombra = (e.atrib >> 24 & 63) ? 2 : 1;
    pols_.push_back(p);
}

bool Geometria::vblank(Quadro3d& q) {
    if (!e.troca) return false;
    q.vertices.swap(verts_), verts_.clear();
    for (Vert4& v : e.lista) v.onde = -1;
    q.poligonos.swap(pols_), pols_.clear();
    q.por_w = e.por_w;
    const bool manual = e.manual;
    // Primeiro os opacos, de cima para baixo na tela; depois os translúcidos, na mesma ordem ou na do jogo.
    const auto chave = [&](const Poligono& p) { return (uint32_t)p.translucido << 16 | (p.translucido && manual ? 0u : (uint32_t)p.ymax << 8 | p.ymin); };
    std::stable_sort(q.poligonos.begin(), q.poligonos.end(), [&](const Poligono& a, const Poligono& b) { return chave(a) < chave(b); });
    uint16_t grupo = 0;
    bool mascara = false;
    for (Poligono& p : q.poligonos) {
        if (p.sombra == 1 && !mascara) grupo++;
        mascara = p.sombra == 1;
        p.grupo = grupo;
    }
    q.controle = e.controle, q.cor_fundo = e.cor_fundo, q.prof_fundo = e.prof_fundo, q.cor_nevoa = e.cor_nevoa, q.desl_nevoa = e.desl_nevoa, q.alfa_ref = e.alfa_ref;
    std::memcpy(q.borda, e.borda, sizeof q.borda), std::memcpy(q.toon, e.toon, sizeof q.toon), std::memcpy(q.nevoa, e.nevoa, sizeof q.nevoa);
    e.manual = e.param_troca & 1, e.por_w = e.param_troca >> 1 & 1;   // valem para o que vem agora
    e.troca = 0;
    std::vector<Item> fila;
    fila.swap(espera_);
    for (const Item& i : fila) comando(i.cmd, i.v);
    return true;
}

// ------------------------------------------------------------------ registradores
void Geometria::registrador(uint32_t o, uint32_t v, uint32_t m) {
    const auto poe = [&](uint32_t& r, uint32_t vale) { r = (r & ~(m & vale)) | (v & m & vale); };
    if (o == 0x60) {
        e.controle &= ~(v & m & 0x3000);
        poe(e.controle, 0x4FFF);
    } else if (o == 0x610) poe(e.um_ponto, 0x7FFF);
    else if (o == 0x340) poe(e.alfa_ref, 31);
    else if (o == 0x350) poe(e.cor_fundo, 0x3F1FFFFF);
    else if (o == 0x354) poe(e.prof_fundo, 0xFFFF7FFF);
    else if (o == 0x358) poe(e.cor_nevoa, 0x1F7FFF);
    else if (o == 0x35C) poe(e.desl_nevoa, 0x7FFF);
    else {
        uint8_t *d = nullptr;
        if (o >= 0x330 && o < 0x340) d = reinterpret_cast<uint8_t*>(e.borda) + (o - 0x330);
        else if (o >= 0x360 && o < 0x380) d = e.nevoa + (o - 0x360), v &= 0x7F7F7F7F;
        else if (o >= 0x380 && o < 0x3C0) d = reinterpret_cast<uint8_t*>(e.toon) + (o - 0x380);
        if (!d) return;
        uint32_t a;
        std::memcpy(&a, d, 4);
        a = (a & ~m) | (v & m);
        std::memcpy(d, &a, 4);
    }
}
void Geometria::esc_situacao(uint32_t v, uint32_t m) {
    if (v & m & 0x8000) e.situacao &= ~0x8000u, e.ponteiro_proj = e.ponteiro_tex = 0;
    e.situacao = (e.situacao & ~(m & 0xC0000000)) | (v & m & 0xC0000000);
}
uint32_t Geometria::ler(uint32_t o) const {
    if (o >= 0x640 && o < 0x680) { recalcular(); return (uint32_t)clip_.m[(o - 0x640) / 4]; }
    if (o >= 0x680 && o < 0x6A4) { const uint32_t k = (o - 0x680) / 4; return (uint32_t)e.vet.m[k / 3 * 4 + k % 3]; }
    if (o >= 0x620 && o < 0x630) return (uint32_t)e.resultado_pos[(o - 0x620) / 4];
    switch (o) {
        case 0x60: return e.controle;
        case 0x320: return 46;
        case 0x600: {
            const uint32_t n = e.troca ? (uint32_t)std::min<size_t>(espera_.size(), 256) : 0;
            return (e.situacao & 0xC0008002) | (e.ponteiro & 31) << 8 | e.ponteiro_proj << 13 | n << 16 | (uint32_t)(n < 128) << 25 | (uint32_t)!n << 26 | e.troca << 27;
        }
        case 0x604: return (uint32_t)pols_.size() | (uint32_t)verts_.size() << 16;
        case 0x630: return (uint32_t)(e.resultado_vet[0] & 0xFFFF) | (uint32_t)e.resultado_vet[1] << 16;
        case 0x634: return (uint32_t)e.resultado_vet[2] & 0xFFFF;
    }
    return 0;
}

// ------------------------------------------------------------------ estado salvo
namespace {
template <class T> void por(std::vector<uint8_t>& d, const T* p, size_t n) { const auto* b = reinterpret_cast<const uint8_t*>(p); d.insert(d.end(), b, b + n * sizeof(T)); }
template <class T> void por_lista(std::vector<uint8_t>& d, const std::vector<T>& v) { const uint32_t n = (uint32_t)v.size(); por(d, &n, 1), por(d, v.data(), v.size()); }
template <class T> bool tirar(const uint8_t*& p, const uint8_t* f, T* v, size_t n) {
    if ((size_t)(f - p) < n * sizeof(T)) return false;
    if (n) std::memcpy(static_cast<void*>(v), p, n * sizeof(T)), p += n * sizeof(T);
    return true;
}
template <class T> bool tirar_lista(const uint8_t*& p, const uint8_t* f, std::vector<T>& v, uint32_t max) {
    uint32_t n;
    if (!tirar(p, f, &n, 1) || n > max) return false;
    v.resize(n);
    return tirar(p, f, v.data(), n);
}
}  // namespace
void Geometria::guardar(std::vector<uint8_t>& d) const { por(d, &e, 1), por_lista(d, espera_), por_lista(d, verts_), por_lista(d, pols_); }
bool Geometria::repor(const uint8_t*& p, const uint8_t* f) {
    clip_velha_ = true;
    return tirar(p, f, &e, 1) && tirar_lista(p, f, espera_, 1u << 24) && tirar_lista(p, f, verts_, kMaxVert) && tirar_lista(p, f, pols_, kMaxPol);
}

void Geometria::guardar(std::vector<uint8_t>& d, const Quadro3d& q) {
    const uint32_t r[7] = {q.por_w, q.controle, q.cor_fundo, q.prof_fundo, q.cor_nevoa, q.desl_nevoa, q.alfa_ref};
    por_lista(d, q.vertices), por_lista(d, q.poligonos), por(d, r, 7), por(d, q.borda, 8), por(d, q.toon, 32), por(d, q.nevoa, 32);
}
bool Geometria::repor(const uint8_t*& p, const uint8_t* f, Quadro3d& q) {
    Quadro3d n;
    uint32_t r[7];
    if (!tirar_lista(p, f, n.vertices, kMaxVert) || !tirar_lista(p, f, n.poligonos, kMaxPol) || !tirar(p, f, r, 7) || !tirar(p, f, n.borda, 8) || !tirar(p, f, n.toon, 32) || !tirar(p, f, n.nevoa, 32)) return false;
    for (const Poligono& x : n.poligonos)
        for (int k = 0; k < std::min<int>(x.n, (int)std::size(x.v)); k++) if (x.v[k] >= n.vertices.size()) return false;
    n.por_w = r[0] != 0, n.controle = r[1], n.cor_fundo = r[2], n.prof_fundo = r[3], n.cor_nevoa = r[4], n.desl_nevoa = r[5], n.alfa_ref = r[6];
    q = std::move(n);
    return true;
}

}  // namespace rhemu::nds
