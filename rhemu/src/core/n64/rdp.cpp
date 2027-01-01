// RH-Emu — RDP do Nintendo 64: comandos, TMEM e montagem das linhas. Ver rdp.hpp.
#include "rdp.hpp"

#include <algorithm>
#include <bit>

namespace rhemu::n64 {
namespace {
template <int N>
int32_t sx(uint32_t v) { return (int32_t)(v << (32 - N)) >> (32 - N); }
uint16_t r16(const uint8_t* m, uint32_t o) { return (uint16_t)(m[o & (kRam - 1)] << 8 | m[(o + 1) & (kRam - 1)]); }

int dz_normal(int d) {
    if (d >= 0x8000) return 0x8000;
    return d ? 1 << (32 - std::countl_zero((uint32_t)d)) : 1;
}
int dz_curto(int d) { return (d & 0xFF00 ? 8 : 0) | (d & 0xF0F0 ? 4 : 0) | (d & 0xCCCC ? 2 : 0) | (d & 0xAAAA ? 1 : 0); }
enum { StXbus = 1, StCongela = 2, StLimpa = 4, StGclk = 8, StTmem = 0x10, StPipe = 0x20, StCmd = 0x40, StPronto = 0x80, StDma = 0x100, StFim = 0x200, StIni = 0x400 };
}  // namespace

void Rdp::reiniciar() {
    std::memset(static_cast<void*>(&e), 0, sizeof e);
    e.status = StPronto;
    e.alvo.larg = 1, e.alvo.fb = FbRgba16;
    custo_ = 0;
    estado_mudou();
}

uint32_t Rdp::ler(uint32_t r) const {
    switch (r) {
        case 0: return e.ini;
        case 1: return e.fim;
        case 2: return e.atual;
        case 3: return e.status;
        case 4: return e.relogio & 0xFFFFFF;
        default: return 0;
    }
}
void Rdp::escrever(uint32_t r, uint32_t v) {
    switch (r) {
        case 0:
            if (!(e.status & StIni)) e.ini = v & 0xFFFFF8;
            e.status |= StIni;
            break;
        case 1:
            e.fim = v & 0xFFFFF8;
            if (e.status & StIni) e.atual = e.ini, e.status &= ~StIni, e.nresto = 0;
            lista();
            break;
        case 3:
            if (v & 1) e.status &= ~StXbus;
            if (v & 2) e.status |= StXbus;
            if (v & 4) e.status &= ~StCongela;
            if (v & 8) e.status |= StCongela;
            if (v & 0x10) e.status &= ~StLimpa;
            if (v & 0x20) e.status |= StLimpa;
            if (v & 0x200) e.relogio = 0;
            if (v & 4) lista();
            break;
        default: break;
    }
}

int Rdp::palavras(uint32_t w0) {
    const uint32_t op = w0 >> 24 & 63;
    if (op >= 8 && op < 16) return 8 + (op & 4 ? 16 : 0) + (op & 2 ? 16 : 0) + (op & 1 ? 4 : 0);
    return op == 0x24 || op == 0x25 ? 4 : 2;
}

void Rdp::lista() {
    if (e.status & StCongela) return;
    if (e.atual < e.fim) e.status |= StGclk | StPipe;
    const bool x = e.status & StXbus;
    if (!x && d_ && e.atual < e.fim) d_->antes(e.atual, e.fim - e.atual, false);
    while (e.atual < e.fim) {
        for (int k = 0; k < 2; k++) {
            const uint32_t o = e.atual + 4 * (uint32_t)k;
            const uint8_t* p = x ? lig.dmem + (o & 0xFFC) : m_.ram + (o & (kRam - 4));
            e.resto[e.nresto++] = (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
        }
        e.atual += 8;
        if ((int)e.nresto < palavras(e.resto[0])) continue;
        e.nresto = 0;
        comando(e.resto);
    }
}

void Rdp::comando(const uint32_t* w) {
    const uint32_t op = w[0] >> 24 & 63;
    if (op >= 8 && op < 16) return triangulo(w);
    const auto por = [&](uint32_t& onde, uint32_t v) { if (onde != v) onde = v, sujo_ = true; };
    Ladrilho& l = e.lad[w[1] >> 24 & 7];
    switch (op) {
        case 0x24: return retangulo(w, true, false);
        case 0x25: return retangulo(w, true, true);
        case 0x36: return retangulo(w, false, false);
        case 0x29:
            if (d_) d_->enviar();   // tem de estar pronto quando a interrupção sair
            e.status &= ~(StGclk | StPipe);
            e.relogio += custo_;
            if (lig.pronto) lig.pronto(lig.dono, custo_ + 50);
            custo_ = 0;
            break;
        case 0x2A: por(e.centro, (e.centro & 0xFF000000) | (w[1] >> 24) << 16 | (w[1] >> 8 & 255) << 8), por(e.escala, (e.escala & 0xFF000000) | (w[1] >> 16 & 255) << 16 | (w[1] & 255) << 8); break;
        case 0x2B: por(e.centro, (e.centro & 0xFFFFFF) | (w[1] >> 8 & 255) << 24), por(e.escala, (e.escala & 0xFFFFFF) | w[1] << 24); break;
        case 0x2C: por(e.convert[0], w[0]), por(e.convert[1], w[1]); break;
        case 0x2D: e.corte[0] = w[0], e.corte[1] = w[1]; break;
        case 0x2E: e.prim_z = w[1]; break;
        case 0x2F: por(e.modo[0], w[0]), por(e.modo[1], w[1]); break;
        case 0x30: return carregar(w, 1);
        case 0x32: por(reinterpret_cast<uint32_t&>(l.p[2]), (w[0] >> 12 & 0xFFF) | (w[1] >> 12 & 0xFFF) << 16), por(reinterpret_cast<uint32_t&>(l.p[3]), (w[0] & 0xFFF) | (w[1] & 0xFFF) << 16); break;
        case 0x33: return carregar(w, 2);
        case 0x34: return carregar(w, 0);
        case 0x35: {
            const uint32_t ms = std::min(w[1] >> 4 & 15, 10u), mt = std::min(w[1] >> 14 & 15, 10u);
            const uint32_t a = (w[0] >> 21 & 7) | (w[0] >> 19 & 3) << 4 | (w[1] >> 20 & 15) << 8 | (w[0] & 511) << 15;
            const uint32_t b = (w[0] >> 9 & 511) << 3 | ms << 12 | mt << 16 | (w[1] & 15) << 20 | (w[1] >> 10 & 15) << 24 | (w[1] >> 8 & 1) << 28 | (w[1] >> 18 & 1) << 29 |
                               (uint32_t)((w[1] >> 9 & 1) || !ms) << 30 | (uint32_t)((w[1] >> 19 & 1) || !mt) << 31;
            por(reinterpret_cast<uint32_t&>(l.p[0]), a), por(reinterpret_cast<uint32_t&>(l.p[1]), b);
            break;
        }
        case 0x37: por(e.preenche, w[1]); break;
        case 0x38: por(e.neb, w[1]); break;
        case 0x39: por(e.mist, w[1]); break;
        case 0x3A: por(e.lod, w[0] & 0x1FFF), por(e.prim, w[1]); break;
        case 0x3B: por(e.env, w[1]); break;
        case 0x3C: por(e.comb[0], w[0] & 0xFFFFFF), por(e.comb[1], w[1]); break;
        case 0x3D: e.tex_tam = w[0] >> 19 & 3, e.tex_larg = (w[0] & 1023) + 1, e.tex_end = w[1] & 0xFFFFFF; break;
        case 0x3E: e.alvo.prof = w[1] & 0xFFFFFE; break;
        case 0x3F: {
            const uint32_t t = w[0] >> 19 & 3;
            e.alvo.fb = t == 0 ? FbI4 : t == 1 ? FbI8 : t == 3 ? FbRgba32 : w[0] >> 21 & 7 ? FbIa16 : FbRgba16;
            e.alvo.larg = (w[0] & 1023) + 1;
            e.alvo.cor = w[1] & (t == 3 ? 0xFFFFFC : t == 2 ? 0xFFFFFE : 0xFFFFFF);
            break;
        }
        default: break;   // sincronizações e códigos vazios
    }
}

// ---------------------------------------------------------------- TMEM
// modo: 0 ladrilho, 1 paleta, 2 bloco. A memória é lida de 8 em 8 bytes, como no chip.
void Rdp::carregar(const uint32_t* w, int modo) {
    Ladrilho& l = e.lad[w[1] >> 24 & 7];
    const uint32_t slo = w[0] >> 12 & 0xFFF, tlo = w[0] & 0xFFF, shi = w[1] >> 12 & 0xFFF, thi = w[1] & 0xFFF;
    l.p[2] = (int32_t)(slo | shi << 16), l.p[3] = (int32_t)(tlo | thi << 16);
    sujo_ = true, versao_tmem_++;
    if (!e.tex_tam) return;   // 4 bits aqui trava o chip de verdade
    const uint32_t fmt = (uint32_t)l.p[0] & 7, tam = (uint32_t)l.p[0] >> 4 & 3, base = (uint32_t)l.p[0] >> 12 & 0xFFF, passo = (uint32_t)l.p[1] & 0xFFF, it = e.tex_tam;
    const bool bloco = modo == 2;
    const uint32_t s0 = bloco ? slo : slo >> 2, t0 = bloco ? tlo : tlo >> 2;
    const uint32_t n = ((bloco ? shi : shi >> 2) - s0 + 1) & 0xFFF, linhas = bloco ? 1 : (thi >> 2) - t0 + 1;
    if (!n || (bloco ? n > 2048 : (thi >> 2) < t0)) return;
    const uint32_t por8 = modo == 1 ? 1 : 16u >> it;   // texels a cada leitura
    if (d_) {
        const uint32_t ini = e.tex_end + ((t0 * e.tex_larg + s0) << it >> 1);
        d_->antes(ini & (kRam - 1), (((linhas - 1) * e.tex_larg + n) << it >> 1) + 8, false);
    }
    for (uint32_t y = 0; y < linhas; y++) {
        const uint32_t end = e.tex_end + (((t0 + y) * e.tex_larg + s0) << it >> 1);
        uint32_t acc = 0;
        for (uint32_t s = 0; s < n; s += por8) {
            const uint32_t o = end + (s << it >> 1), t = bloco ? acc >> 11 : y;
            if (bloco) acc += thi;
            if (modo == 1) {
                const uint16_t v = r16(m_.ram, o);
                const uint32_t d = (base >> 1) + (s << tam << 2);
                for (uint32_t k = 0; k < 4; k++) e.tmem[(d + k) & 0x7FF] = v;
                continue;
            }
            const uint32_t vira = (t & 1) << 1, linha = base + passo * t;
            if (tam == 3 || fmt == 1) {
                const uint32_t d = (linha >> 1) + (fmt == 1 ? s >> 1 : s);
                for (uint32_t k = 0; k < 2; k++) {
                    uint16_t a = r16(m_.ram, o + 4 * k), b = r16(m_.ram, o + 4 * k + 2);
                    if (fmt == 1) {
                        const uint16_t y0 = (uint16_t)((a & 255) << 8 | (b & 255));
                        a = (uint16_t)((a & 0xFF00) | b >> 8), b = y0;
                    }
                    e.tmem[((d + k) ^ vira) & 0x3FF] = a, e.tmem[(((d + k) ^ vira) & 0x3FF) | 0x400] = b;
                }
            } else {
                const uint32_t d = ((linha + (s << tam >> 1)) & ~7u) >> 1;
                for (uint32_t k = 0; k < 4; k++) e.tmem[((d + k) ^ vira) & 0x7FF] = r16(m_.ram, o + 2 * k);
            }
        }
    }
    custo_ += n * linhas / por8;
}

// ---------------------------------------------------------------- formas
void Rdp::montar_estado() {
    if (!sujo_) return;
    sujo_ = false, versao_++;
    int32_t* p = est_;
    const auto k9 = [&](int s) { return (uint32_t)(((uint64_t)e.convert[0] << 32 | e.convert[1]) >> s & 0x1FF); };
    const auto cv = [&](int s) { return (uint32_t)(2 * sx<9>(k9(s)) + 1) & 0xFFFF; };
    p[0] = (int32_t)e.modo[0], p[1] = (int32_t)e.modo[1], p[2] = (int32_t)e.comb[0], p[3] = (int32_t)e.comb[1];
    p[4] = (int32_t)e.prim, p[5] = (int32_t)e.env, p[6] = (int32_t)e.neb, p[7] = (int32_t)e.mist, p[8] = (int32_t)e.preenche, p[9] = (int32_t)e.lod;
    p[10] = (int32_t)(cv(45) << 16 | cv(36)), p[11] = (int32_t)(cv(27) << 16 | cv(18)), p[12] = (int32_t)(k9(9) << 16 | k9(0));
    p[13] = (int32_t)e.centro, p[14] = (int32_t)e.escala;

    // O que a conta do ponto precisa buscar.
    const uint32_t u = e.comb[0], v = e.comb[1], tipo = e.modo[0] >> 20 & 3;
    struct Usa { bool t0, t1, lod, ruido, comb; };
    const auto olhar = [](uint32_t ra, uint32_t rb, uint32_t rc, uint32_t rd, uint32_t aa, uint32_t ab, uint32_t ac, uint32_t ad) {
        const auto t = [&](uint32_t n) { return ra == n || rb == n || rc == n || rd == n || rc == n + 7 || aa == n || ab == n || ac == n || ad == n; };
        return Usa{t(1), t(2), rc == 13 || !ac, ra == 7, !ra || !rb || !rc || rc == 7 || !rd || !aa || !ab || !ad};
    };
    const Usa c0 = olhar(u >> 20 & 15, v >> 28, u >> 15 & 31, v >> 15 & 7, u >> 12 & 7, v >> 12 & 7, u >> 9 & 7, v >> 9 & 7);
    const Usa c1 = olhar(u >> 5 & 15, v >> 24 & 15, u & 31, v >> 6 & 7, v >> 21 & 7, v >> 3 & 7, v >> 18 & 7, v & 7);
    int32_t b = 0;
    if (tipo == 1) {
        if (c0.t0 || c1.t1) b |= 1;
        if (c0.t1 || c1.t0) b |= 2;
        if (c0.lod || c1.lod) b |= 8;
        if (c0.ruido || c1.ruido) b |= 16;
        if (c1.ruido) b |= 32;
    } else {
        if (c1.t0) b |= 1;
        if (c1.t1) b |= 4;
        if (c1.lod) b |= 8;
        if (c1.ruido) b |= 16;
        if (c1.comb) b |= 64;
    }
    if ((b & 6) && (e.modo[0] >> 9 & 1)) b |= 1;
    if ((b & 7) && (e.modo[0] >> 16 & 1)) b |= 8;
    if ((e.modo[0] >> 6 & 3) == 2 || (e.modo[0] >> 4 & 3) == 2 || (e.modo[1] & 3) == 3) b |= 16;
    p[15] = b;
    std::memcpy(p + 16, e.lad, sizeof e.lad);
}

// t: yl ym yh xl xh xm dl dh dm; a: R G B A S T Z W, com o valor e os passos em x, na aresta e em y.
void Rdp::forma(int32_t* f, const int32_t (&t)[9], const int32_t (&a)[4][8], uint32_t marcas) {
    if (!d_) return;
    montar_estado();
    const bool copia = (e.modo[0] >> 20 & 3) == 2, cheio = (e.modo[0] >> 20 & 3) >= 2, vira = f[0] & 0x40, z_prim = e.modo[1] >> 2 & 1;
    int32_t v[8], dx[8], de[8], dy[8];
    std::memcpy(v, a[0], 32), std::memcpy(dx, a[1], 32), std::memcpy(de, a[2], 32), std::memcpy(dy, a[3], 32);
    if (z_prim) {
        v[6] = (int32_t)((e.prim_z >> 16 & 0x7FFF) << 16), dx[6] = de[6] = dy[6] = 0;
        f[2] = (int32_t)((e.prim_z & 0xFFFF) | (uint32_t)dz_curto((int)(e.prim_z & 0xFFFF)) << 16);
    } else {
        const auto mod = [](int d) { return d < 0 ? ~d & 0x7FFF : d; };
        const int dz = dz_normal(mod(dx[6] >> 16) + mod(dy[6] >> 16));
        f[2] = dz | dz_curto(dz) << 16;
    }
    f[3] = (int32_t)e.seq++;
    std::memcpy(f + 4, dx, 16), std::memcpy(f + 8, dy, 16), std::memcpy(f + 12, dx + 4, 16), std::memcpy(f + 16, dy + 4, 16);

    const int32_t yl = t[0], yh = t[2], xl = t[3], xh = t[4], xm = t[5], dl = t[6], dh = t[7], dm = t[8];
    const int32_t ybase = yh & ~3, ym = t[1] < ybase ? 0x7FFF : t[1];
    const int32_t cx0 = (int32_t)(e.corte[0] >> 12 & 0xFFF), cy0 = (int32_t)(e.corte[0] & 0xFFF), cx1 = (int32_t)(e.corte[1] >> 12 & 0xFFF), cy1 = (int32_t)(e.corte[1] & 0xFFF);
    const int y0 = std::max(yh, cy0) >> 2, y1 = std::min((std::min(yl, cy1) - 1) >> 2, 1023), ulx = std::min((cx1 + 3) >> 2, (int)e.alvo.larg) - 1;
    if (y1 < y0 || ulx < 0) return;
    const bool campo = e.corte[1] >> 25 & 1, impar = e.corte[1] >> 24 & 1, compensa = marcas & 1;
    if (campo) f[0] |= 0x80;
    f[1] = y0;
    int32_t difs[8] = {};
    if (compensa) for (int k = 0; k < 8; k++) {
        const int32_t p = de[k] & ~0x1FF, q = dy[k] & ~0x1FF;
        difs[k] = p - (p >> 2) - q + (q >> 2);
    }
    int gx0 = 0xFFFF, gx1 = -1;
    uint32_t area = 0;
    int32_t* l = linhas_.data();
    for (int y = y0; y <= y1 + 1; y++, l += kLinhaRdp) {
        const int d = y - (yh >> 2);
        const int32_t x = xh + d * (dh << 2) + (compensa ? 3 * dh : 0), fr = copia ? 0 : x >> 7 & 0xFF;
        for (int k = 0; k < 8; k++) l[4 + k] = (((v[k] + de[k] * d) & ~0x1FF) + difs[k] - (dx[k] >> 8 & ~1) * fr) & ~0x3FF;
        l[12] = x >> 15;
        uint16_t ee[4], dd[4];
        bool vale = false, acima = true, abaixo = true;
        for (int k = 0; k < 4; k++) {
            const int32_t ys = y * 4 + k;
            const auto quant = [](int32_t p) { p = p << 5 >> 5; return p >> 12 | ((p & 0xFFF) != 0); };
            const int32_t h = quant(xh + (ys - ybase) * dh), r = quant(ys < ym ? xm + (ys - ybase) * dm : xl + (ys - ym) * dl);
            int32_t p = vira ? h : r, q = vira ? r : h;
            const bool ruim = p >> 1 > q >> 1 || ys < std::max(yh, cy0) || ys >= std::min(yl, cy1);
            acima &= std::min(p, q) >= cx1 << 1, abaixo &= std::max(p, q) < cx0 << 1;
            p = std::clamp(p, cx0 << 1, std::max(cx0, cx1) << 1), q = std::clamp(q, cx0 << 1, std::max(cx0, cx1) << 1);
            ee[k] = ruim ? 0xFFFF : (uint16_t)p, dd[k] = ruim ? 0 : (uint16_t)q, vale |= !ruim;
        }
        const int ini = std::min({ee[0], ee[1], ee[2], ee[3]}) >> 3, fim = std::max({dd[0], dd[1], dd[2], dd[3]}) >> 3;
        vale = vale && !acima && !abaixo && !(campo && (y & 1) != impar);
        l[0] = (int32_t)(ee[0] | (uint32_t)ee[1] << 16), l[1] = (int32_t)(ee[2] | (uint32_t)ee[3] << 16);
        l[2] = (int32_t)(dd[0] | (uint32_t)dd[1] << 16), l[3] = (int32_t)(dd[2] | (uint32_t)dd[3] << 16);
        l[13] = ini | fim << 16;
        l[14] = (int32_t)vale | ((vira ? fim - l[12] : l[12] - ini) & 0xFFFF) << 1;
        l[15] = 0;
        if (y > y1) l[14] = 0;
        else if (vale) gx0 = std::min(gx0, ini), gx1 = std::max(gx1, std::min(fim, ulx)), area += (uint32_t)std::max(0, std::min(fim, ulx) - ini + 1);
    }
    const uint32_t tipo = e.modo[0] >> 20 & 3;
    custo_ += 20 + (tipo == 3 ? area >> (e.alvo.fb == FbRgba32 ? 1 : 2) : tipo == 2 ? area >> 2 : tipo == 1 ? 2 * area : area);
    if (gx1 < gx0) return;
    if (lig.pintar && !lig.pintar(lig.dono, e.alvo)) return;
    formas++;
    PedidoRdp p{est_, f, linhas_.data(), e.tmem, versao_, versao_tmem_, e.alvo, y0, y1, gx0, gx1, false, false, cy0 >> 2, std::min((cy1 - 1) >> 2, 1023)};
    p.usa_z = !cheio && (e.modo[1] & 0x30), p.usa_tmem = copia || (!cheio && (est_[15] & 7));
    d_->desenhar(p);
    d_->pixels += area;
}

void Rdp::triangulo(const uint32_t* w) {
    const uint32_t op = w[0] >> 24;
    int32_t f[kFormaRdp] = {}, a[4][8] = {};
    const bool vira = w[0] >> 23 & 1;
    f[0] = (int32_t)(w[0] >> 16 & 63) | (int32_t)vira << 6;
    const auto borda = [](uint32_t v) { return sx<28>(v) >> 1; };
    const int32_t t[9] = {sx<14>(w[0]), sx<14>(w[1] >> 16), sx<14>(w[1]), borda(w[2]), borda(w[4]), borda(w[6]), borda(w[3] >> 2), borda(w[5] >> 2), borda(w[7] >> 2)};
    const uint32_t* p = w + 8;
    const auto juntar = [&](int k, int n) {   // valor, passo em x, na aresta e em y: metade inteira e metade fracionária
        static const int onde[4] = {0, 2, 8, 10};
        for (int g = 0; g < 4; g++)
            for (int c = 0; c < n; c++) {
                const uint32_t i = p[onde[g] + c / 2], r = p[onde[g] + 4 + c / 2];
                a[g][k + c] = c & 1 ? (int32_t)(i << 16 | (r & 0xFFFF)) : (int32_t)((i & 0xFFFF0000) | r >> 16);
            }
        p += 16;
    };
    if (op & 4) juntar(0, 4);
    if (op & 2) {
        juntar(4, 3);
        for (auto& g : a) g[7] = g[6], g[6] = 0;   // o terceiro valor é W
    }
    if (op & 1) for (int g = 0; g < 4; g++) a[g][6] = (int32_t)p[g];
    forma(f, t, a, vira == (w[5] >> 31 & 1));
}

void Rdp::retangulo(const uint32_t* w, bool textura, bool vira) {
    int32_t f[kFormaRdp] = {}, a[4][8] = {};
    const uint32_t xl = w[0] >> 12 & 0xFFF, xh = w[1] >> 12 & 0xFFF, yh = w[1] & 0xFFF;
    uint32_t yl = w[0] & 0xFFF;
    if (e.modo[0] >> 21 & 1) yl |= 3;
    f[0] = 0x40 | (textura ? (int32_t)(w[1] >> 24 & 7) : 0);
    const int32_t t[9] = {(int32_t)yl, (int32_t)yl, (int32_t)yh, (int32_t)xl << 13, (int32_t)xh << 13, (int32_t)xl << 13, 0, 0, 0};
    if (textura) {
        const int32_t dsdx = (int32_t)(int16_t)(w[3] >> 16) * 2048, dtdy = (int32_t)(int16_t)w[3] * 2048;
        a[0][4] = (int32_t)(w[2] & 0xFFFF0000), a[0][5] = (int32_t)(w[2] << 16);
        if (vira) a[1][5] = dtdy, a[2][4] = a[3][4] = dsdx;
        else a[1][4] = dsdx, a[2][5] = a[3][5] = dtdy;
    }
    forma(f, t, a, 0);
}
}  // namespace rhemu::n64
