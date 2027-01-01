#include "gpu.hpp"

#include <algorithm>
#include <cstring>

#include "tempos.hpp"

namespace rhemu::ps1 {

void Gpu::reiniciar() {
    std::memset(static_cast<void*>(&e), 0, sizeof e);
    desenho.reiniciar();
    e.desligada = true;
    e.x1 = 512, e.x2 = 512 + 256 * 10, e.y1 = 16, e.y2 = 256;
    e.larg = 320, e.alt = 240;
    std::fill_n(tela_, kLargMax * kAltMax, 0u);
    calcular_proxima();
}

// ---------------------------------------------------------------- tempo

void Gpu::calcular_proxima() {
    uint64_t q = e.q_linha + tamanho_linha();
    if (!e.em_hblank) q = std::min<uint64_t>(q, e.q_linha + 4ull * e.x2);
    prox_ = cpu_de(q);
}

void Gpu::andar_eventos(uint64_t t) {
    while (t >= prox_) {
        const uint64_t te = prox_;
        const uint64_t fim = e.q_linha + tamanho_linha();
        if (!e.em_hblank) {
            e.em_hblank = true;
            tempos_.borda_h(true, te);
            if (cpu_de(fim) > te) {
                calcular_proxima();
                continue;
            }
        }
        mostrar_linha();
        e.q_linha = fim;
        e.em_hblank = false;
        tempos_.borda_h(false, te);
        fim_de_linha();
        calcular_proxima();
    }
}

void Gpu::fim_de_linha() {
    const uint64_t t = cpu_de(e.q_linha);
    if (++e.linha >= total_linhas()) {
        e.linha = 0;
        if (e.modo_tela & 0x20) e.campo = !e.campo;
    }
    if (e.linha == e.y1) {
        tempos_.borda_v(false, t);
        e.em_vblank = false;
        irq_.baixar(IrqVblank);
    }
    if (e.linha == e.y2 && !e.em_vblank) {
        e.campo_tela = (e.modo_tela & 0x20) ? !e.campo : false;
        tempos_.borda_v(true, t);
        e.em_vblank = true;
        irq_.subir(IrqVblank);
    }
    if (e.linha == (pal() ? 291 : 256)) e.quadros++;
}

uint64_t Gpu::proximo_vblank() const {
    const uint64_t q = pal() ? 13624 : 13650;
    const uint32_t tot = total_linhas();
    if (e.y2 >= tot) return ~0ull;
    if (e.linha < e.y2) return cpu_de(e.q_linha + (e.y2 - e.linha) * q);
    const uint64_t n = (uint64_t)(tot > e.linha ? tot - e.linha : 1) + e.y2;
    return cpu_de(e.q_linha + n * q - (e.modo_tela & 0x20 ? q / 2 : 0));
}

uint64_t Gpu::proximo_quadro() const {
    const uint64_t q = pal() ? 13624 : 13650;
    const uint32_t f = pal() ? 291 : 256, tot = total_linhas();
    if (e.linha < f) return cpu_de(e.q_linha + (f - e.linha) * q);
    const uint64_t n = (uint64_t)(tot > e.linha ? tot - e.linha : 1) + f;
    return cpu_de(e.q_linha + n * q - (e.modo_tela & 0x20 ? q / 2 : 0));
}

uint64_t Gpu::quando_hblank(uint32_t n) const {
    const uint64_t q = pal() ? 13624 : 13650;
    return cpu_de(e.q_linha + (n - (e.em_hblank ? 0 : 1)) * q + std::min<uint64_t>(4ull * e.x2, q));
}

// ---------------------------------------------------------------- imagem

// A janela da saída é a área padrão do console: 2.560 ciclos por 240 linhas (NTSC) ou 256 (PAL).
void Gpu::mostrar_linha() {
    const int32_t y0 = pal() ? 35 : 16, altura = pal() ? 256 : 240;
    const int32_t s = (int32_t)e.linha - y0;
    if (s < 0 || s >= altura) return;
    const uint32_t div = divisor();
    const int32_t larg = div == 10 ? 256 : div == 8 ? 320 : div == 7 ? 368 : div == 5 ? 512 : 640;
    if (s == 0) {
        const uint16_t alt = (uint16_t)(entrelaca() ? altura * 2 : altura);
        if (alt != e.alt || larg != e.larg) std::fill_n(tela_, kLargMax * kAltMax, 0u);
        e.larg = (uint16_t)larg;
        e.alt = alt;
        e.entrelacada = entrelaca();
        pulou_ = false;
        if (pulo && pulo->ligado() && !e.desligada) {
            const uint32_t t = da_tela(e.inicio_x, e.inicio_y), eu = (uint32_t)e.inicio_y << 10 | e.inicio_x;
            if (t == PuloTrocas::kFora) pulo->mostra(eu);
            pulou_ = !pulo->vale(t == PuloTrocas::kFora ? eu : t);
        }
    }
    if (pulou_) return;
    const bool dupla = e.entrelacada;
    uint32_t* d = &tela_[(dupla ? s * 2 + (e.campo_tela ? 1 : 0) : s) * kLargMax];
    uint32_t linha[kLargMax] = {};
    if (!e.desligada && e.linha >= e.y1 && e.linha < e.y2 && e.x2 > e.x1) {
        const int32_t n = (((e.x2 - e.x1) / (int32_t)div) + 2) & ~3;
        const int32_t x0 = ((int32_t)e.x1 - (div == 7 ? 600 : 608)) / (int32_t)div;
        const uint32_t r = e.linha - e.y1;
        const uint32_t y = (e.inicio_y + (entrelaca() ? r * 2 + e.campo_tela : r)) & 511;
        const uint16_t* v = &desenho.e.vram[y * Desenho::kLarg];
        const int32_t a = std::max(0, x0), b = std::min(larg, x0 + n);
        if (e.modo_tela & 0x10) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(v);
            for (int32_t x = a; x < b; x++) {
                const uint32_t o = e.inicio_x * 2u + (uint32_t)(x - x0) * 3;
                linha[x] = (uint32_t)p[o & 2047] << 16 | (uint32_t)p[(o + 1) & 2047] << 8 | p[(o + 2) & 2047];
            }
        } else {
            for (int32_t x = a; x < b; x++) {
                const uint32_t c = v[(e.inicio_x + (uint32_t)(x - x0)) & 1023];
                const uint32_t rgb = (c & 31) << 19 | (c >> 5 & 31) << 11 | (c >> 10 & 31) << 3;
                linha[x] = rgb | (rgb >> 5 & 0x070707);
            }
        }
    }
    if (larg == e.larg) {
        std::memcpy(d, linha, sizeof(uint32_t) * (size_t)larg);
    } else {
        for (int32_t x = 0; x < e.larg; x++) d[x] = linha[x * larg / e.larg];
    }
}

