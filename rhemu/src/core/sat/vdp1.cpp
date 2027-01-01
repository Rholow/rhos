// RH-Emu — o VDP1 do Saturn: registradores, troca de quadros e a lista de comandos virando retas. Ver vdp1.hpp.
#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "vdp1.hpp"

namespace rhemu::sat {
namespace {
int s13(int v) { return (int)((uint32_t)v << 19) >> 19; }
int junta(int x, int y) { return (int)((uint32_t)(x & 0xFFFF) | (uint32_t)y << 16); }
struct Ponto { int x, y, g = 0, t = 0; };

// Anda de a até b em `n` passos, somando 1 a cada vez que o erro passa.
struct Passo {   // uma coordenada de textura ou um canal de cor
    int v = 0, soma = 0, erro = 0, mais = 0, menos = 0;
    void abrir(int n, int a, int b, int escala = 1) {
        const int d = b - a, q = std::abs(d), neg = d < 0;
        v = a * escala, soma = neg ? -escala : escala;
        if (n <= q) mais = (q + 1) * 2, menos = n * 2, erro = q + 1 - (n * 2 + neg);
        else mais = q * 2, menos = (n - 1) * 2, erro = neg - n;
    }
    int ler() {
        while (erro >= 0 && menos) v += soma, erro -= menos;
        erro += mais;
        return v;
    }
};
struct Borda {
    int x = 0, y = 0, ix = 0, iy = 0, ex = 0, ey = 0, ed = 0, mx = 0, my = 0, md = 0, m2 = 0, d2 = 0, cx = 0, cy = 0, cd = 0;
    Passo g[3];
    int cor = 0;
    void abrir(const Ponto& a, const Ponto& b, int dmax) {
        const int dx = s13(b.x - a.x), dy = s13(b.y - a.y), qx = std::abs(dx), qy = std::abs(dy), m = std::max(qx, qy);
        x = a.x, y = a.y, ix = dx >= 0 ? 1 : -1, iy = dy >= 0 ? 1 : -1;
        ex = ey = -m - 1, mx = 2 * qx, my = 2 * qy, m2 = 2 * m, cx = dy < 0 ? -1 : 0, cy = dx < 0 ? -1 : 0;
        ed = -dmax - 1, md = 2 * m, d2 = 2 * dmax, cd = (qy > qx ? dy : dx) < 0 ? -1 : 0;
        for (int k = 0; k < 3; k++) g[k].abrir(m + 1, a.g >> (k * 5) & 31, b.g >> (k * 5) & 31);
        pegar();
    }
    void pegar() { cor = g[0].ler() | g[1].ler() << 5 | g[2].ler() << 10; }
    void andar() {
        if ((ed += md) < cd) return;
        ed -= d2;
        if ((ex += mx) >= cx) x += ix, ex -= m2;
        if ((ey += my) >= cy) y += iy, ey -= m2;
        pegar();
    }
};
}  // namespace

void Vdp1::reiniciar() {
    esperar();
    e = {};
    e.ux1 = e.uy1 = 0x3FF, e.passo = 0x1FF, e.edsr = 0;
    std::fill(vram.begin(), vram.end(), 0);
    vram[0] = 0x80;
    for (auto& q : quadro) std::fill(q.begin(), q.end(), 0);
}

uint16_t Vdp1::ler(uint32_t o) const {
    switch (o & 0x1E) {
        case 0x10: return e.edsr;
        case 0x12: return e.lopr;
        case 0x14: return e.copr;
        case 0x16: return (uint16_t)(0x1000 | (e.ptmr & 2) << 7 | (e.fbcr & 0x1E) << 3 | e.tvmr);
        default: return 0;
    }
}
bool Vdp1::esc(uint32_t o, uint16_t v) {
    switch (o & 0x1E) {
        case 0x00: e.tvmr = v & 15; break;
        case 0x02: e.fbcr = v & 31, e.manual |= v >> 1 & 1; break;
        case 0x04: e.ptmr = v & 3; return v & 1;
        case 0x06: e.ewdr = v; break;
        case 0x08: e.ewlr = v & 0x7FFF; break;
        case 0x0A: e.ewrr = v; break;
        case 0x0C: e.desenhando = 0; break;
        default: break;
    }
    return false;
}

// Na ordem dos desenhos: com a segunda thread, depois do que ainda falta pintar e do VDP2 que ainda lê este quadro.
void Vdp1::limpar(int linhas) {
    const auto f = [d1 = d.get(), q = quadro[e.qual ^ 1].data(), linhas, ax = e.ax, ay = e.ay, bx = e.bx, by = e.by, cheio = e.cheio, passo = e.passo, rot8 = e.rot8] {
        if (d1) d1->esperar();
        int n = linhas;
        for (int y = ay; y <= by && n-- > 0; y++) {
            const uint32_t base = (uint32_t)(y & 255) << 9 | (rot8 ? (uint32_t)y & 256 : 0);
            uint32_t x = ax;
            do {
                for (int k = 0; k < 8; k++, x++) {
                    const uint32_t o = (base + (x & passo)) * 2;
                    q[o] = (uint8_t)(cheio >> 8), q[o + 1] = (uint8_t)cheio;
                }
            } while (x < bx);
        }
    };
    if (fila) fila->pedir(f);
    else f();
}
void Vdp1::entrar_no_vblank(int altura) {
    if (e.apagar) limpar(altura), e.apagar = 0;
    if (e.tvmr & 8) e.apagar_vb |= 2;
}
bool Vdp1::sair_do_vblank() {
    bool ja = false;
    if (e.apagar_vb & 2) limpar(512), e.apagar_vb = 0;
    if (e.apagar_vb & 1) e.apagar_vb = 2;   // no próximo VBlank
    if (!(e.fbcr & 2) || (e.manual && (e.fbcr & 1))) {   // o desenho que ainda falta fica para quem for ler o quadro (D-400)
        e.desenhando = 0;
        e.qual ^= 1;
        e.edsr >>= 1, e.lopr = e.copr;
        e.rot8 = (e.tvmr & 3) == 3, e.passo = e.rot8 ? 0xFF : 0x1FF;
        e.ay = e.ewlr & 0x1FF, e.ax = (uint16_t)((e.ewlr >> 9 & 0x3F) << 3), e.by = e.ewrr & 0x1FF, e.bx = (uint16_t)((e.ewrr >> 9 & 0x7F) << 3), e.cheio = e.ewdr;
        ja = e.ptmr & 2;
    }
    e.apagar = 0;
    if (!(e.fbcr & 2) || (e.manual && !(e.fbcr & 1))) {
        if (e.tvmr & 2) e.apagar_vb |= 1;
        else e.apagar = 1;
    }
    e.manual = 0;
    return ja;
}

uint32_t Vdp1::desenhar(bool pinta) {
    const bool outra = fila && fila->ligada() && !fila->solta();
    // O desenho de antes acaba aqui: a lista e a cópia da memória são dele até o fim. Já faz um quadro, quase sempre está pronto.
    if (outra) fila->pedir([d1 = d.get()] { d1->esperar(); }), fila->esperar();
    else if (d) d->esperar();
    uint32_t ciclos = 16;
    lista_.reta.clear(), lista_.cmd.clear();
    e.edsr &= (uint16_t)~2;
    e.desenhando = 1;
    montar(lista_, ciclos);
    if (!pinta) {
    } else if (d && !lista_.reta.empty() && outra) {
        lista_v_.reta.swap(lista_.reta), lista_v_.cmd.swap(lista_.cmd), lista_v_.tv = lista_.tv, lista_v_.entre = lista_.entre;
        const bool nova = vram_v_.empty();
        vram_v_.resize(kVram1);
        for (uint32_t k = 0; k < kVram1; k += 4096)   // só o que mudou
            if (nova || std::memcmp(&vram_v_[k], &vram[k], 4096)) std::memcpy(&vram_v_[k], &vram[k], 4096);
        fila->pedir([d1 = d.get(), l = &lista_v_, v = vram_v_.data(), q = quadro[e.qual].data()] { d1->desenhar(*l, v, q); });
    } else if (d && !lista_.reta.empty() && !(fila && fila->solta())) d->desenhar(lista_, vram.data(), quadro[e.qual].data());
    return ciclos + (uint32_t)((uint64_t)ciclos * (e.tvmr & 1 ? 24 : 48) >> 8);
}

void Vdp1::montar(Lista1& l, uint32_t& ciclos) {
    const auto v16 = [&](uint32_t a) { a = (a & 0x3FFFF) << 1; return vram[a] << 8 | vram[a + 1]; };
    l.tv = !(e.tvmr & 1) ? 0 : e.tvmr & 2 ? 2 : 1;
    l.entre = e.fbcr & 8 ? 1 | (e.fbcr >> 1 & 2) : 0;
    uint32_t end = 0, volta = ~0u;
    for (int n = 0; n < 16384 && ciclos < 4000000; n++) {
        int c[16];
        for (uint32_t k = 0; k < 16; k++) c[k] = v16(end + k);
        ciclos += 16;
        e.copr = (uint16_t)(end >> 2);
        if (c[0] & 0x8000) return;
        const int tipo = c[0] & 15;
        if (!(c[0] & 0x4000)) {
            if (tipo >= 12) return;
            if (tipo == 8 || tipo == 11) e.ux0 = c[6] & 0x1FFF, e.uy0 = c[7] & 0x1FFF, e.ux1 = c[10] & 0x1FFF, e.uy1 = c[11] & 0x1FFF;
            else if (tipo == 9) e.sx = c[10] & 0x1FFF, e.sy = c[11] & 0x1FFF;
            else if (tipo == 10) e.lx = (int16_t)((c[6] & 0x7FF) << 5) >> 5, e.ly = (int16_t)((c[7] & 0x7FF) << 5) >> 5;
            else {
                const int modo = c[2], cm = modo >> 3 & 7, dir = c[0] >> 4 & 3;
                const bool tex = tipo < 4, reta = tipo > 4, gour = (modo & 0x8004) == 4;
                const int larg = (c[5] >> 8 & 63) << 3, alt = c[5] & 255;
                Comando k{};
                k.modo = modo, k.cor = c[3], k.marcas = tex | (!reta) << 1;
                k.clut = (int)(((uint32_t)c[3] & ~3u) << 2);
                if (tex && cm != 1) k.cor &= cm == 0 ? ~15 : cm == 2 ? ~63 : cm == 3 ? ~127 : ~255;
                if (!tex && cm < 6) {   // sem textura ele ainda olha o "ponto" do fim da memória
                    const int w = v16(0x3FFFF), p = cm < 2 ? w & 15 : cm < 5 ? w & 255 : w;
                    const bool fim = !(modo & 0x80) && (cm < 2 ? p == 15 : cm < 5 ? p == 255 : (p & 0xC000) == 0x4000);
                    const bool vazio = !(modo & 0x40) && (cm < 5 ? p == 0 : p < 0x4000);
                    if (fim || vazio) k.marcas |= 4;
                }
                k.sis = junta(e.sx & 0x3FF, e.sy & 0x3FF), k.u0 = junta(e.ux0 & 0x3FF, e.uy0 & 0x3FF), k.u1 = junta(e.ux1 & 0x3FF, e.uy1 & 0x3FF);
                const int id = (int)l.cmd.size();
                l.cmd.push_back(k);
                Ponto p[4];
                if (tipo == 0) {
                    const int x = s13(c[6]) + e.lx, y = s13(c[7]) + e.ly, x1 = x + std::max(larg, 1) - 1, y1 = y + std::max(alt, 1) - 1;
                    p[0] = {x, y}, p[1] = {x1, y}, p[2] = {x1, y1}, p[3] = {x, y1};
                } else if (tipo == 1) {
                    const int z = c[0] >> 8 & 15, x = s13(c[6]), y = s13(c[7]), w = s13(c[8]), h = s13(c[9]);
                    int x0 = x, x1 = x, y0 = y, y1 = y;
                    switch (z & 3) { case 0: x1 = s13(c[10]); break; case 1: x1 += w; break; case 2: x0 -= w >> 1, x1 += (w + 1) >> 1; break; default: x0 -= w; }
                    switch (z >> 2) { case 0: y1 = s13(c[11]); break; case 1: y1 += h; break; case 2: y0 -= h >> 1, y1 += (h + 1) >> 1; break; default: y0 -= h; }
                    x0 += e.lx, x1 += e.lx, y0 += e.ly, y1 += e.ly;
                    p[0] = {x0, y0}, p[1] = {x1, y0}, p[2] = {x1, y1}, p[3] = {x0, y1};
                } else for (int j = 0; j < 4; j++) p[j] = {s13(c[6 + j * 2]) + e.lx, s13(c[7 + j * 2]) + e.ly};
                if (modo & 4) for (uint32_t j = 0; j < 4; j++) p[j].g = v16((uint32_t)c[14] * 4 + j) & 0x7FFF;

                uint32_t ult_base = ~0u;
                int ult_sent = 0, ult_fim = 0;
                const auto traco = [&](Ponto a, Ponto b, uint32_t base, bool forca) {
                    a.x &= 0x1FFF, a.y &= 0x1FFF, b.x &= 0x1FFF, b.y &= 0x1FFF;
                    if (!(modo & 0x800)) {
                        ciclos += 4;
                        const bool u = (modo & 0x600) == 0x400;
                        const int x0 = u ? e.ux0 : 0, y0 = u ? e.uy0 : 0, x1 = u ? e.ux1 : e.sx, y1 = u ? e.uy1 : e.sy;
                        const bool fora = ((((x1 - a.x) & (x1 - b.x)) | ((a.x - x0) & (b.x - x0))) | (((y1 - a.y) & (y1 - b.y)) | ((a.y - y0) & (b.y - y0)))) & 0x1000;
                        if (fora) {
                            if (!forca) { ciclos += 8; return; }
                            b = a;
                        } else if (a.y == b.y && (a.x > x1 || (u && a.x < x0))) std::swap(a, b);
                    }
                    ciclos += 8;
                    const int dx = s13(b.x - a.x), dy = s13(b.y - a.y), n = std::max(std::abs(dx), std::abs(dy)) + 1;
                    Reta r{};
                    r.cmd = id, r.p = junta(s13(a.x), s13(a.y)), r.d = junta(dx, dy), r.base = (int)base;
                    if (gour) r.g = a.g | b.g << 16;
                    r.fim = -1;
                    if (tex) {
                        int t0 = a.t, t1 = b.t;
                        const bool pula = n - 1 < std::abs(t1 - t0) && (modo & 0x1000);
                        if (pula) t0 >>= 1, t1 >>= 1, r.mais = 1 | (e.fbcr >> 3 & 2);
                        r.t = junta(t0, t1);
                        if (!pula && !(modo & 0x80) && t0 != t1) {   // onde está o segundo código de fim
                            const int s = t1 > t0 ? 1 : -1;
                            if (ult_base != base || ult_sent != s) {
                                ult_base = base, ult_sent = s, ult_fim = -1;
                                for (int t = t0, falta = 2;; t += s) {
                                    const uint32_t w = (uint32_t)v16(cm < 2 ? base + ((uint32_t)t >> 2) : cm < 5 ? base + ((uint32_t)t >> 1) : cm == 5 ? base + (uint32_t)t : 0);
                                    const bool f = cm < 2 ? (w >> ((~t & 3) * 4) & 15) == 15 : cm < 5 ? (w >> ((~t & 1) * 8) & 255) == 255 : (w & 0xC000) == 0x4000;
                                    if (f && !--falta) { ult_fim = t; break; }
                                    if (t == t1) break;
                                }
                            }
                            r.fim = ult_fim;
                        }
                    }
                    // só vale a pena o que passa perto da tela
                    ciclos += (uint32_t)n * (modo & 0x8001 ? 6 : 1);
                    l.reta.push_back(r);
                };

                if (reta) {
                    ciclos++;
                    for (int j = 0; j < (tipo & 1 ? 4 : 1); j++) traco(p[j], p[(j + 1) & 3], 0, true);
                } else {
                    const auto maior = [](const Ponto& a, const Ponto& b) { return std::max(std::abs(s13(b.x - a.x)), std::abs(s13(b.y - a.y))); };
                    const int dmax = std::max(maior(p[0], p[3]), maior(p[1], p[2])) & 0xFFF;
                    Borda b0, b1;
                    b0.abrir(p[0], p[3], dmax), b1.abrir(p[1], p[2], dmax);
                    Passo v;
                    const int ult = alt ? alt - 1 : 0, passo = larg >> (7 - cm) / 3;
                    if (tex) v.abrir(dmax + 1, dir & 2 ? ult : 0, dir & 2 ? 0 : ult, passo);
                    if (tex && cm == 1) ciclos += 16;
                    const uint32_t base = ((uint32_t)c[4] << 2) & (cm == 5 ? ~7u : ~0u);
                    const int tf = larg ? larg - 1 : 0;
                    for (int j = dmax; j >= 0; j--) {
                        traco({b0.x, b0.y, b0.cor, dir & 1 ? tf : 0}, {b1.x, b1.y, b1.cor, dir & 1 ? 0 : tf}, tex ? (base + (uint32_t)v.ler()) & 0x3FFFF : 0, j == 0);
                        b0.andar(), b1.andar();
                    }
                }
            }
        }
        end = (end + 16) & 0x3FFFF;
        switch (c[0] >> 12 & 3) {
            case 1: end = ((uint32_t)c[1] << 2) & 0x3FFF0; break;
            case 2:
                if (volta == ~0u) volta = end;
                end = ((uint32_t)c[1] << 2) & 0x3FFF0;
                break;
            case 3:
                if (volta != ~0u) end = volta, volta = ~0u;
                break;
            default: break;
        }
    }
}
}  // namespace rhemu::sat
