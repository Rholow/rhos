// RH-Emu — GS do PS2 (S6): GIF, registradores, transferências, tabela de cores e a tela.
#include "gs.hpp"
#include "gs_vetor.hpp"

#include <cstdio>

namespace rhemu::ps2 {

// ---------------------------------------------------------------- endereços
// Todos os formatos são permutações dos bits de x e y dentro da página de 8 KB (nos de 8 e 4 bits, com um "ou exclusivo").
uint32_t bits_gs(uint32_t psm) {
    switch (psm) {
        case PSMCT24: case PSMZ24: return 24;
        case PSMCT16: case PSMCT16S: case PSMZ16: case PSMZ16S: return 16;
        case PSMT8: case PSMT8H: return 8;
        case PSMT4: case PSMT4HL: case PSMT4HH: return 4;
        default: return 32;
    }
}
uint32_t endereco_gs(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    const uint32_t z = (psm & 0x30) == 0x30 ? 24 : 0;   // os formatos de profundidade trocam os blocos de lugar
    uint32_t pag, blo, col;                             // col em meios bytes
    switch (psm) {
        case PSMT8:
            pag = (y >> 6) * (bw >> 1) + (x >> 7);
            blo = (x >> 4 & 1) | (y >> 4 & 1) << 1 | (x >> 5 & 1) << 2 | (y >> 5 & 1) << 3 | (x >> 6 & 1) << 4;
            col = ((x & 1) << 2 | (x & 2) << 3 | ((x >> 2 ^ y >> 1 ^ y >> 2) & 1) << 5 | (x >> 3 & 1) << 1 | (y & 1) << 3 | (y >> 1 & 1) | (y >> 2 & 3) << 6) << 1;
            break;
        case PSMT4:
            pag = (y >> 7) * (bw >> 1) + (x >> 7);
            blo = (y >> 4 & 1) | (x >> 5 & 1) << 1 | (y >> 5 & 1) << 2 | (x >> 6 & 1) << 3 | (y >> 6 & 1) << 4;
            col = (x & 1) << 3 | (x & 2) << 4 | ((x >> 2 ^ y >> 1 ^ y >> 2) & 1) << 6 | (x >> 3 & 3) << 1 | (y & 1) << 4 | (y >> 1 & 1) | (y >> 2 & 3) << 7;
            break;
        case PSMCT16: case PSMCT16S: case PSMZ16: case PSMZ16S:
            pag = (y >> 6) * bw + (x >> 6);
            if ((psm & 0xF) == 2) blo = (y >> 3 & 1) | (x >> 4 & 1) << 1 | (y >> 4 & 1) << 2 | (x >> 5 & 1) << 3 | (y >> 5 & 1) << 4;
            else blo = (y >> 3 & 1) | (x >> 4 & 1) << 1 | (y >> 5 & 1) << 2 | (y >> 4 & 1) << 3 | (x >> 5 & 1) << 4;
            col = ((x & 1) << 1 | (x & 6) << 2 | (x >> 3 & 1) | (y & 1) << 2 | (y & 6) << 4) << 2;
            break;
        default:
            pag = (y >> 5) * bw + (x >> 6);
            blo = (x >> 3 & 1) | (y >> 3 & 1) << 1 | (x >> 4 & 1) << 2 | (y >> 4 & 1) << 3 | (x >> 5 & 1) << 4;
            col = ((x & 1) | (y & 1) << 1 | (x & 6) << 1 | (y & 6) << 3) << 3;
            if (psm == PSMT8H || psm == PSMT4HL) col += 6;
            else if (psm == PSMT4HH) col += 7;
    }
    return (((bp + (pag << 5)) << 9) + ((blo ^ z) << 9) + col) & (2 * kVram - 1);
}
const uint8_t forma_gs[64] = {9, 9, 2, 9, 9, 9, 9, 9, 9, 9, 3, 9, 9, 9, 9, 9, 9, 9, 9, 0, 1, 9, 9, 9, 9, 9, 9, 6, 9, 9, 9, 9,
                              9, 9, 9, 9, 6, 9, 9, 9, 9, 9, 9, 9, 7, 9, 9, 9, 8, 8, 4, 8, 8, 8, 8, 8, 8, 8, 5, 8, 8, 8, 8, 8};
const FormaGs* const formas_gs = [] {
    static FormaGs r[10];
    static const uint32_t psm[10] = {PSMT8, PSMT4, PSMCT16, PSMCT16S, PSMZ16, PSMZ16S, PSMT8H, PSMT4HH, PSMZ32, PSMCT32};
    for (int f = 0; f < 10; f++) {
        FormaGs& o = r[f];
        const uint32_t p = psm[f];
        o.meia = f < 2, o.alt = f == 1 ? 7 : f == 0 || (f >= 2 && f <= 5) ? 6 : 5;
        for (uint32_t x = 0; x < 2048; x++) {
            const uint32_t pag = f < 2 ? x >> 7 : x >> 6, resto = x & (f < 2 ? 127 : 63);
            o.x[0][x] = (pag << 14) + endereco_gs(p, 0, 2, resto, 0) - endereco_gs(p, 0, 2, 0, 0);
            // Nos de 8 e 4 bits um bit de x entra num "ou exclusivo" com dois de y: a segunda tabela é a da linha em que ele vira.
            o.x[1][x] = f < 2 ? (pag << 14) + endereco_gs(p, 0, 2, resto, 2) - endereco_gs(p, 0, 2, 0, 2) : o.x[0][x];
        }
        for (uint32_t y = 0; y < 1u << o.alt; y++) o.y[y] = endereco_gs(p, 0, 2, 0, y);
    }
    return r;
}();
namespace {
uint32_t ler_px(const uint8_t* m, uint32_t psm, uint32_t e) {
    uint32_t v;
    switch (bits_gs(psm)) {
        case 32: std::memcpy(&v, m + (e >> 1), 4); return v;
        case 24: std::memcpy(&v, m + (e >> 1), 4); return v & 0xFFFFFF;
        case 16: { uint16_t h; std::memcpy(&h, m + (e >> 1), 2); return h; }
        case 8: return m[e >> 1];
        default: return m[e >> 1] >> 4 * (e & 1) & 15;
    }
}
void esc_px(uint8_t* m, uint32_t psm, uint32_t e, uint32_t v) {
    uint8_t* p = m + (e >> 1);
    switch (bits_gs(psm)) {
        case 32: std::memcpy(p, &v, 4); break;
        case 24: std::memcpy(p, &v, 3); break;
        case 16: std::memcpy(p, &v, 2); break;
        case 8: *p = (uint8_t)v; break;
        default: *p = (uint8_t)(e & 1 ? (*p & 0x0F) | v << 4 : (*p & 0xF0) | (v & 15));
    }
}
// n pontos de uma linha, a partir de x, com vermelho e azul já trocados (XRGB, como a tela do app quer). O alfa fica em cima.
void linha_tela(const uint8_t* m, uint32_t psm, const LinhaGs& li, uint32_t x, uint32_t n, uint32_t* o) {
    using namespace v8;
    const uint32_t bits = bits_gs(psm), fim = x + n;
    const auto troca = [](auto v) { return (v & 0xFF00FF00) | (v & 0xFF) << 16 | (v >> 16 & 0xFF); };
    const auto um = [&] {
        uint32_t v = ler_px(m, psm, li.em(x++));
        if (bits == 16) v = abrir16_gs(v);
        else if (bits == 24) v |= 0x80000000u;
        *o++ = troca(v);
    };
    if (bits >= 24) {
        const U32 ou = u32(bits == 24 ? 0x80000000u : 0), e = u32(bits == 24 ? 0xFFFFFF : ~0u);
        while (x < fim && x & 7) um();
        for (; x + 8 <= fim; x += 8, o += 8) {
            U32 a, b;
            le32(m + (li.em(x) >> 1), a, b);
            poe(o, troca((a & e) | ou)), poe(o + 4, troca((b & e) | ou));
        }
    } else if (bits == 16) {
        while (x < fim && x & 15) um();
        for (; x + 16 <= fim; x += 16, o += 16) {   // o ponto x + 8 está na metade de cima da mesma palavra
            U32 q[2];
            le32(m + (li.em(x) >> 1), q[0], q[1]);
            for (int k = 0; k < 4; k++) {
                const U32 v = k & 2 ? q[k & 1] >> 16 : q[k & 1];
                poe(o + 4 * k, (v & 31) << 19 | (v & 0x3E0) << 6 | (v >> 7 & 0xF8) | (v & 0x8000) << 16);
            }
        }
    }
    while (x < fim) um();
}
// Uma linha de uma imagem que o jogo manda: n pontos seguidos.
template <int B>
void linha_imagem(uint8_t* m, const LinhaGs& li, uint32_t x, uint32_t n, const uint8_t* d) {
    uint32_t k = 0;
    if constexpr (B == 32)
        for (; k < n && ((x + k) & 7); k++) std::memcpy(m + (li.em(x + k) >> 1), d + 4 * k, 4);
    if constexpr (B == 32)
        for (; k + 8 <= n; k += 8) v8::esc32(m + (li.em(x + k) >> 1), v8::le<v8::U32>(d + 4 * k), v8::le<v8::U32>(d + 4 * k + 16));
    for (; k < n; k++) {
        const uint32_t e = li.em(x + k);
        if constexpr (B >= 8) std::memcpy(m + (e >> 1), d + (size_t)k * (B / 8), B / 8);
        else { uint8_t& q = m[e >> 1]; const uint32_t v = d[k >> 1] >> 4 * (k & 1) & 15; q = (uint8_t)(e & 1 ? (q & 0x0F) | v << 4 : (q & 0xF0) | v); }
    }
}
uint32_t campo(uint64_t v, int b, int n) { return (uint32_t)(v >> b) & ((1u << n) - 1); }
}  // namespace
void faixa_gs(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t y0, uint32_t y1, uint32_t largura, uint32_t& ini, uint32_t& n) {
    const uint32_t alt = psm == PSMT8 ? 6 : psm == PSMT4 ? 7 : bits_gs(psm) == 16 ? 6 : 5, por = psm == PSMT8 || psm == PSMT4 ? std::max(1u, bw >> 1) : std::max(1u, bw);
    const uint32_t cols = std::max(por, (largura >> (psm == PSMT8 || psm == PSMT4 ? 7 : 6)) + 1);
    ini = bp * 256 + (y0 >> alt) * por * 8192;
    n = std::min(kVram, ((y1 >> alt) - (y0 >> alt)) * por * 8192 + cols * 8192);
}
void escrever_imagem(uint8_t* m, ImagemGs& g, const uint8_t* d, uint32_t bytes) {
    const uint32_t bits = bits_gs(g.psm), L = g.l, A = g.a, x0 = g.x0;
    uint32_t resto = g.resto, tem = g.bits;
    LinhaGs li;
    const auto linha = [&] { li.por(g.psm, g.bp, g.bw, (g.y0 + g.ty) & 2047); };
    linha();
    for (uint32_t o = 0; o < bytes && g.ty < A;) {
        uint32_t v;
        // Os pontos inteiros desta linha que já chegaram, de uma vez.
        if (const uint32_t k = tem || bits == 24 ? 0 : std::min(L - g.tx, (bytes - o) * 8 / bits) & (bits == 4 ? ~1u : ~0u)) {
            const uint32_t x = x0 + g.tx;
            switch (bits) {
                case 32: linha_imagem<32>(m, li, x, k, d + o); break;
                case 16: linha_imagem<16>(m, li, x, k, d + o); break;
                case 8: linha_imagem<8>(m, li, x, k, d + o); break;
                default: linha_imagem<4>(m, li, x, k, d + o);
            }
            o += k * bits / 8;
            if ((g.tx += k) == L) g.tx = 0, g.ty++, linha();
            continue;
        }
        if (bits == 24) {
            while (tem < 24 && o < bytes) resto |= (uint32_t)d[o++] << tem, tem += 8;
            if (tem < 24) break;
            v = resto, resto = 0, tem = 0;
        } else if (bits == 32) {
            std::memcpy(&v, d + o, 4), o += 4;
        } else if (bits == 16) {
            v = d[o] | (uint32_t)d[o + 1] << 8, o += 2;
        } else if (bits == 8) {
            v = d[o++];
        } else if (tem) {
            v = resto, tem = 0;
        } else {
            v = d[o] & 15, resto = d[o++] >> 4, tem = 4;
        }
        esc_px(m, g.psm, li.em(x0 + g.tx), v);
        if (++g.tx == L) g.tx = 0, g.ty++, linha();
        if (bits == 4 && tem && o == bytes && g.ty < A) {   // o último meio byte deste pedaço
            esc_px(m, g.psm, li.em(x0 + g.tx), resto);
            tem = 0;
            if (++g.tx == L) g.tx = 0, g.ty++, linha();
        }
    }
    g.resto = bits == 24 ? resto : 0, g.bits = bits == 24 ? tem : 0;
}

// ---------------------------------------------------------------- primitiva pronta
typedef double Par __attribute__((vector_size(16)));   // dois atributos de cada vez (D-445): as mesmas contas, na mesma ordem
typedef float ParF __attribute__((vector_size(8)));
typedef int32_t ParI __attribute__((vector_size(8)));
bool preparar_gs(const EstadoGs& e, const VerticeGs* v, int tipo, PrimGs& p) {
    p = PrimGs{};
    p.tipo = tipo;
    const auto teto = [](int32_t c) { return (c + 15) >> 4; };
    const int n = tipo == 0 ? 1 : tipo == 3 ? 3 : 2;
    int32_t mx = v[0].x, Mx = mx, my = v[0].y, My = my;
    for (int k = 1; k < n; k++) mx = std::min(mx, v[k].x), Mx = std::max(Mx, v[k].x), my = std::min(my, v[k].y), My = std::max(My, v[k].y);
    if (tipo == 3 || tipo == 6) p.x0 = teto(mx), p.x1 = teto(Mx) - 1, p.y0 = teto(my), p.y1 = teto(My) - 1;
    else p.x0 = (mx + 8) >> 4, p.x1 = (Mx + 8) >> 4, p.y0 = (my + 8) >> 4, p.y1 = (My + 8) >> 4;
    p.x0 = std::max(p.x0, e.sx0), p.x1 = std::min(p.x1, e.sx1), p.y0 = std::max(p.y0, e.sy0), p.y1 = std::min(p.y1, e.sy1);
    if (p.x0 > p.x1 || p.y0 > p.y1) return false;
    const VerticeGs& u = v[n - 1];
    double dx1 = 0, dy1 = 0, dx2 = 0, dy2 = 0, inv = 0;
    const double ox = p.x0 - v[0].x / 16.0, oy = p.y0 - v[0].y / 16.0;
    if (tipo == 3) {
        const int64_t area = (int64_t)(v[1].x - v[0].x) * (v[2].y - v[0].y) - (int64_t)(v[2].x - v[0].x) * (v[1].y - v[0].y);
        if (!area) return false;
        dx1 = (v[1].x - v[0].x) / 16.0, dy1 = (v[1].y - v[0].y) / 16.0, dx2 = (v[2].x - v[0].x) / 16.0, dy2 = (v[2].y - v[0].y) / 16.0;
        inv = 256.0 / (double)area;
        for (int k = 0; k < 3; k++) {
            const VerticeGs& i = v[k];
            const VerticeGs& f = v[(k + 1) % 3];
            int64_t A = i.y - f.y, B = f.x - i.x;
            if (area < 0) A = -A, B = -B;
            const int64_t C = -(A * i.x + B * i.y);
            const bool borda = A > 0 || (A == 0 && B > 0);   // esquerda ou topo: o pixel em cima dela entra
            // 16*(A*x + B*y) + C >= (borda ? 0 : 1)
            const int64_t q = C - (borda ? 0 : 1);
            p.a[k] = (int32_t)A, p.b[k] = (int32_t)B, p.c[k] = (int32_t)(q >> 4);
        }
    }
    // Plano de um atributo: valor no canto (x0, y0) e as inclinações.
    const auto plano = [&](float (&s)[3], double a0, double a1, double a2) {
        double gx = 0, gy = 0;
        if (tipo == 3) {
            const double d1 = a1 - a0, d2 = a2 - a0;
            gx = (d1 * dy2 - d2 * dy1) * inv, gy = (d2 * dx1 - d1 * dx2) * inv;
        }
        s[0] = (float)(a0 + gx * ox + gy * oy), s[1] = (float)gx, s[2] = (float)gy;
    };
    const auto eixo = [&](float (&s)[3], double a0, double a1) {   // linha: ao longo do eixo maior
        const bool y = p.a[0];
        const double d = y ? (v[1].y - v[0].y) / 16.0 : (v[1].x - v[0].x) / 16.0, g = d != 0 ? (a1 - a0) / d : 0;
        s[0] = (float)(a0 + g * (y ? oy : ox)), s[1] = y ? 0.f : (float)g, s[2] = y ? (float)g : 0.f;
    };
    if (tipo == 1) {
        const int64_t lx = std::abs(v[1].x - v[0].x), ly = std::abs(v[1].y - v[0].y);
        p.a[0] = ly > lx;
        if (!lx && !ly) p.a[0] = 0;
        const double d = p.a[0] ? v[1].y - v[0].y : v[1].x - v[0].x;
        p.inc = d != 0 ? (float)((p.a[0] ? v[1].x - v[0].x : v[1].y - v[0].y) / d) : 0.f;
        p.ini = (float)((p.a[0] ? v[0].x : v[0].y) / 16.0 + (double)p.inc * (p.a[0] ? oy : ox));
    }
    // O mesmo, com dois atributos do triângulo juntos.
    const auto planos = [&](float (&s)[3], float (&t)[3], Par a0, Par a1, Par a2, ParF mais) {
        const Par d1 = a1 - a0, d2 = a2 - a0, gx = (d1 * dy2 - d2 * dy1) * inv, gy = (d2 * dx1 - d1 * dx2) * inv;
        const ParF v0 = __builtin_convertvector(a0 + gx * ox + gy * oy, ParF) + mais, vx = __builtin_convertvector(gx, ParF), vy = __builtin_convertvector(gy, ParF);
        s[0] = v0[0], s[1] = vx[0], s[2] = vy[0], t[0] = v0[1], t[1] = vx[1], t[2] = vy[1];
    };
    const bool liso = !(e.prim & 8);
    const auto cor = [&](float (&s)[3], int b) {
        const auto c = [&](int k) { return (double)(v[k].rgba >> b & 255); };
        const double f = u.rgba >> b & 255;
        if (liso || tipo == 0 || tipo == 6) s[0] = (float)f;
        else if (tipo == 1) eixo(s, c(0), c(1));
        else plano(s, c(0), c(1), c(2));
        s[0] += 1.f / 64;
    };
    if (tipo == 3 && !liso) {
        const auto c = [&](int k, int b) { return __builtin_convertvector((ParI{(int32_t)(v[k].rgba >> b & 255), (int32_t)(v[k].rgba >> (b + 8) & 255)}), Par); };
        planos(p.r, p.g, c(0, 0), c(1, 0), c(2, 0), ParF{1.f / 64, 1.f / 64}), planos(p.bl, p.al, c(0, 16), c(1, 16), c(2, 16), ParF{1.f / 64, 1.f / 64});
    } else {
        cor(p.r, 0), cor(p.g, 8), cor(p.bl, 16), cor(p.al, 24);
    }
    if (tipo == 6 || tipo == 0) p.fog[0] = (float)u.fog + 1.f / 64;
    else if (tipo == 1) eixo(p.fog, v[0].fog, v[1].fog), p.fog[0] += 1.f / 64;
    else if (!(e.prim & 16)) plano(p.fog, v[0].fog, v[1].fog, v[2].fog), p.fog[0] += 1.f / 64;   // com textura, vai junto do Q
    if (e.prim & 16) {
        // UV em texels inteiros; ST em texels depois de dividir por Q.
        const bool fst = e.prim & 256;
        const double L = 1u << std::min(e.tex0_lo >> 26 & 15, 10u), A = 1u << std::min((e.tex0_lo >> 30 | (e.tex0_hi & 3) << 2), 10u);
        double s[3], t[3], q[3];
        for (int k = 0; k < n; k++) {
            const float qq = tipo == 6 ? u.q : v[k].q;
            s[k] = fst ? (v[k].uv & 0x3FFF) / 16.0 : (double)v[k].s * L, t[k] = fst ? (v[k].uv >> 16 & 0x3FFF) / 16.0 : (double)v[k].t * A;
            q[k] = fst ? 1.0 : (double)qq;
            if (tipo == 6 && !fst && qq != 0) s[k] /= (double)qq, t[k] /= (double)qq, q[k] = 1;
        }
        if (tipo == 6) {
            // No retângulo, S anda só em x e T só em y.
            const double w = (v[1].x - v[0].x) / 16.0, h = (v[1].y - v[0].y) / 16.0, gx = w != 0 ? (s[1] - s[0]) / w : 0, gy = h != 0 ? (t[1] - t[0]) / h : 0;
            p.s[0] = (float)(s[0] + gx * ox), p.s[1] = (float)gx, p.t[0] = (float)(t[0] + gy * oy), p.t[2] = (float)gy, p.q[0] = 1.f;
            // O nível de detalhe usa o Q de verdade.
            p.sobra[0] = 0;
            std::memcpy(&p.sobra[0], &u.q, 4);
        } else if (tipo == 3) {
            planos(p.s, p.t, Par{s[0], t[0]}, Par{s[1], t[1]}, Par{s[2], t[2]}, ParF{-0.f, -0.f});   // -0 não muda nenhum número
            planos(p.fog, p.q, Par{(double)v[0].fog, q[0]}, Par{(double)v[1].fog, q[1]}, Par{(double)v[2].fog, q[2]}, ParF{1.f / 64, -0.f});
        } else if (tipo == 1) {
            eixo(p.s, s[0], s[1]), eixo(p.t, t[0], t[1]), eixo(p.q, q[0], q[1]);
        } else {
            p.s[0] = (float)s[0], p.t[0] = (float)t[0], p.q[0] = (float)q[0];
        }
    }
    if (tipo == 6 || tipo == 0) {
        p.z = u.z;
    } else {
        double gx = 0, gy = 0;
        const double z0 = v[0].z;
        if (tipo == 3) {
            const double d1 = (double)v[1].z - z0, d2 = (double)v[2].z - z0;
            gx = (d1 * dy2 - d2 * dy1) * inv, gy = (d2 * dx1 - d1 * dx2) * inv;
        } else {
            const bool y = p.a[0];
            const double d = y ? (v[1].y - v[0].y) / 16.0 : (v[1].x - v[0].x) / 16.0, g = d != 0 ? ((double)v[1].z - z0) / d : 0;
            (y ? gy : gx) = g;
        }
        const double z = std::clamp(z0 + gx * ox + gy * oy, 0.0, 4294967295.0), zi = std::floor(z);
        p.z = (uint32_t)zi;
        p.dz[0] = (float)(z0 + gx * ox + gy * oy - zi), p.dz[1] = (float)gx, p.dz[2] = (float)gy;
        if (p.dz[0] < 1.f && p.dz[0] >= 0) p.dz[0] += 1.f / 64;
    }
    return true;
}

// ---------------------------------------------------------------- começo
Gs::Gs() : des_(desenhista_software()) { reiniciar(); }
void Gs::trocar_desenhista(std::unique_ptr<Desenhista> d) {
    if (!d) return;
    std::memcpy(d->para_cpu(true, 0, kVram), des_->para_cpu(false, 0, kVram), kVram);
    des_ = std::move(d);
    paleta_suja_ = sujo_ = true;
}
void Gs::reiniciar() {
    std::memset(des_->para_cpu(true, 0, kVram), 0, kVram);
    for (Via& v : via_) v = {};
    std::memset(r_, 0, sizeof r_), std::memset(priv_, 0, sizeof priv_), std::memset(clut_, 0, sizeof clut_);
    r_[0x1A] = 1, r_[0x46] = 1;
    siglblid_ = 0, csr_ = 0, imr_ = 0xFF00;
    modo_ = 2, entrelaca_ = 1, por_quadro_ = 0;
    rgbaq_ = 0, s_ = t_ = 0, q_ = 1, nv_ = 0, sujo_ = paleta_suja_ = true, trans_ = 3, resto_bits_ = resto_ = 0, tx_ = ty_ = 0;
    cbp_[0] = cbp_[1] = ~0u;
    for (Alvo& v : alvos_) v = {};
}
void Gs::estado(Arq& a) {
    a.memoria(des_->para_cpu(a.lendo, 0, kVram), kVram);
    a.vs(via_, r_, priv_, clut_, siglblid_, csr_, imr_, linha_limpa_, modo_, entrelaca_, por_quadro_, rgbaq_, s_, t_, q_, fila_, nv_, cbp_);
    a.vs(tx_, ty_, resto_bits_, resto_, trans_);
    if (a.lendo) sujo_ = paleta_suja_ = true, nv_ = std::clamp(nv_, 0, 2), mexeu_ = true, alvo_visto_ = ~0u;
    if (a.lendo && ot) ot->pulo.esquecer();
}

// ---------------------------------------------------------------- GIF
uint32_t Gs::gif(int caminho, const uint8_t* d, uint32_t qwc, bool um_pacote) {
    Via& v = via_[caminho];
    uint32_t k = 0;
    while (k < qwc) {
        uint32_t w[4];
        std::memcpy(w, d + 16 * (size_t)k, 16);
        if (!v.laco) {
            k++;
            v.laco = w[0] & 0x7FFF, v.fim = w[0] >> 15 & 1;
            v.modo = w[1] >> 26 & 3, v.regs = w[1] >> 28 ? w[1] >> 28 : 16;
            v.desc = (uint64_t)w[3] << 32 | w[2], v.i = 0;
            q_ = 1.f;
            if (v.laco && (w[1] >> 14 & 1) && v.modo == 0) reg(0, w[1] >> 15 & 0x7FF);
            if (!v.laco && v.fim && um_pacote) return k;
            continue;
        }
        if (v.modo == 0) {
            while (v.laco && k < qwc) {
                std::memcpy(w, d + 16 * (size_t)k++, 16);
                empacotado((uint32_t)(v.desc >> 4 * v.i) & 15, w);
                if (++v.i == v.regs) v.i = 0, v.laco--;
            }
        } else if (v.modo == 1) {
            k++;
            for (int m = 0; m < 2 && v.laco; m++) {
                const uint32_t r = (uint32_t)(v.desc >> 4 * v.i) & 15;
                if (r != 14 && r != 15) reg(r, (uint64_t)w[2 * m + 1] << 32 | w[2 * m]);
                if (++v.i == v.regs) v.i = 0, v.laco--;
            }
        } else {
            const uint32_t n = std::min(v.laco, qwc - k);
            if (trans_ == 0) imagem(d + 16 * (size_t)k, n * 16);
            k += n, v.laco -= n;
        }
        if (!v.laco && v.fim && um_pacote) return k;
    }
    return k;
}
void Gs::empacotado(uint32_t r, const uint32_t* w) {
    switch (r) {
        case 1: rgbaq_ = (w[0] & 255) | (w[1] & 255) << 8 | (w[2] & 255) << 16 | (w[3] & 255) << 24; break;
        case 2:
            std::memcpy(&s_, &w[0], 4), std::memcpy(&t_, &w[1], 4), std::memcpy(&q_, &w[2], 4);
            r_[2] = (uint64_t)w[1] << 32 | w[0];
            break;
        case 3: r_[3] = (w[0] & 0x3FFF) | (w[1] & 0x3FFF) << 16; break;
        case 4: r_[0x0A] = (uint64_t)(w[3] >> 4 & 255) << 56; vertice(w[0] & 0xFFFF, w[1] & 0xFFFF, w[2] >> 4 & 0xFFFFFF, w[3] >> 4 & 255, !(w[3] >> 15 & 1)); break;
        case 5: vertice(w[0] & 0xFFFF, w[1] & 0xFFFF, w[2], (uint32_t)(r_[0x0A] >> 56), !(w[3] >> 15 & 1)); break;
        case 10: r_[0x0A] = (uint64_t)(w[3] >> 4 & 255) << 56; break;
        case 14: reg(w[2] & 255, (uint64_t)w[1] << 32 | w[0]); break;
        case 15: break;
        default: reg(r, (uint64_t)w[1] << 32 | w[0]);
    }
}
void Gs::reg(uint32_t r, uint64_t v) {
    if (r >= 0x80) return;
    switch (r) {
        case 0x01: rgbaq_ = (uint32_t)v; { const uint32_t q = (uint32_t)(v >> 32); std::memcpy(&q_, &q, 4); } return;
        case 0x02: { const uint32_t a = (uint32_t)v, b = (uint32_t)(v >> 32); std::memcpy(&s_, &a, 4), std::memcpy(&t_, &b, 4); } return;
        case 0x04: case 0x0C: r_[0x0A] = v & 0xFF00000000000000ull; vertice(v & 0xFFFF, v >> 16 & 0xFFFF, v >> 32 & 0xFFFFFF, (uint32_t)(v >> 56), r == 4); return;
        case 0x05: case 0x0D: vertice(v & 0xFFFF, v >> 16 & 0xFFFF, (uint32_t)(v >> 32), (uint32_t)(r_[0x0A] >> 56), r == 5); return;
        case 0x03: case 0x0A: r_[r] = v; return;
        case 0x16: case 0x17: {   // TEX2: só o formato e a tabela de cores
            const uint64_t m = 0x3Full << 20 | 0x7FFFFFFull << 37;
            r = r - 0x16 + 6, v = (r_[r] & ~m) | (v & m);
            [[fallthrough]];
        }
        case 0x06: case 0x07:
            carregar_paleta(v);
            r_[r] = v, sujo_ = true;
            return;
        case 0x54: {
            uint8_t b[8];
            std::memcpy(b, &v, 8);
            if (trans_ == 0) imagem(b, 8);
            return;
        }
        case 0x53:
            copias++;
            r_[r] = v, trans_ = v & 3, tx_ = ty_ = 0, resto_bits_ = resto_ = 0;
            if (trans_ == 2) copiar(), trans_ = 3;
            return;
        case 0x60: {
            const uint32_t m = (uint32_t)(v >> 32), n = (uint32_t)siglblid_;
            siglblid_ = (siglblid_ & ~0xFFFFFFFFull) | (n & ~m) | ((uint32_t)v & m);
            csr_ |= 1;
            if (!(imr_ & 0x100) && interrupcao) interrupcao();
            return;
        }
        case 0x61:
            csr_ |= 2;
            if (!(imr_ & 0x200) && interrupcao) interrupcao();
            return;
        case 0x62: {
            const uint32_t m = (uint32_t)(v >> 32), n = (uint32_t)(siglblid_ >> 32);
            siglblid_ = (siglblid_ & 0xFFFFFFFFull) | (uint64_t)((n & ~m) | ((uint32_t)v & m)) << 32;
            return;
        }
        case 0x00: nv_ = 0; [[fallthrough]];
        default:
            if (r_[r] != v) sujo_ = true;
            if (r == 0x3B) paleta_suja_ = true;
            r_[r] = v;
    }
}

// ---------------------------------------------------------------- vértices
const EstadoGs& Gs::estado_atual() {
    if (!sujo_ && !paleta_suja_) return est_;
    const uint32_t prim = (r_[0x1A] & 1) ? (uint32_t)r_[0] & 0x7FF : ((uint32_t)r_[0] & 7) | ((uint32_t)r_[0x1B] & 0x7F8), c = prim >> 9 & 1;
    EstadoGs& e = est_;
    e = {};
    const uint64_t frame = r_[0x4C + c], zbuf = r_[0x4E + c], tex0 = r_[6 + c], tex1 = r_[0x14 + c], clamp = r_[8 + c], alpha = r_[0x42 + c], sc = r_[0x40 + c];
    e.fbp = campo(frame, 0, 9) << 5, e.fbw = campo(frame, 16, 6), e.fpsm = campo(frame, 24, 6), e.fbmsk = (uint32_t)(frame >> 32);
    e.zbp = campo(zbuf, 0, 9) << 5, e.zpsm = campo(zbuf, 24, 4) | 0x30, e.zmsk = campo(zbuf, 32, 1), e.prim = prim;
    e.test_lo = (uint32_t)r_[0x47 + c], e.alpha_lo = (uint32_t)alpha, e.fix = (uint32_t)(alpha >> 32) & 255, e.pabe = r_[0x49] & 1;
    e.fba = r_[0x4A + c] & 1, e.colclamp = r_[0x46] & 1, e.dthe = r_[0x45] & 1, e.fogcol = (uint32_t)r_[0x3D];
    if (e.fpsm & 0x30) e.fpsm &= 0x3F;
    e.dimx_lo = (uint32_t)r_[0x44], e.dimx_hi = (uint32_t)(r_[0x44] >> 32);
    e.sx0 = (int32_t)campo(sc, 0, 11), e.sx1 = (int32_t)campo(sc, 16, 11), e.sy0 = (int32_t)campo(sc, 32, 11), e.sy1 = (int32_t)campo(sc, 48, 11);
    if (e.fbw) e.sx1 = std::min(e.sx1, (int32_t)e.fbw * 64 - 1);
    if (prim & 16) {
        e.tex0_lo = (uint32_t)tex0, e.tex0_hi = (uint32_t)(tex0 >> 32), e.tex1_lo = (uint32_t)tex1, e.tex1_k = (uint32_t)(tex1 >> 32) & 0xFFF;
        e.clamp_lo = (uint32_t)clamp, e.clamp_hi = (uint32_t)(clamp >> 32);
        e.texa_lo = (uint32_t)r_[0x3B] & 0x80FF, e.texa_hi = (uint32_t)(r_[0x3B] >> 32) & 255;
        const uint32_t bits = bits_gs(campo(tex0, 20, 6));
        if (tex1 >> 9 & 1) {   // endereços dos níveis menores logo depois do primeiro
            uint32_t bp = campo(tex0, 0, 14), bw = campo(tex0, 14, 6), l = 1u << campo(tex0, 26, 4), a = 1u << campo(tex0, 30, 4);
            uint64_t m = 0;
            for (int k = 0; k < 3; k++) {
                bp += std::max(1u, l * a * bits / 2048), bw = std::max(1u, bw >> 1), l >>= 1, a >>= 1;
                m |= ((uint64_t)(bp & 0x3FFF) | (uint64_t)bw << 14) << 20 * k;
            }
            e.mip[0] = (uint32_t)m, e.mip[1] = (uint32_t)(m >> 32);
        } else {
            e.mip[0] = (uint32_t)r_[0x34 + c], e.mip[1] = (uint32_t)(r_[0x34 + c] >> 32);
        }
        e.mip[2] = (uint32_t)r_[0x36 + c], e.mip[3] = (uint32_t)(r_[0x36 + c] >> 32);
        if (bits <= 8) {
            if (paleta_suja_) {
                const uint32_t cpsm = campo(tex0, 51, 4), csa = campo(tex0, 56, 5) * 16;
                const uint32_t ta0 = e.texa_lo & 255, ta1 = e.texa_hi, aem = e.texa_lo >> 15 & 1;
                for (uint32_t k = 0; k < 256; k++) {
                    if (cpsm == 0) {
                        const uint32_t i = (k + csa) & 255;
                        cores_[k] = clut_[i] | (uint32_t)clut_[i + 256] << 16;
                    } else {
                        const uint32_t v = clut_[(k + csa) & 511], cor = abrir16_gs(v) & 0xFFFFFF;
                        cores_[k] = cor | (v >> 15 ? ta1 : aem && !(v & 0x7FFF) ? 0 : ta0) << 24;
                    }
                }
                paleta_idx_ = des_->paleta(cores_);
                paleta_suja_ = false;
            }
            e.paleta = paleta_idx_;
        }
    }
    sujo_ = false;
    if (ot && ot->repetidos) {
        const auto toca = [&](uint32_t psm, uint32_t bp) { return toca_a_tela(psm, bp, e.fbw, (uint32_t)std::max(e.sy0, 0), (uint32_t)std::clamp(e.sy1, 0, 2047), (uint32_t)std::max(e.sx1 + 1, 1)); };
        toca_ = toca(e.fpsm, e.fbp) || (!e.zmsk && toca(e.zpsm, e.zbp));
    } else toca_ = true;
    if (e.fbw && e.fbmsk != ~0u && !(e.fpsm & 0x30)) {
        Alvo* v = &alvos_[0];
        for (Alvo& k : alvos_) {
            if (k.vez && k.bp == e.fbp && k.psm == e.fpsm && k.bw == e.fbw) { v = &k; break; }
            if (k.vez < v->vez) v = &k;
        }
        if (!v->vez || v->bp != e.fbp || v->psm != e.fpsm || v->bw != e.fbw) *v = {e.fbp, e.fbw, e.fpsm, 0, 0, 0};
        v->l = std::clamp(e.sx1 + 1, v->l, (int)e.fbw * 64), v->a = std::max(v->a, std::min(e.sy1 + 1, 1080)), v->vez = ++vez_;
    }
    return e;
}
void Gs::vertice(uint32_t x, uint32_t y, uint32_t z, uint32_t fog, bool desenha) {
    const uint32_t tipo = (uint32_t)r_[0] & 7;
    static const int precisa[8] = {1, 2, 2, 3, 3, 3, 2, 99};
    const uint32_t c = ((r_[0x1A] & 1) ? r_[0] : r_[0x1B]) >> 9 & 1;
    const uint64_t of = r_[0x18 + c];
    if (nv_ >= 3) nv_ = 2;
    VerticeGs& v = fila_[nv_++];
    v.x = (int32_t)x - (int32_t)campo(of, 0, 16), v.y = (int32_t)y - (int32_t)campo(of, 32, 16);
    v.z = z, v.rgba = rgbaq_, v.s = s_, v.t = t_, v.q = q_, v.uv = (uint32_t)r_[3], v.fog = fog;
    if (nv_ < precisa[tipo]) return;
    if (tipo == 7) { nv_ = 0; return; }
    if (desenha) {
        primitivas++;
        const EstadoGs& e = estado_atual();
        if (toca_) mexeu_ = true;
        if (e.fbw && !(ot && fica_de_fora(e))) des_->primitiva(e, fila_, tipo == 2 ? 1 : tipo == 4 || tipo == 5 ? 3 : (int)tipo);
    }
    switch (tipo) {
        case 2: fila_[0] = fila_[1], nv_ = 1; break;
        case 4: fila_[0] = fila_[1], fila_[1] = fila_[2], nv_ = 2; break;
        case 5: fila_[1] = fila_[2], nv_ = 2; break;
        default: nv_ = 0;
    }
}

// ---------------------------------------------------------------- tabela de cores
void Gs::carregar_paleta(uint64_t v) {
    const uint32_t psm = campo(v, 20, 6), cbp = campo(v, 37, 14), cpsm = campo(v, 51, 4), csm = campo(v, 55, 1), csa = campo(v, 56, 5) * 16, cld = campo(v, 61, 3);
    paleta_suja_ = true;
    bool vai = false;
    switch (cld) {
        case 1: vai = true; break;
        case 2: vai = true, cbp_[0] = cbp; break;
        case 3: vai = true, cbp_[1] = cbp; break;
        case 4: vai = cbp_[0] != cbp, cbp_[0] = cbp; break;
        case 5: vai = cbp_[1] != cbp, cbp_[1] = cbp; break;
        default: break;
    }
    const uint32_t bits = bits_gs(psm), n = bits == 8 ? 256 : 16;
    if (!vai || bits > 8) return;
    const uint64_t tc = r_[0x1C];
    const uint32_t bw = csm ? campo(tc, 0, 6) : 1;
    uint32_t ini, tam;
    faixa_gs(cpsm, cbp, bw, 0, csm ? campo(tc, 12, 10) : 16, 64, ini, tam);
    const uint8_t* m = des_->para_cpu(false, ini, tam);
    for (uint32_t k = 0; k < n; k++) {
        uint32_t x, y;
        if (csm) x = campo(tc, 6, 6) * 16 + k, y = campo(tc, 12, 10);
        else if (n == 256) x = (k & 7) | (k >> 4 & 1) << 3, y = (k >> 5) << 1 | (k >> 3 & 1);
        else x = k & 7, y = k >> 3;
        const uint32_t c = ler_px(m, cpsm, endereco_gs(cpsm, cbp, bw, x, y));
        if (cpsm == 0) clut_[(k + csa) & 255] = (uint16_t)c, clut_[((k + csa) & 255) + 256] = (uint16_t)(c >> 16);
        else clut_[(k + csa) & 511] = (uint16_t)c;
    }
}

// ---------------------------------------------------------------- transferências
void Gs::imagem(const uint8_t* d, uint32_t bytes) {
    const uint64_t b = r_[0x50], pos = r_[0x51], tam = r_[0x52];
    const uint32_t bp = campo(b, 32, 14), bw = campo(b, 48, 6), psm = campo(b, 56, 6), x0 = campo(pos, 32, 11), y0 = campo(pos, 48, 11), L = campo(tam, 0, 12), A = campo(tam, 32, 12);
    if (!L || ty_ >= A) return;
    const uint32_t bits = bits_gs(psm);
    uint32_t ini, n;
    faixa_gs(psm, bp, bw, (y0 + ty_) & 2047, std::min((y0 + ty_ + bytes * 8 / bits / L + 1) & 4095, 2047u), x0 + L, ini, n);
    ImagemGs i{bp, bw, psm, x0, y0, L, A, tx_, ty_, resto_, resto_bits_};
    if (ot && !(tx_ | ty_)) chegou_imagem(bp, L, A);
    if (!mexeu_) mexeu_ = toca_a_tela(psm, bp, bw, (y0 + ty_) & 2047, std::min((y0 + ty_ + bytes * 8 / bits / L + 1) & 4095, 2047u), x0 + L);
    des_->imagem(i, d, bytes, ini, n);
    tx_ = i.tx, ty_ = i.ty, resto_ = i.resto, resto_bits_ = i.bits;
    if (ty_ >= A) trans_ = 3;
}
void Gs::copiar() {
    const uint64_t b = r_[0x50], pos = r_[0x51], tam = r_[0x52];
    const uint32_t sp = campo(b, 0, 14), sw = campo(b, 16, 6), sf = campo(b, 24, 6), dp = campo(b, 32, 14), dw = campo(b, 48, 6), df = campo(b, 56, 6);
    const uint32_t sx = campo(pos, 0, 11), sy = campo(pos, 16, 11), dx = campo(pos, 32, 11), dy = campo(pos, 48, 11), dir = campo(pos, 59, 2), L = campo(tam, 0, 12), A = campo(tam, 32, 12);
    if (!L || !A) return;
    uint32_t ini, n, ini2, n2;
    faixa_gs(sf, sp, sw, sy, std::min(sy + A, 2047u), sx + L, ini, n);
    faixa_gs(df, dp, dw, dy, std::min(dy + A, 2047u), dx + L, ini2, n2);
    if (ot) chegou_imagem(dp, L, A);
    if (!mexeu_) mexeu_ = toca_a_tela(df, dp, dw, dy, std::min(dy + A, 2047u), dx + L);
    if (des_->copia_desenhando() && sf == df && bits_gs(sf) >= 16 && !dir && sw && dw && sx + L <= 1024 && sy + A <= 1024 && dx + L <= 2048 && dy + A <= 2048 && (ini + n <= ini2 || ini2 + n2 <= ini)) {
        // Um retângulo com a própria memória de textura, texel por texel: a placa faz na ordem, sem ninguém esperar.
        EstadoGs e{};
        e.fbp = dp, e.fbw = dw, e.fpsm = sf, e.zpsm = PSMZ32, e.zmsk = 1, e.prim = 16 | 256, e.test_lo = 3u << 16, e.colclamp = 1;
        e.tex0_lo = sp | sw << 14 | sf << 20 | 10u << 26 | 10u << 30, e.tex0_hi = 10u >> 2 | 1u << 2 | 1u << 3, e.texa_hi = 0x80;
        e.sx1 = e.sy1 = 2047;
        VerticeGs v[2] = {};
        v[0].x = (int32_t)dx * 16, v[0].y = (int32_t)dy * 16, v[1].x = (int32_t)(dx + L) * 16, v[1].y = (int32_t)(dy + A) * 16;
        v[0].uv = (sx * 16 + 8) | (sy * 16 + 8) << 16, v[1].uv = ((sx + L) * 16 + 8) | ((sy + A) * 16 + 8) << 16;
        v[0].q = v[1].q = 1;
        des_->primitiva(e, v, 6);
        return;
    }
    des_->para_cpu(false, ini, n);
    uint8_t* m = des_->para_cpu(true, ini2, n2);
    for (uint32_t j = 0; j < A; j++)
        for (uint32_t i = 0; i < L; i++) {
            const uint32_t x = dir & 2 ? L - 1 - i : i, y = dir & 1 ? A - 1 - j : j;
            esc_px(m, df, endereco_gs(df, dp, dw, (dx + x) & 2047, (dy + y) & 2047), ler_px(m, sf, endereco_gs(sf, sp, sw, (sx + x) & 2047, (sy + y) & 2047)));
        }
}
void Gs::descarregar(uint8_t* d, uint32_t qwc) {
    const uint64_t b = r_[0x50], pos = r_[0x51], tam = r_[0x52];
    const uint32_t bp = campo(b, 0, 14), bw = campo(b, 16, 6), psm = campo(b, 24, 6), x0 = campo(pos, 0, 11), y0 = campo(pos, 16, 11), L = campo(tam, 0, 12), A = campo(tam, 32, 12), bits = bits_gs(psm);
    std::memset(d, 0, (size_t)qwc * 16);
    if (trans_ != 1 || !L) return;
    const uint8_t* m;
    if (ot && ot->leituras) {
        uint32_t ini, n;
        faixa_gs(psm, bp, bw, y0 & 2047, std::min((y0 & 2047) + A, 2047u), x0 + L, ini, n);
        m = des_->sem_esperar(ini, n);
    } else m = des_->para_cpu(false, 0, kVram);
    const size_t total = (size_t)qwc * 128;
    for (size_t o = 0; o + bits <= total && ty_ < A; o += bits) {
        const uint32_t v = ler_px(m, psm, endereco_gs(psm, bp, bw, (x0 + tx_) & 2047, (y0 + ty_) & 2047));
        if (bits == 4) d[o >> 3] |= (uint8_t)(v << (o & 4));
        else std::memcpy(d + (o >> 3), &v, bits / 8);
        if (++tx_ == L) tx_ = 0, ty_++;
    }
    if (ty_ >= A) trans_ = 3;
}

// ---------------------------------------------------------------- registradores do EE e a tela
uint32_t Gs::ler_priv(uint32_t a) {
    const bool alto = a & 4;
    if ((a & 0x1FF8) == 0x1000 && linha && linha() != linha_limpa_) csr_ |= 4;   // HSINT: passou uma linha desde que o jogo o limpou
    switch (a & 0x1FF8) {
        case 0x1000: return alto ? 0 : (csr_ & 0x3F) | 1u << 14 | (csr_ & 0x3000) | 0x551B0000u;
        case 0x1010: return alto ? 0 : imr_;
        case 0x1080: return (uint32_t)(siglblid_ >> (alto ? 32 : 0));
        default: return a < 0x100 ? (uint32_t)(priv_[a >> 4] >> (alto ? 32 : 0)) : 0;
    }
}
void Gs::esc_priv(uint32_t a, uint32_t v) {
    const bool alto = a & 4;
    const auto por = [&](uint64_t& r) { r = alto ? (r & 0xFFFFFFFFull) | (uint64_t)v << 32 : (r & ~0xFFFFFFFFull) | v; };
    switch (a & 0x1FF8) {
        case 0x1000:
            if (alto) return;
            csr_ &= ~(v & 0x1F);
            if (v & 4 && linha) linha_limpa_ = linha();
            if (v >> 9 & 1) {   // reiniciar
                for (Via& k : via_) k = {};
                csr_ &= 0x3000, imr_ = 0xFF00, nv_ = 0, trans_ = 3;
                std::memset(priv_, 0, 16);
            }
            return;
        case 0x1010: if (!alto) imr_ = v & 0xFF00; return;
        case 0x1080: por(siglblid_); return;
        case 0x1040: return;
        default: if (a < 0x100) por(priv_[a >> 4]);
    }
}
// ---------------------------------------------------------------- Prompt O: o pulo, os efeitos e a tela repetida
bool Gs::troca_a_tela(uint32_t a, uint32_t v) const {
    if (!ot || !(ot->pulo.ligado() || ot->repetidos) || ((a & 0x1FF8) != 0x70 && (a & 0x1FF8) != 0x90)) return false;
    const uint64_t r = priv_[a >> 4 & 31];
    return a & 4 ? (uint32_t)(r >> 32) != v : (uint32_t)r != v;
}
bool Gs::toca_a_tela(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t y0, uint32_t y1, uint32_t larg) const {
    uint32_t ini, n;
    faixa_gs(psm, bp, std::max(bw, 1u), y0, std::max(y0, y1), larg, ini, n);
    for (int k = 0; k < 2; k++) {
        const uint64_t fb = priv_[7 + 2 * k], d = priv_[8 + 2 * k];
        if (!(priv_[0] >> k & 1) || !d) continue;
        uint32_t i2, n2;
        const uint32_t dby = campo(fb, 43, 11);
        faixa_gs(campo(fb, 15, 5), campo(fb, 0, 9) << 5, std::max(campo(fb, 9, 6), 1u), dby, std::min(dby + campo(d, 44, 11) + 1, 2047u), campo(fb, 32, 11) + 1024, i2, n2);
        // As faixas podem passar do fim da memória e voltar.
        if (((i2 - ini) & (kVram - 1)) < n || ((ini - i2) & (kVram - 1)) < n2) return true;
    }
    return false;
}
void Gs::chegou_imagem(uint32_t bp, uint32_t l, uint32_t a) {
    if (ot->pulo.ligado()) ot->pulo.escreveu(bp, std::min(l * a / 70u, PuloTrocas::kInteira));   // 640x448 = 4096
}
// D-476: o alvo é uma tela (ou a tela de trabalho) de um quadro que não vai ser pintado. D-478: é bem mais estreito que a tela e os
// efeitos estão desligados.
bool Gs::fica_de_fora(const EstadoGs& e) {
    PuloTrocas& p = ot->pulo;
    if (!p.ligado() && !ot->efeitos) return false;
    const uint32_t alvo = e.fbp | e.fbw << 16;
    if (alvo == alvo_visto_ && !p.na_virada()) return de_fora_;
    alvo_visto_ = alvo;
    const uint32_t larg = std::max(priv_[0] & 1 ? campo(priv_[7], 9, 6) : 0, priv_[0] & 2 ? campo(priv_[9], 9, 6) : 0);
    if (p.achar([&](uint32_t t) { return t == e.fbp; }) != PuloTrocas::kFora) de_fora_ = !p.pinta(e.fbp);
    else if (e.fbw * 4 >= larg * 3) de_fora_ = larg && !p.grande(e.fbp);
    else de_fora_ = ot->efeitos;
    return de_fora_;
}
bool Gs::pulou_tela() {
    if (!ot || (!ot->pulo.ligado() && !ot->efeitos)) return false;
    alvo_visto_ = ~0u;
    bool vale = true;
    for (int k = 0, n = 0; k < 2; k++) {
        if (!(priv_[0] >> k & 1) || !priv_[8 + 2 * k]) continue;
        const uint32_t bp = campo(priv_[7 + 2 * k], 0, 9) << 5;
        ot->pulo.mostra(bp);
        if (!n++) vale = ot->pulo.vale(bp);
    }
    return !vale;
}
bool Gs::tela_igual() {
    const uint64_t v[10] = {priv_[0], priv_[2], priv_[7], priv_[8], priv_[9], priv_[10], priv_[14], modo_, 1, 0};   // o 1: o primeiro quadro nunca é igual
    const bool igual = ot && ot->repetidos && !mexeu_ && !std::memcmp(v, tela_antes_, sizeof v);
    std::memcpy(tela_antes_, v, sizeof v);
    mexeu_ = false;
    return igual;
}
void Gs::vsync(bool c) {
    csr_ = (csr_ & ~0x3000u) | 8 | (c ? 0x3000 : 0);
    if (!(imr_ & 0x800) && interrupcao) interrupcao();
    des_->fim_do_quadro();
}
std::string Gs::descrever() const {
    char b[320];
    std::snprintf(b, sizeof b, "Tela: %s, modo %u, PMODE %llx, SMODE2 %llx, DISPFB %llx %llx, DISPLAY %llx %llx, fundo %llx; %llu primitivas até agora",
                  (priv_[0] & 1 && priv_[8]) || (priv_[0] & 2 && priv_[10]) ? "ligada" : "DESLIGADA pelo jogo", (unsigned)modo_, (unsigned long long)priv_[0], (unsigned long long)priv_[2],
                  (unsigned long long)priv_[7], (unsigned long long)priv_[9], (unsigned long long)priv_[8], (unsigned long long)priv_[10], (unsigned long long)priv_[14], (unsigned long long)primitivas);
    return b;
}
bool Gs::tela_do_desenho(TelaGs& t) {
    int maior = 0;
    for (const Alvo& v : alvos_) maior = std::max(maior, v.l * v.a);
    std::vector<const Alvo*> ordem;
    for (const Alvo& v : alvos_) if (v.vez && v.l >= 128 && v.a >= 64) ordem.push_back(&v);
    // Primeiro os do tamanho da tela, do mais novo para o mais velho; sombras e brilhos, menores, só se não houver outro.
    std::sort(ordem.begin(), ordem.end(), [&](const Alvo* x, const Alvo* y) {
        const bool gx = x->l * x->a * 2 >= maior, gy = y->l * y->a * 2 >= maior;
        return gx != gy ? gx : x->vez > y->vez;
    });
    for (const Alvo* v : ordem) {
        uint32_t ini, n;
        faixa_gs(v->psm, v->bp, v->bw, 0, (uint32_t)v->a, (uint32_t)v->l, ini, n);
        const uint8_t* m = des_->para_cpu(false, ini, n);
        t.largura = (uint32_t)v->l, t.altura = (uint32_t)v->a, t.pixels.resize((size_t)v->l * (size_t)v->a);
        for (int y = 0; y < v->a; y++) {
            LinhaGs li;
            li.por(v->psm, v->bp, v->bw, (uint32_t)y);
            uint32_t* o = &t.pixels[(size_t)y * (size_t)v->l];
            linha_tela(m, v->psm, li, 0, (uint32_t)v->l, o);
            for (int x = 0; x < v->l; x++) o[x] &= 0xFFFFFF;
        }
        if (!t.preta()) return true;
    }
    return false;
}
void Gs::tela(TelaGs& t) {
    const uint32_t pmode = (uint32_t)priv_[0], sm2 = (uint32_t)priv_[2];
    struct Circ { bool on; uint32_t bp, bw, psm, dbx, dby; int x, y, l, a; } c[2];
    int x0 = 1 << 20, y0 = 1 << 20, x1 = -1, y1 = -1;
    const bool quadro = (sm2 & 3) == 3;   // entrelaçado lendo a imagem inteira em cada campo
    for (int k = 0; k < 2; k++) {
        const uint64_t fb = priv_[7 + 2 * k], d = priv_[8 + 2 * k];
        Circ& q = c[k];
        const uint32_t mh = campo(d, 23, 4) + 1, mv = campo(d, 27, 2) + 1;
        q = {(pmode >> k & 1) && d != 0, campo(fb, 0, 9) << 5, campo(fb, 9, 6), campo(fb, 15, 5), campo(fb, 32, 11), campo(fb, 43, 11),
             (int)(campo(d, 0, 12) / mh), (int)(campo(d, 12, 11) / mv), (int)((campo(d, 32, 12) + 1) / mh), (int)((campo(d, 44, 11) + 1) / mv)};
        if (quadro) q.a /= 2, q.y /= 2;
        if (!q.on || q.l <= 0 || q.a <= 0) { q.on = false; continue; }
        x0 = std::min(x0, q.x), y0 = std::min(y0, q.y), x1 = std::max(x1, q.x + q.l), y1 = std::max(y1, q.y + q.a);
    }
    t.ligada = x1 > x0;
    if (!t.ligada) {
        t.largura = 640, t.altura = 448;
        t.pixels.assign(640 * 448, 0);
        return;
    }
    // Um deslocamento de um pixel entre os circuitos é o filtro contra tremor dos jogos: na imagem inteira, só borra.
    if (c[0].on && c[1].on && std::abs(c[0].y - c[1].y) <= 1 && c[0].bp == c[1].bp) c[0].y = c[1].y = y0 = std::min(c[0].y, c[1].y), y1 = y0 + std::max(c[0].a, c[1].a);
    t.largura = (uint32_t)std::min(x1 - x0, 1920), t.altura = (uint32_t)std::min(y1 - y0, 1080);
    const uint32_t fundo = ((uint32_t)priv_[14] & 0xFF00) | ((uint32_t)priv_[14] & 255) << 16 | ((uint32_t)priv_[14] >> 16 & 255);   // aqui tudo já é XRGB8888, a tela do app
    t.pixels.assign((size_t)t.largura * t.altura, fundo);
    // Só o pedaço que aparece: o resto fica na placa.
    const uint8_t* m = nullptr;
    for (const Circ& q : c) {
        if (!q.on) continue;
        uint32_t ini, n;
        faixa_gs(q.psm, q.bp, q.bw, q.dby & 2047, std::min(q.dby + (uint32_t)q.a, 2047u), q.dbx + (uint32_t)q.l, ini, n);
        m = des_->para_cpu(false, ini, n);
    }
    const uint32_t alp = pmode >> 8 & 255;
    const bool usa_alp = pmode >> 5 & 1, sem2 = pmode >> 7 & 1;
    for (int k = 1; k >= 0; k--) {
        const Circ& q = c[k];
        if (!q.on || (k == 1 && sem2 && c[0].on)) continue;
        for (int y = 0; y < q.a; y++) {
            const int dy = q.y - y0 + y;
            if (dy < 0 || dy >= (int)t.altura) continue;
            uint32_t* o = &t.pixels[(size_t)dy * t.largura];
            LinhaGs li;
            li.por(q.psm, q.bp, q.bw, (q.dby + (uint32_t)y) & 2047);
            const int de = std::max(0, x0 - q.x), ate = std::min(q.l, (int)t.largura - (q.x - x0));
            if (de >= ate) continue;
            o += q.x - x0 + de;
            const int n = ate - de;
            if (k == 0 && (c[1].on || sem2)) {
                uint32_t b[1920];
                linha_tela(m, q.psm, li, q.dbx + (uint32_t)de, (uint32_t)n, b);
                for (int x = 0; x < n; x++) {
                    const uint32_t v = b[x], a = usa_alp ? alp : std::min(255u, (v >> 24) * 2);
                    uint32_t r = 0;
                    for (int s = 0; s < 24; s += 8) r |= ((v >> s & 255) * a + (o[x] >> s & 255) * (255 - a)) / 255 << s;
                    o[x] = r;
                }
            } else {
                linha_tela(m, q.psm, li, q.dbx + (uint32_t)de, (uint32_t)n, o);
                for (int x = 0; x < n; x++) o[x] &= 0xFFFFFF;
            }
        }
    }
}
}  // namespace rhemu::ps2