// ---------------------------------------------------------------- GP0

namespace {
int palavras(uint8_t c) {
    if (c == 0x02) return 3;
    if (c >= 0x20 && c < 0x40) {
        const int v = c & 8 ? 4 : 3, t = c & 4 ? 1 : 0;
        return c & 16 ? v * (2 + t) : 1 + v * (1 + t);
    }
    if (c >= 0x40 && c < 0x60) return c & 16 ? 4 : 3;
    if (c >= 0x60 && c < 0x80) return 2 + (c & 4 ? 1 : 0) + ((c >> 3 & 3) == 0 ? 1 : 0);
    if (c >= 0x80 && c < 0xA0) return 4;
    if (c >= 0xA0 && c < 0xE0) return 3;
    return 1;
}
void ponto(Vertice& v, uint32_t w) {
    v.x = com_sinal11((int32_t)w);
    v.y = com_sinal11((int32_t)(w >> 16));
}
void cor(Vertice& v, uint32_t w) { v.r = w & 255, v.g = w >> 8 & 255, v.b = w >> 16 & 255; }
void tex(Vertice& v, uint32_t w) { v.u = w & 255, v.v = w >> 8 & 255; }
}  // namespace

Comando Gpu::base(uint8_t cmd) const {
    Comando c;
    c.cmd = cmd;
    c.pontilhar = e.pagina >> 9 & 1;
    c.uma_linha_sim = entrelaca() && !(e.pagina >> 10 & 1);
    c.linha_na_tela = linha_na_tela();
    c.mistura = e.pagina >> 5 & 3;
    c.prof = e.pagina >> 7 & 3;
    c.confere_mascara = e.confere_mascara;
    c.poe_mascara = e.poe_mascara;
    c.vira_x = e.pagina >> 12 & 1;
    c.vira_y = e.pagina >> 13 & 1;
    c.ax1 = e.area1 & 1023, c.ay1 = e.area1 >> 10 & 1023;
    c.ax2 = e.area2 & 1023, c.ay2 = e.area2 >> 10 & 1023;
    c.dx = com_sinal11((int32_t)e.desloc), c.dy = com_sinal11((int32_t)(e.desloc >> 11));
    c.pag_x = (e.pagina & 15) << 6;
    c.pag_y = (e.pagina >> 4 & 1) << 8 | (e.pagina >> 11 & 1) << 9;
    c.pal_x = e.pal_x, c.pal_y = e.pal_y;
    const uint32_t mx = e.janela & 31, my = e.janela >> 5 & 31, ox = e.janela >> 10 & 31, oy = e.janela >> 15 & 31;
    c.jan_mx = (uint8_t)~(mx * 8), c.jan_my = (uint8_t)~(my * 8);
    c.jan_ox = (uint8_t)((ox & mx) * 8), c.jan_oy = (uint8_t)((oy & my) * 8);
    return c;
}

