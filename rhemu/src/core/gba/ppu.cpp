#include "ppu.hpp"

#include <algorithm>
#include <iterator>
#include <cstring>

namespace rhemu::gba {

namespace {
constexpr uint16_t kNada = 0x8000;
enum { DISPCNT = 0, BGCNT = 4, HOFS = 8, AFIM = 0x10, WINH = 0x20, WINV = 0x22, WININ = 0x24, WINOUT = 0x25, MOSAICO = 0x26, BLDCNT = 0x28, BLDALPHA = 0x29, BLDY = 0x2A };

uint32_t rgb_calc(uint32_t c) {
    const uint32_t r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    return 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
}
// Prompt 9B (D-180): as 32.768 cores de 15 bits já convertidas (128 KB, montadas uma vez).
struct TabelaRgb {
    uint32_t v[32768];
    TabelaRgb() {
        for (uint32_t c = 0; c < 32768; c++) v[c] = rgb_calc(c);
    }
};
const TabelaRgb& tabela_rgb() {
    static const TabelaRgb t;
    return t;
}
// Mistura de duas cores de 15 bits com pesos de 0 a 16.
uint32_t misturar(uint32_t a, uint32_t b, uint32_t pa, uint32_t pb) {
    uint32_t r = 0;
    for (int s = 0; s < 15; s += 5) r |= std::min(31u, ((a >> s & 31) * pa + (b >> s & 31) * pb) >> 4) << s;
    return r;
}
}  // namespace

void Ppu::reiniciar() {
    std::memset(&e, 0, sizeof e);
    e.reg[AFIM] = e.reg[AFIM + 3] = e.reg[AFIM + 8] = e.reg[AFIM + 11] = 0x100;
    for (uint16_t& c : e.obj_cor) c = kNada;
    e.x = kLargura;
    std::fill(std::begin(tela_), std::end(tela_), 0xFF000000u);
}

void Ppu::escrever(uint32_t off, uint16_t v) {
    const uint32_t r = off >> 1;
    e.reg[r] = v;
    for (uint32_t a = 0; a < 2; a++) {  // X e Y de referência valem a partir da próxima linha
        if ((r & ~1u) == AFIM + a * 8 + 4) e.mudou_x[a] = 1;
        if ((r & ~1u) == AFIM + a * 8 + 6) e.mudou_y[a] = 1;
    }
}

void Ppu::comecar_linha(int y) {
    e.y = (int16_t)y;
    e.x = y < kAltura ? 0 : (int16_t)kLargura;
    e.hist[0] = e.hist[1];
    e.hist[1] = e.hist[2];
    e.hist[2] = e.reg[DISPCNT];
    for (int a = 0; a < 2; a++) {
        const uint16_t* r = e.reg + AFIM + a * 8;
        auto ref = [&](int k) { return (int32_t)((uint32_t)(r[k] | r[k + 1] << 16) << 4) >> 4; };
        if (e.mudou_x[a] || y == 0) e.ax[a] = ref(4), e.mudou_x[a] = 0;
        if (e.mudou_y[a] || y == 0) e.ay[a] = ref(6), e.mudou_y[a] = 0;
    }
}

void Ppu::fim_linha() {
    desenhar_ate(kLargura);
    if (e.y < kAltura && (e.hist[0] & 7)) {
        for (int a = 0; a < 2; a++) {
            if (!(e.hist[0] >> (10 + a) & 1)) continue;
            const uint16_t* r = e.reg + AFIM + a * 8;
            int32_t n = 1;
            if (e.reg[BGCNT + 2 + a] & 0x40) {
                const int m = (e.reg[MOSAICO] >> 4 & 15) + 1;
                n = e.y % m == 0 ? m : 0;
            }
            e.ax[a] += (int16_t)r[1] * n;
            e.ay[a] += (int16_t)r[3] * n;
        }
    }
    if (e.y < kAltura - 1 || e.y == 227) preparar_sprites((e.y + 1) % 228);
}

void Ppu::preparar_sprites(int y) {
    const uint16_t dc = e.reg[DISPCNT], mos = e.reg[MOSAICO];
    const int mx = (mos >> 8 & 15) + 1, my = (mos >> 12 & 15) + 1;
    if (++e.mosaico_y >= my || y == 0) e.mosaico_y = 0;
    if (sem_imagem) return;
    for (int x = 0; x < kLargura; x++) e.obj_cor[x] = kNada, e.obj_info[x] = 3;
    if (!(dc & 0x1000)) return;
    const int modo = dc & 7;
    const bool linear = dc & 0x40;
    static const uint8_t kLarg[16] = {8, 16, 8, 0, 16, 32, 8, 0, 32, 32, 16, 0, 64, 64, 32, 0};
    static const uint8_t kAlt[16] = {8, 8, 16, 0, 16, 8, 32, 0, 32, 16, 32, 0, 64, 32, 64, 0};
    auto o16 = [&](int k) { return (uint16_t)(e.oam[k] | e.oam[k + 1] << 8); };
    for (int o = 0; o < 128; o++) {
        const uint16_t a0 = o16(o * 8);
        const bool afim = a0 & 0x100, dobro = afim && (a0 & 0x200);
        if (!afim && (a0 & 0x200)) continue;
        const uint16_t a1 = o16(o * 8 + 2);
        const int f = (a1 >> 14) * 4 + (a0 >> 14), larg = kLarg[f], alt = kAlt[f], tipo = a0 >> 10 & 3;
        int sy = (y - (a0 & 0xFF)) & 0xFF;
        if (sy >= (dobro ? alt * 2 : alt) || tipo == 3) continue;
        const uint16_t a2 = o16(o * 8 + 4);
        const int xo = (int)(int16_t)(uint16_t)((a1 & 0x1FF) << 7) >> 7;
        const int ini = std::max(xo, 0), fim = std::min(xo + (dobro ? larg * 2 : larg), kLargura);
        const bool mosaico = a0 & 0x1000, cores256 = a0 & 0x2000;
        const uint8_t info = (uint8_t)((a2 >> 10 & 3) | (tipo == 1 ? 4 : 0));
        const int prio = a2 >> 10 & 3, base = a2 & 0x3FF, pal = 256 + (cores256 ? 0 : (a2 >> 12) * 16);
        const int passo_x = cores256 ? 2 : 1, passo_y = linear ? larg / 8 * passo_x : 32;
        if (mosaico) sy = std::max(0, sy - e.mosaico_y);
        int pa = 0, pb = 0, pc = 0, pd = 0;
        if (afim) {
            const int g = (a1 >> 9 & 31) * 32;
            pa = (int16_t)o16(g + 6), pb = (int16_t)o16(g + 14), pc = (int16_t)o16(g + 22), pd = (int16_t)o16(g + 30);
        }
        const int cx = dobro ? larg : larg / 2, cy = dobro ? alt : alt / 2;
        for (int x = ini; x < fim; x++) {
            int px = (mosaico ? std::max(0, x / mx * mx - xo) : x - xo), py = sy;
            if (afim) {
                const int dx = px - cx, dy = py - cy;
                px = ((pa * dx + pb * dy) >> 8) + larg / 2;
                py = ((pc * dx + pd * dy) >> 8) + alt / 2;
                if ((unsigned)px >= (unsigned)larg || (unsigned)py >= (unsigned)alt) continue;
            } else {
                if (a1 & 0x1000) px = larg - 1 - px;
                if (a1 & 0x2000) py = alt - 1 - py;
            }
            int tile = base + px / 8 * passo_x + py / 8 * passo_y;
            if (!linear) tile = ((base + px / 8 * passo_x) & 31) | ((base + py / 8 * passo_y) & ~31);
            tile &= 0x3FF;
            if (tile < 512 && modo >= 3) continue;  // ali fica a imagem dos modos de bitmap
            uint32_t c;
            if (cores256) {
                c = e.vram[0x10000 + ((tile * 32 + (px & 7) + (py & 7) * 8) & 0x7FFF)];
            } else {
                c = e.vram[0x10000 + tile * 32 + (px & 7) / 2 + (py & 7) * 4];
                c = c >> ((px & 1) * 4) & 15;
            }
            if (tipo == 2) {
                if (c) e.obj_info[x] |= 8;
                continue;
            }
            const bool vazio = e.obj_cor[x] & kNada;
            if (vazio ? c == 0 : prio >= (e.obj_info[x] & 3)) continue;
            if (c) {
                e.obj_cor[x] = cor((uint32_t)pal + c);
                e.obj_info[x] = (uint8_t)((e.obj_info[x] & 8) | info);
            } else {  // o ponto transparente de um sprite mais à frente ainda puxa a prioridade (Golden Sun)
                e.obj_info[x] = (uint8_t)((e.obj_info[x] & ~3) | prio);
            }
        }
    }
}

void Ppu::fundo_texto(int bg, int x0, int x1) {
    uint16_t* d = bg_[bg];
    const uint16_t cnt = e.reg[BGCNT + bg];
    const uint32_t mapa = (cnt >> 8 & 31) * 0x800u, dados = (cnt >> 2 & 3) * 0x4000u;
    const bool cores256 = cnt & 0x80, mosaico = cnt & 0x40;
    const int mx = mosaico ? (e.reg[MOSAICO] & 15) + 1 : 1, my = mosaico ? (e.reg[MOSAICO] >> 4 & 15) + 1 : 1;
    const uint32_t hofs = e.reg[HOFS + bg * 2], y = e.reg[HOFS + bg * 2 + 1] + (uint32_t)(e.y / my * my);
    uint32_t linha = mapa + (y >> 3 & 31) * 64;
    if ((cnt & 0x8000) && (y & 256)) linha += (cnt & 0x4000) ? 0x1000 : 0x800;
    uint16_t t[8];
    uint32_t atual = 0xFFFFFFFFu;
    auto fileira = [&](uint32_t px) {
            const uint32_t a = linha + (px >> 3 & 31) * 2 + ((cnt & 0x4000) && (px & 256) ? 0x800 : 0);
            const uint16_t m = v16(a & 0xFFFF);
            const uint32_t py = (m & 0x800) ? 7 - (y & 7) : y & 7, vira = (m & 0x400) ? 7 : 0;
            if (cores256) {
                const uint32_t b = dados + (m & 0x3FF) * 64u + py * 8;
                for (uint32_t k = 0; k < 8; k++) {
                    const uint32_t c = b < 0x10000 ? e.vram[b + (k ^ vira)] : 0;  // só os primeiros 64 KB
                    t[k] = c ? cor(c) : kNada;
                }
            } else {
                const uint32_t b = dados + (m & 0x3FF) * 32u + py * 4, pal = (m >> 12) * 16u;
                uint32_t w = 0;
                if (b < 0x10000) w = e.vram[b] | e.vram[b + 1] << 8 | e.vram[b + 2] << 16 | (uint32_t)e.vram[b + 3] << 24;
                for (uint32_t k = 0; k < 8; k++) {
                    const uint32_t c = w >> ((k ^ vira) * 4) & 15;
                    t[k] = c ? cor(pal + c) : kNada;
                }
            }
    };
    if (!mosaico) {  // D-180: uma fileira de 8 pontos por vez
        for (int x = x0; x < x1;) {
            const uint32_t px = hofs + (uint32_t)x;
            fileira(px);
            const int fim = std::min(x1, x + 8 - (int)(px & 7));
            for (uint32_t k = px & 7; x < fim; x++, k++) d[x] = t[k];
        }
        return;
    }
    for (int x = x0; x < x1; x++) {
        const uint32_t px = hofs + (uint32_t)(mosaico ? x / mx * mx : x);
        if ((px >> 3) != atual) {
            atual = px >> 3;
            fileira(px);
        }
        d[x] = t[px & 7];
    }
}

void Ppu::fundo_afim(int bg, int modo, int x0, int x1) {
    uint16_t* d = bg_[bg];
    const uint16_t cnt = e.reg[BGCNT + bg];
    const uint16_t* r = e.reg + AFIM + (bg - 2) * 8;
    const int32_t a = (int16_t)r[0], c = (int16_t)r[2], bx = e.ax[bg - 2], by = e.ay[bg - 2];
    const int mx = (cnt & 0x40) ? (e.reg[MOSAICO] & 15) + 1 : 1;
    const uint32_t pagina = (e.reg[DISPCNT] & 0x10) ? 0xA000 : 0;
    int larg = 128 << (cnt >> 14), alt = larg;
    if (modo == 3 || modo == 4) larg = 240, alt = 160;
    if (modo == 5) larg = 160, alt = 128;
    const bool volta = cnt & 0x2000;
    const uint32_t mapa = (cnt >> 8 & 31) * 0x800u, dados = (cnt >> 2 & 3) * 0x4000u;
    for (int x = x0; x < x1; x++) {
        const int k = mx > 1 ? x / mx * mx : x;
        int px = (a * k + bx) >> 8, py = (c * k + by) >> 8;
        if ((unsigned)px >= (unsigned)larg || (unsigned)py >= (unsigned)alt) {
            if (!volta) {
                d[x] = kNada;
                continue;
            }
            px %= larg, py %= alt;
            if (px < 0) px += larg;
            if (py < 0) py += alt;
        }
        uint32_t i;
        switch (modo) {
            case 3: d[x] = v16((uint32_t)(px + py * 240) * 2) & 0x7FFF; continue;
            case 4: i = e.vram[pagina + (uint32_t)(px + py * 240)]; break;
            case 5: d[x] = v16(pagina + (uint32_t)(px + py * 160) * 2) & 0x7FFF; continue;
            default: {
                const uint32_t t = e.vram[(mapa + (uint32_t)(py / 8 * (larg / 8) + px / 8)) & 0xFFFF];
                const uint32_t b = dados + t * 64 + (uint32_t)((py & 7) * 8 + (px & 7));
                i = b < 0x10000 ? e.vram[b] : 0;
            }
        }
        d[x] = i ? cor(i) : kNada;
    }
}

// Bits de cada ponto: 0–3 = fundos, 4 = sprites, 5 = efeitos.
void Ppu::janelas(int x0, int x1) {
    const uint16_t dc = e.reg[DISPCNT];
    if (!(dc & 0xE000)) {
        std::memset(jan_ + x0, 0x3F, (size_t)(x1 - x0));
        return;
    }
    std::memset(jan_ + x0, e.reg[WINOUT] & 0x3F, (size_t)(x1 - x0));
    if ((dc & 0x9000) == 0x9000)
        for (int x = x0; x < x1; x++)
            if (e.obj_info[x] & 8) jan_[x] = e.reg[WINOUT] >> 8 & 0x3F;
    for (int w = 1; w >= 0; w--) {
        if (!(dc >> (13 + w) & 1)) continue;
        const uint16_t h = e.reg[WINH + w], v = e.reg[WINV + w];
        const int l = h >> 8, t = v >> 8, b = v & 0xFF;
        int r = h & 0xFF;
        if (t <= b ? (e.y < t || e.y >= b) : (e.y < t && e.y >= b)) continue;
        const uint8_t m = e.reg[WININ] >> (8 * w) & 0x3F;
        if (l <= r) {
            r = std::min(r, x1);
            for (int x = std::max(l, x0); x < r; x++) jan_[x] = m;
        } else {
            for (int x = x0; x < x1; x++)
                if (x >= l || x < r) jan_[x] = m;
        }
    }
}

void Ppu::compor(int x0, int x1, const uint8_t* ordem, int n) {
    uint32_t* d = tela_ + e.y * kLargura;
    const uint16_t bld = e.reg[BLDCNT];
    const uint32_t eva = std::min(16, e.reg[BLDALPHA] & 31), evb = std::min(16, e.reg[BLDALPHA] >> 8 & 31),
                   evy = std::min(16, e.reg[BLDY] & 31);
    const bool sprites = e.reg[DISPCNT] & 0x1000;
    const uint16_t fundo = cor(0);
    uint8_t prio[4] = {};
    for (int k = 0; k < n; k++) prio[k] = e.reg[BGCNT + ordem[k]] & 3;
    const uint32_t* const lut = tabela_rgb().v;
    // D-180: sem efeito de cor nesta linha (BLDCNT sem modo e nenhum sprite semitransparente à vista), só a camada de
    // cima de cada ponto importa: o mesmo resultado, sem procurar a segunda camada nem misturar.
    bool semi = false;
    if (sprites)
        for (int x = x0; x < x1 && !semi; x++) semi = (e.obj_info[x] & 4) && !(e.obj_cor[x] & kNada) && (jan_[x] & 16);
    if ((bld >> 6 & 3) == 0 && !semi) {
        const uint16_t* camada[4] = {};
        for (int k = 0; k < n; k++) camada[k] = bg_[ordem[k]];
        for (int x = x0; x < x1; x++) {
            const uint8_t j = jan_[x];
            const bool obj = sprites && (j & 16) && !(e.obj_cor[x] & kNada);
            const int po = e.obj_info[x] & 3;
            uint32_t f = fundo;
            int k = 0;
            for (; k < n; k++) {
                if (obj && po <= prio[k]) break;
                const uint16_t v = camada[k][x];
                if ((j >> ordem[k] & 1) && !(v & kNada)) {
                    f = v;
                    goto pronto;
                }
            }
            if (obj) f = e.obj_cor[x];
        pronto:
            d[x] = lut[f];
        }
        return;
    }
    for (int x = x0; x < x1; x++) {
        const uint8_t j = jan_[x];
        uint32_t c[2] = {fundo, fundo}, t[2] = {5, 5};
        int q = 0;
        bool obj = sprites && (j & 16) && !(e.obj_cor[x] & kNada);
        const int po = e.obj_info[x] & 3;
        for (int k = 0; k <= n && q < 2; k++) {
            if (obj && (k == n || po <= prio[k])) {
                c[q] = e.obj_cor[x], t[q++] = 4;
                obj = false;
                if (q == 2) break;
            }
            if (k == n) break;
            const uint32_t b = ordem[k];
            if (!(j >> b & 1) || (bg_[b][x] & kNada)) continue;
            c[q] = bg_[b][x], t[q++] = b;
        }
        uint32_t modo = bld >> 6 & 3;
        const bool alvo2 = bld >> (8 + t[1]) & 1;
        bool efeito = (j & 32) && (bld >> t[0] & 1);
        if (t[0] == 4 && (e.obj_info[x] & 4) && alvo2) modo = 1, efeito = true;
        uint32_t f = c[0];
        if (efeito) {
            if (modo == 1 && alvo2) f = misturar(c[0], c[1], eva, evb);
            else if (modo == 2) f = misturar(c[0], 0x7FFF & ~c[0], 16, evy);
            else if (modo == 3) f = misturar(c[0], 0, 16 - evy, 0);
        }
        d[x] = lut[f];
    }
}

void Ppu::desenhar_ate(int x1) {
    if (e.y >= kAltura || x1 <= e.x) return;
    x1 = std::min(x1, kLargura);
    const int x0 = e.x;
    e.x = (int16_t)x1;
    if (sem_imagem) return;
    const uint16_t dc = e.reg[DISPCNT];
    if (dc & 0x80) {  // apagada à força: branco
        std::fill(tela_ + e.y * kLargura + x0, tela_ + e.y * kLargura + x1, 0xFFFFFFFFu);
        return;
    }
    const int modo = dc & 7;
    uint8_t ordem[4];
    int n = 0;
    for (int p = 0; p < 4; p++)
        for (int b = 0; b < 4; b++) {
            if ((e.reg[BGCNT + b] & 3) != p || !((dc & e.hist[0]) >> (8 + b) & 1)) continue;
            if (modo > 5 || (modo >= 3 && b != 2) || (modo == 2 && b < 2) || (modo == 1 && b == 3)) continue;
            ordem[n++] = (uint8_t)b;
        }
    for (int k = 0; k < n; k++) {
        const int b = ordem[k];
        if (modo && b >= 2) fundo_afim(b, modo, x0, x1);
        else fundo_texto(b, x0, x1);
    }
    janelas(x0, x1);
    compor(x0, x1, ordem, n);
}

}  // namespace rhemu::gba