void Gpu::ocupar(uint32_t ciclos, uint64_t t) {
    e.fila_ate = std::max(e.ocupada, quartos(t));
    e.ocupada = e.fila_ate + 4ull * ciclos;
}

// D-476: o buffer da tela em que está o ponto (x, y) da VRAM.
uint32_t Gpu::da_tela(uint32_t x, uint32_t y) const {
    const uint32_t div = divisor();
    uint32_t l = div == 10 ? 256 : div == 8 ? 320 : div == 7 ? 368 : div == 5 ? 512 : 640;
    if (e.modo_tela & 0x10) l = l * 3 / 2;
    const uint32_t a = (e.y2 > e.y1 ? e.y2 - e.y1 : 240u) * (entrelaca() ? 2 : 1);
    return pulo->achar([&](uint32_t t) {   // com folga em cima e à esquerda: há jogos que mostram a tela alguns pontos adiante
        const uint32_t tx = t & 1023, ty = t >> 10;
        return x + 8 >= tx && x < tx + l && y + 16 >= ty && y < ty + a;
    });
}
void Gpu::chegou_imagem(uint32_t x, uint32_t y, uint32_t l, uint32_t a) {
    if (!pulo || !pulo->ligado()) return;
    const uint32_t t = da_tela(x, y);
    if (t != PuloTrocas::kFora) pulo->escreveu(t, std::min(PuloTrocas::kInteira, l * a * 4 / 75u));   // 320x240 = 4096
}

void Gpu::desenhar(Comando& c, uint64_t t) {
    ocupar(Desenho::custo(c), t);
    if (pulo && pulo->ligado()) {
        const uint32_t d = c.cmd == 0x02 ? da_tela((uint32_t)c.v[0].x, (uint32_t)c.v[0].y) : da_tela((uint32_t)c.ax1, (uint32_t)c.ay1);
        if (d != PuloTrocas::kFora && !pulo->pinta(d)) return desenho.so_paleta(c);
    }
    desenho.executar(c);
}

// Os polígonos com textura trocam a página do E1 (bits 0–8 e 11).
void Gpu::pagina_da_textura(uint32_t v) {
    e.pagina = (uint16_t)((e.pagina & ~0x9FFu) | (v >> 16 & 0x1FF) | (e.y2_liga ? v >> 16 & 0x800 : 0));
}

void Gpu::subir_linha(uint32_t n) {
    uint16_t* l = &desenho.e.vram[((e.cy + e.py) & 511) * Desenho::kLarg];
    const uint16_t m = e.poe_mascara ? 0x8000 : 0;
    for (uint32_t k = 0; k < n; k++) {
        uint16_t& d = l[(e.cx + k) & 1023];
        if (!(e.confere_mascara && (d & 0x8000))) d = e.linha_copia[k] | m;
    }
}

void Gpu::copiar_vram() {
    const uint32_t sx = e.fila[1] & 0xFFFF, sy = e.fila[1] >> 16, dx = e.fila[2] & 0xFFFF, dy = e.fila[2] >> 16;
    uint32_t l = e.fila[3] & 1023, a = e.fila[3] >> 16 & 511;
    if (!l) l = 1024;
    if (!a) a = 512;
    uint16_t* v = desenho.e.vram;
    const uint16_t m = e.poe_mascara ? 0x8000 : 0;
    // A GPU copia em pedaços de 128 pontos: com origem e destino um em cima do outro isso aparece.
    for (uint32_t y = 0; y < a; y++)
        for (uint32_t x = 0; x < l; x += 128) {
            uint16_t b[128];
            const uint32_t n = std::min(128u, l - x);
            const uint16_t* o = &v[((y + sy) & 511) * Desenho::kLarg];
            uint16_t* d = &v[((y + dy) & 511) * Desenho::kLarg];
            for (uint32_t k = 0; k < n; k++) b[k] = o[(x + k + sx) & 1023];
            for (uint32_t k = 0; k < n; k++) {
                uint16_t& p = d[(x + k + dx) & 1023];
                if (!(e.confere_mascara && (p & 0x8000))) p = b[k] | m;
            }
        }
}

void Gpu::gp0(uint32_t v, uint64_t t) {
    if (e.modo == DaVram) {
        if (e.esperando < 64) e.espera[e.esperando++] = v;
        return;
    }
    executar(v, t);
}

void Gpu::executar(uint32_t v, uint64_t t) {
    if (e.modo == ParaVram) {
        for (int k = 0; k < 2; k++, v >>= 16) {
            e.meia = k == 1 && e.px == 0;
            e.linha_copia[e.px] = (uint16_t)v;
            if (++e.px >= e.cl) {
                e.meia = false;
                subir_linha(e.cl);
                e.px = 0;
                if (++e.py >= e.ca) {
                    e.py = 0;
                    e.modo = Normal;
                    break;
                }
            }
        }
        return;
    }
    if (!e.na_fila) {
        const uint8_t c = (uint8_t)(v >> 24);
        switch (c) {
            case 0x01: desenho.esquecer_paleta(); return;
            case 0x1F:
                e.irq = true;
                irq_.subir(IrqGpu);
                return;
            case 0xE1: e.pagina = (uint16_t)((v & 0x37FF) | (e.y2_liga ? v & 0x800 : 0)); return;
            case 0xE2: e.janela = v & 0xFFFFF; return;
            case 0xE3: e.area1 = v & 0xFFFFF; return;
            case 0xE4: e.area2 = v & 0xFFFFF; return;
            case 0xE5: e.desloc = v & 0x3FFFFF; return;
            case 0xE6: e.poe_mascara = v & 1, e.confere_mascara = v >> 1 & 1; return;
            default: break;
        }
        if (c != 0x02 && !(c >= 0x20 && c < 0xE0)) return;
    }
    const uint8_t c = e.na_fila ? (uint8_t)(e.fila[0] >> 24) : (uint8_t)(v >> 24);
    const bool poli = c >= 0x40 && c < 0x60 && (c & 8);
    if (poli && e.polilinha && e.na_fila == 2 && (v & 0xF000F000u) == 0x50005000u) {
        e.na_fila = 0;
        e.polilinha = false;
        return;
    }
    e.fila[e.na_fila++] = v;
    const uint32_t* f = e.fila;
    if (c >= 0x2C && c < 0x40 && (c & 0xC) == 0xC && e.na_fila == (c & 16 ? 9 : 7)) pagina_da_textura(f[c & 16 ? 5 : 4]);
    if (e.na_fila < palavras(c)) return;

    if (c == 0x02) {
        Comando d = base(c);
        cor(d.v[0], f[0]);
        d.v[0].x = f[1] & 0x3F0, d.v[0].y = f[1] >> 16 & 511;
        d.larg = ((f[2] & 0x3FF) + 15) & ~15, d.alt = f[2] >> 16 & 511;
        desenhar(d, t);
    } else if (c < 0x40) {
        const bool tx = c & 4, sombra = c & 16;
        const int n = c & 8 ? 4 : 3;
        int k = 0;
        Vertice vs[4];
        uint32_t w[4] = {};
        for (int i = 0; i < n; i++) {
            if (i == 0 || sombra) cor(vs[i], f[k++]);
            else vs[i].r = vs[0].r, vs[i].g = vs[0].g, vs[i].b = vs[0].b;
            ponto(vs[i], f[k++]);
            if (tx) w[i] = f[k], tex(vs[i], f[k++]);
        }
        if (tx) {
            e.pal_x = (uint16_t)((w[0] >> 16 & 0x3F) << 4);
            e.pal_y = (uint16_t)(w[0] >> 22 & 0x1FF);
            if (n == 3) pagina_da_textura(w[1]);
        }
        Comando d = base(c);
        std::copy_n(vs, 4, d.v);
        desenhar(d, t);
    } else if (c < 0x60) {
        Comando d = base(c);
        const bool sombra = c & 16;
        cor(d.v[0], f[0]);
        cor(d.v[1], f[sombra ? 2 : 0]);
        ponto(d.v[0], f[1]);
        ponto(d.v[1], f[sombra ? 3 : 2]);
        desenhar(d, t);
        if (poli) {  // o fim deste trecho é o começo do próximo
            if (sombra) e.fila[0] = (e.fila[0] & 0xFF000000u) | (f[2] & 0xFFFFFF), e.fila[1] = f[3];
            else e.fila[1] = f[2];
            e.na_fila = 2;
            e.polilinha = true;
            return;
        }
    } else if (c < 0x80) {
        const int tipo = c >> 3 & 3;
        if (c & 4) {
            e.pal_x = (uint16_t)((f[2] >> 16 & 0x3F) << 4);
            e.pal_y = (uint16_t)(f[2] >> 22 & 0x1FF);
        }
        Comando d = base(c);
        cor(d.v[0], f[0]);
        ponto(d.v[0], f[1]);
        if (c & 4) tex(d.v[0], f[2]);
        if (tipo == 0) {
            const uint32_t s = f[c & 4 ? 3 : 2];
            d.larg = s & 0x3FF, d.alt = s >> 16 & 0x1FF;
        } else {
            d.larg = d.alt = tipo == 1 ? 1 : tipo == 2 ? 8 : 16;
        }
        desenhar(d, t);
    } else if (c < 0xA0) {
        uint32_t l = f[3] & 1023, a = f[3] >> 16 & 511;
        if (!l) l = 1024;
        if (!a) a = 512;
        constexpr double k = 53693175.0 / 33868800.0;
        ocupar((uint32_t)((50.0 + 21.0 * a) * k + (double)l * a * (2.172 - 21.0 * k / 256.0)), t);
        copiar_vram();
        chegou_imagem(f[2] & 1023, f[2] >> 16 & 511, l, a);
    } else {
        e.cx = f[1] & 1023, e.cy = f[1] >> 16 & 511;
        e.cl = f[2] & 1023, e.ca = f[2] >> 16 & 511;
        if (!e.cl) e.cl = 1024;
        if (!e.ca) e.ca = 512;
        e.px = e.py = 0;
        e.meia = false;
        e.modo = c < 0xC0 ? ParaVram : DaVram;
        if (e.modo == ParaVram) chegou_imagem(e.cx, e.cy, e.cl, e.ca);
        e.esperando = 0;
    }
    e.na_fila = 0;
}

uint32_t Gpu::ler_gp0(uint64_t t) {
    if (e.modo != DaVram) return e.lido;
    const bool impar = (e.cl * e.ca) & 1, ultima = e.py == e.ca - 1;
    uint32_t v = 0;
    for (int k = 0; k < 2; k++) {
        v |= (uint32_t)desenho.e.vram[((e.cy + e.py) & 511) * Desenho::kLarg + ((e.cx + e.px) & 1023)] << (16 * k);
        if (++e.px >= e.cl + (impar && ultima ? 1 : 0)) {
            e.px = 0;
            if (++e.py >= e.ca) {
                e.py = 0;
                e.modo = Normal;
                break;
            }
        }
    }
    e.lido = v;
    if (e.modo == Normal) {
        const uint8_t n = e.esperando;
        e.esperando = 0;
        for (uint8_t k = 0; k < n; k++) gp0(e.espera[k], t);
    }
    return v;
}

// ---------------------------------------------------------------- GP1

bool Gpu::pede_dma(uint64_t t) const {
    switch (e.dma_dir) {
        case 1: return quartos(t) >= e.fila_ate;
        case 2: return fila_vazia(t);
        case 3: return e.modo == DaVram;
        default: return false;
    }
}

uint32_t Gpu::estado(uint64_t t) const {
    uint32_t v = e.pagina & 0x7FF;
    v |= (uint32_t)e.poe_mascara << 11 | (uint32_t)e.confere_mascara << 12;
    v |= (uint32_t)!e.campo << 13;
    v |= (uint32_t)(e.modo_tela >> 7 & 1) << 14;
    v |= (uint32_t)(e.pagina >> 11 & 1) << 15;
    v |= (uint32_t)(e.modo_tela >> 6 & 1) << 16;
    v |= (uint32_t)(e.modo_tela & 0x3F) << 17;
    v |= (uint32_t)e.desligada << 23 | (uint32_t)e.irq << 24;
    v |= (uint32_t)pede_dma(t) << 25;
    v |= (uint32_t)(e.modo == Normal && !e.na_fila && quartos(t) >= e.ocupada) << 26;
    v |= (uint32_t)(e.modo == DaVram) << 27;
    v |= (uint32_t)fila_vazia(t) << 28;
    v |= (uint32_t)e.dma_dir << 29;
    v |= (uint32_t)linha_na_tela() << 31;
    return v;
}

void Gpu::limpar_fila() {
    if (e.modo == ParaVram) subir_linha((uint32_t)e.px - (e.meia ? 1u : 0u));
    e.na_fila = 0;
    e.polilinha = false;
    e.esperando = 0;
    e.px = e.py = 0;
    e.meia = false;
    e.modo = Normal;
    e.fila_ate = 0;  // o que esperava na fila é esquecido; o desenho em andamento termina
}

void Gpu::gp1(uint32_t v, uint64_t t) {
    uint32_t c = v >> 24 & 0x3F;
    if ((v >> 24 & 0x30) != 0x10) c = v >> 24;
    const uint32_t d = v & 0xFFFFFF;
    auto trocar_modo = [&](uint8_t m) {
        // Troca NTSC/PAL no meio: o relógio muda, a posição na tela continua.
        const uint64_t q = quartos(t);
        e.base_q = q;
        e.base_cpu = t;
        e.modo_tela = m;
    };
    switch (c) {
        case 0x00: {
            e.modo = Normal;
            limpar_fila();
            e.pagina = 0;
            e.janela = e.area1 = e.area2 = e.desloc = 0;
            e.poe_mascara = e.confere_mascara = false;
            e.irq = false;
            irq_.baixar(IrqGpu);
            e.desligada = true;
            e.dma_dir = 0;
            e.inicio_x = e.inicio_y = 0;
            e.x1 = 512, e.x2 = 512 + 256 * 10, e.y1 = 16, e.y2 = 256;
            trocar_modo(0);
            desenho.esquecer_paleta();
            calcular_proxima();
            break;
        }
        case 0x01: limpar_fila(); break;
        case 0x02:
            e.irq = false;
            irq_.baixar(IrqGpu);
            break;
        case 0x03: e.desligada = d & 1; break;
        case 0x04: e.dma_dir = d & 3; break;
        case 0x05:
            e.inicio_x = d & 0x3FE;
            e.inicio_y = d >> 10 & 0x1FF;
            break;
        case 0x06:
            e.x1 = d & 0xFFF, e.x2 = d >> 12 & 0xFFF;
            calcular_proxima();
            break;
        case 0x07: e.y1 = d & 0x3FF, e.y2 = d >> 10 & 0x3FF; break;
        case 0x08:
            trocar_modo((uint8_t)d);
            calcular_proxima();
            break;
        case 0x09: e.y2_liga = d & 1; break;
        case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
        case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
            switch (d & 15) {
                case 2: e.lido = (e.lido & 0xFFF00000u) | e.janela; break;
                case 3: e.lido = (e.lido & 0xFFF00000u) | e.area1; break;
                case 4: e.lido = (e.lido & 0xFFF00000u) | e.area2; break;
                case 5: e.lido = (e.lido & 0xFFC00000u) | e.desloc; break;
                case 7: e.lido = 2; break;
                case 8: e.lido = 0; break;
                default: break;
            }
            break;
        default: break;
    }
}

}  // namespace rhemu::ps1
