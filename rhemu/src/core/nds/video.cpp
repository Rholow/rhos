#include "video.hpp"

#include <algorithm>
#include <atomic>

namespace rhemu::nds {

// ------------------------------------------------------------------ VRAM
void Vram::reiniciar() {
    std::memset(&e, 0, sizeof e);
    refazer();
}
void Vram::por(Visao v, uint32_t p, int banco, uint32_t dentro) {
    if (p >= kPaginasVisao[v]) return;
    uint8_t* m = e.mem + kBase[banco] + dentro;
    if (!quais_[v][p]) {
        pag_[v][p] = m;
    } else if (njunta_ < 4) {   // dois bancos no mesmo lugar: a leitura junta os bits (nenhum jogo depende; é o que o console faz)
        uint8_t* j = junta_[njunta_++];
        for (int k = 0; k < 0x4000; k++) j[k] = pag_[v][p][k] | m[k];
        pag_[v][p] = j;
    }
    quais_[v][p] |= (uint16_t)(1u << banco);
}
bool Vram::controle(int b, uint8_t v) {
    static const uint8_t kMasc[9] = {0x9B, 0x9B, 0x9F, 0x9F, 0x87, 0x9F, 0x9F, 0x83, 0x83};
    if (e.cnt[b] == (v & kMasc[b])) return false;
    e.cnt[b] = v & kMasc[b];
    return true;
}
void Vram::texturas_mudaram() {
    static std::atomic<uint32_t> conta{0};   // um número por conteúdo, mesmo entre duas Vram
    versao_tex_ = ++conta;
}
void Vram::refazer() {
    uint8_t* antes[38];
    std::memcpy(antes, pag_[VisTex], 32 * sizeof *antes), std::memcpy(antes + 32, pag_[VisTexPal], 6 * sizeof *antes);
    for (int v = 0; v < kVisoes; v++)
        for (uint32_t p = 0; p < kMaxPaginas; p++) pag_[v][p] = vazia_, quais_[v][p] = 0;
    njunta_ = 0;
    for (int b = 0; b < 9; b++) {
        const uint8_t c = e.cnt[b];
        if (!(c & 0x80)) continue;
        const uint32_t mst = c & 7, ofs = c >> 3 & 3, n = kTam[b] >> 14;
        const auto liga = [&](Visao v, uint32_t p0, uint32_t quantas) { for (uint32_t k = 0; k < quantas; k++) por(v, p0 + k, b, k << 14); };
        const uint32_t fg = (ofs & 1) + (ofs >> 1) * 4;   // F e G: 16 KB em 0, 1, 4 ou 5
        if (mst == 0) { liga(VisLcdc, kBase[b] >> 14, n); continue; }
        switch (b) {
            case 0: case 1: case 2: case 3:
                if (mst == 1) liga(VisABg, ofs * 8, 8);
                else if (mst == 2 && b < 2) liga(VisAObj, (ofs & 1) * 8, 8);
                else if (mst == 2) liga(VisArm7, (ofs & 1) * 8, 8);
                else if (mst == 3) liga(VisTex, ofs * 8, 8);
                else if (mst == 4 && b == 2) liga(VisBBg, 0, 8);
                else if (mst == 4 && b == 3) liga(VisBObj, 0, 8);
                break;
            case 4:
                if (mst == 1) liga(VisABg, 0, 4);
                else if (mst == 2) liga(VisAObj, 0, 4);
                else if (mst == 3) liga(VisTexPal, 0, 4);
                else if (mst == 4) liga(VisABgExt, 0, 2);
                break;
            case 5: case 6:
                if (mst == 1) liga(VisABg, fg, 1), liga(VisABg, fg + 2, 1);        // aparece repetido 32 KB adiante
                else if (mst == 2) liga(VisAObj, fg, 1), liga(VisAObj, fg + 2, 1);
                else if (mst == 3) liga(VisTexPal, fg, 1);
                else if (mst == 4) liga(VisABgExt, ofs & 1, 1);
                else if (mst == 5) liga(VisAObjExt, 0, 1);
                break;
            case 7:
                if (mst == 1) liga(VisBBg, 0, 2), liga(VisBBg, 4, 2);
                else if (mst == 2) liga(VisBBgExt, 0, 2);
                break;
            case 8:
                if (mst == 1) liga(VisBBg, 2, 1), liga(VisBBg, 3, 1), liga(VisBBg, 6, 1), liga(VisBBg, 7, 1);
                else if (mst == 2) for (uint32_t k = 0; k < 8; k++) liga(VisBObj, k, 1);
                else if (mst == 3) liga(VisBObjExt, 0, 1);
                break;
        }
    }
    if (njunta_ || std::memcmp(antes, pag_[VisTex], 32 * sizeof *antes) || std::memcmp(antes + 32, pag_[VisTexPal], 6 * sizeof *antes)) texturas_mudaram();
}
void Vram::esc(Visao v, uint32_t a, uint32_t val, uint32_t larg) {
    const uint32_t p = a >> 14, nb = larg / 8, o = a & 0x3FFF & ~(nb - 1);
    uint16_t q = quais_[v][p];
    if (!q) return;
    mudou = true;
    if (!(q & (q - 1))) {
        std::memcpy(pag_[v][p] + o, &val, nb);
        suja[(uint32_t)(pag_[v][p] + o - e.mem) >> 12] = 1;
        return;
    }
    for (int b = 0; b < 9; b++) {   // vai para todos os que estão ali
        if (!(q >> b & 1)) continue;
        uint32_t dentro = v == VisLcdc ? (p << 14) - kBase[b] : (p << 14) & (kTam[b] - 1);
        std::memcpy(e.mem + kBase[b] + dentro + o, &val, nb);
        suja[(kBase[b] + dentro + o) >> 12] = 1;
    }
    std::memcpy(pag_[v][p] + o, &val, nb);
}

// ------------------------------------------------------------------ registradores
uint32_t Motor2d::ler(uint32_t o) const {
    switch (o) {
        case 0x00: return e.dispcnt & 0xFFFF;
        case 0x02: return e.dispcnt >> 16;
        case 0x08: case 0x0A: case 0x0C: case 0x0E: return e.bg[(o - 8) / 2];
        case 0x48: return e.winin;
        case 0x4A: return e.winout;
        case 0x50: return e.bldcnt;
        case 0x52: return e.bldalpha;
        case 0x6C: return e.mbright;
    }
    return 0;
}
void Motor2d::esc(uint32_t o, uint16_t v, uint16_t m) {
    const auto troca = [&](uint16_t& r, uint16_t vale) { r = (uint16_t)((r & ~(m & vale)) | (v & m & vale)); };
    if (o < 4) {
        const uint32_t s = o * 8, mm = (uint32_t)m << s & (a_ ? 0xFFFFFFFF : 0xC0B1FFF7);
        e.dispcnt = (e.dispcnt & ~mm) | ((uint32_t)v << s & mm);
        return;
    }
    if (o >= 0x08 && o < 0x10) return troca(e.bg[(o - 8) / 2], 0xFFFF);
    if (o >= 0x10 && o < 0x20) {
        auto* rolagem = o & 2 ? e.vofs : e.hofs;   // em dois passos: ver a P-22
        return troca(rolagem[(o - 0x10) / 4], 0x1FF);
    }
    if (o >= 0x20 && o < 0x40) {
        Afim& r = e.ref[(o - 0x20) / 16];
        switch (o & 15) {
            case 0: case 2: case 4: case 6: {
                int16_t& x = (&r.pa)[(o & 15) / 2];
                x = (int16_t)((x & ~m) | (v & m));
                return;
            }
        }
        int32_t& x = (o & 15) < 12 ? r.x : r.y;
        const uint32_t s = (o & 2) * 8, mm = (uint32_t)m << s;
        x = (int32_t)(((uint32_t)x & ~mm) | (uint32_t)v << s) << 4 >> 4;
        ((o & 15) < 12 ? r.xi : r.yi) = x;
        return;
    }
    switch (o) {
        case 0x40: case 0x42: return troca(e.winh[(o - 0x40) / 2], 0xFFFF);
        case 0x44: case 0x46: return troca(e.winv[(o - 0x44) / 2], 0xFFFF);
        case 0x48: return troca(e.winin, 0x3F3F);
        case 0x4A: return troca(e.winout, 0x3F3F);
        case 0x4C: return troca(e.mosaico, 0xFFFF);
        case 0x50: return troca(e.bldcnt, 0x3FFF);
        case 0x52: return troca(e.bldalpha, 0x1F1F);
        case 0x54: return troca(e.bldy, 0x1F);
        case 0x6C: return troca(e.mbright, 0xC01F);
    }
}
void Motor2d::comecar_quadro() {
    for (Afim& r : e.ref) r.xi = r.x, r.yi = r.y;
}
void Motor2d::fim_linha() {
    for (Afim& r : e.ref) r.xi += r.pb, r.yi += r.pd;
}

// ------------------------------------------------------------------ planos
// As linhas saem em 15 bits (o bit 15 é o sexto bit do verde), com kTem onde há pixel.
constexpr uint32_t kTem = 0x10000;
void Motor2d::texto(int bg, int y, uint32_t* s) const {
    const uint16_t c = e.bg[bg];
    const Visao vis = a_ ? VisABg : VisBBg;
    const uint32_t masc = a_ ? 0x7FFFF : 0x1FFFF, tam = c >> 14, larg = tam & 1 ? 511 : 255, alt = tam & 2 ? 511 : 255;
    if (c & 0x40) y -= y % ((e.mosaico >> 4 & 15) + 1);
    const uint32_t yy = ((uint32_t)y + e.vofs[bg]) & alt, x0 = e.hofs[bg];
    uint32_t mapa = (c >> 8 & 31) * 0x800, letras = (c >> 2 & 15) * 0x4000;
    if (a_) mapa += (e.dispcnt >> 27 & 7) * 0x10000, letras += (e.dispcnt >> 24 & 7) * 0x10000;
    if (yy & 256) mapa += tam == 3 ? 0x1000 : 0x800;
    mapa += (yy >> 3 & 31) * 64;
    const bool c256 = c & 0x80, ext = e.dispcnt >> 30 & 1;
    const uint8_t* palext = nullptr;
    if (c256 && ext) {
        const uint32_t slot = (uint32_t)bg | (bg < 2 && (c & 0x2000) ? 2 : 0);
        palext = v_.pag(a_ ? VisABgExt : VisBBgExt, slot >> 1) + (slot & 1) * 0x2000;
    }
    const uint32_t bits = c256 ? 8 : 4;
    for (int x = -(int)(x0 & 7); x < 256; x += 8) {
        const uint32_t xx = (uint32_t)(x + (int)x0) & larg;
        const uint16_t t = v_.ler16(vis, (mapa + (xx >> 3 & 31) * 2 + (xx & 256 ? 0x800 : 0)) & masc);
        const uint32_t l = t & 0x800 ? 7 - (yy & 7) : yy & 7, a = (letras + (t & 0x3FF) * bits * 8 + l * bits) & masc;
        uint64_t d = 0;
        std::memcpy(&d, v_.pag(vis, a >> 14) + (a & 0x3FFF), bits);
        if (!d) { for (int k = std::max(0, -x); k < 8 && x + k < 256; k++) s[x + k] = 0; continue; }
        const uint8_t* pal = c256 ? (palext ? palext + (t >> 12) * 512 : pal_) : pal_ + (t >> 12) * 32;
        const uint32_t um = (1u << bits) - 1;
        for (int k = 0; k < 8; k++) {
            const int px = x + (t & 0x400 ? 7 - k : k);
            const uint32_t i = (uint32_t)(d >> (k * bits)) & um;
            if (px < 0 || px >= 256) continue;
            uint16_t cor;
            std::memcpy(&cor, pal + 2 * i, 2);
            s[px] = i ? cor | kTem : 0;
        }
    }
}
// tipo: 0 = mapa de 8 bits; 1 = mapa de 16 bits; 2 = bitmap de 256 cores; 3 = bitmap direto; 4 = bitmap grande (plano 2 no modo 6).
void Motor2d::afim(int bg, int tipo, uint32_t* s) const {
    const uint16_t c = e.bg[bg];
    const Afim& r = e.ref[bg - 2];
    const Visao vis = a_ ? VisABg : VisBBg;
    const uint32_t masc = a_ ? 0x7FFFF : 0x1FFFF, tam = c >> 14;
    int32_t x = r.xi, y = r.yi;
    if (c & 0x40) {
        // O mosaico na vertical repete a referência da primeira linha do bloco.
        const int n = (e.mosaico >> 4 & 15) + 1, volta = linha_ % n;
        x -= volta * r.pb, y -= volta * r.pd;
    }
    uint32_t base = (c >> 8 & 31) * (tipo >= 2 ? 0x4000 : 0x800), letras = (c >> 2 & 15) * 0x4000;
    uint32_t larg, alt;
    if (tipo < 2) {
        larg = alt = 128u << tam;
        if (a_) base += (e.dispcnt >> 27 & 7) * 0x10000, letras += (e.dispcnt >> 24 & 7) * 0x10000;
    } else if (tipo == 4) {
        base = 0, larg = tam & 1 ? 1024 : 512, alt = tam & 1 ? 512 : 1024;
    } else {
        static const uint16_t kL[4] = {128, 256, 512, 512}, kA[4] = {128, 256, 256, 512};
        larg = kL[tam], alt = kA[tam];
    }
    const bool volta = c & 0x2000, ext = tipo == 1 && (e.dispcnt >> 30 & 1);
    const uint8_t* palext = ext ? v_.pag(a_ ? VisABgExt : VisBBgExt, (uint32_t)bg >> 1) + (bg & 1) * 0x2000 : nullptr;
    for (int k = 0; k < 256; k++, x += r.pa, y += r.pc) {
        uint32_t px = (uint32_t)(x >> 8), py = (uint32_t)(y >> 8);
        if (volta) px &= larg - 1, py &= alt - 1;
        else if (px >= larg || py >= alt) { s[k] = 0; continue; }
        uint32_t i;
        const uint8_t* pal = pal_;
        if (tipo == 0) {
            const uint32_t t = v_.ler8(vis, (base + (py >> 3) * (larg >> 3) + (px >> 3)) & masc);
            i = v_.ler8(vis, (letras + t * 64 + (py & 7) * 8 + (px & 7)) & masc);
        } else if (tipo == 1) {
            const uint32_t t = v_.ler16(vis, (base + ((py >> 3) * (larg >> 3) + (px >> 3)) * 2) & masc);
            const uint32_t lx = t & 0x400 ? 7 - (px & 7) : px & 7, ly = t & 0x800 ? 7 - (py & 7) : py & 7;
            i = v_.ler8(vis, (letras + (t & 0x3FF) * 64 + ly * 8 + lx) & masc);
            if (palext) pal = palext + (t >> 12) * 512;
        } else if (tipo == 3) {
            const uint16_t v = v_.ler16(vis, (base + (py * larg + px) * 2) & masc);
            s[k] = v & 0x8000 ? (v & 0x7FFF) | kTem : 0;
            continue;
        } else {
            i = v_.ler8(vis, (base + py * larg + px) & masc);
        }
        uint16_t cor;
        std::memcpy(&cor, pal + 2 * i, 2);
        s[k] = i ? cor | kTem : 0;
    }
}

// ------------------------------------------------------------------ objetos
void Motor2d::objetos(int y) {
    static const uint8_t kTam[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}}, {{16, 8}, {32, 8}, {32, 16}, {64, 32}}, {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};
    std::memset(ocor_, 0, sizeof ocor_), std::memset(opri_, 4, sizeof opri_), std::memset(ojan_, 0, sizeof ojan_), std::memset(omos_, 0, sizeof omos_);
    tem_obj_ = tem_jan_obj_ = false;
    if (!(e.dispcnt & 0x1000)) return;
    const Visao vis = a_ ? VisAObj : VisBObj;
    const uint32_t masc = a_ ? 0x3FFFF : 0x1FFFF, disp = e.dispcnt;
    bool tem_mosaico = false;
    const int mh = (e.mosaico >> 8 & 15) + 1, mv = (e.mosaico >> 12 & 15) + 1;
    for (int n = 0; n < 128; n++) {
        uint16_t at[3];
        std::memcpy(at, oam_ + 8 * n, 6);
        const bool afim = at[0] & 0x100;
        if (!afim && (at[0] & 0x200)) continue;
        const uint32_t forma = at[0] >> 14, modo = at[0] >> 10 & 3;
        if (forma == 3) continue;
        const int w = kTam[forma][at[1] >> 14][0], h = kTam[forma][at[1] >> 14][1], dobra = afim && (at[0] & 0x200) ? 2 : 1, cw = w * dobra, ch = h * dobra;
        int ly = (y - (at[0] & 0xFF)) & 0xFF;
        if (ly >= ch) continue;
        const int x0 = (int)(at[1] << 23) >> 23;
        const int xa = std::max(0, -x0), xb = std::min(cw, 256 - x0);
        if (xa >= xb) continue;
        const bool mosaico = (at[0] & 0x1000) && modo != 2, c256 = at[0] & 0x2000;
        if (mosaico) ly = std::max(0, ly - y % mv), tem_mosaico = true;
        const uint32_t tile = at[2] & 0x3FF, prio = at[2] >> 10 & 3, pal = at[2] >> 12;
        if (modo == 3 && !pal) continue;   // bitmap com peso 0 não aparece
        // De onde vem o pixel (px, py) do objeto.
        uint32_t base, passo;               // endereço da linha de blocos 0 e quanto anda de uma para a outra
        if (modo == 3) {
            if ((disp & 0x60) == 0x60) continue;
            if (disp & 0x40) base = tile << (disp & 0x400000 ? 8 : 7), passo = (uint32_t)w * 2;
            else if (disp & 0x20) base = (tile & 31) * 16 + (tile >> 5) * 0x1000 , passo = 512;
            else base = (tile & 15) * 16 + (tile >> 4) * 0x800, passo = 256;
        } else if (disp & 0x10) {
            base = tile << (5 + (disp >> 20 & 3)), passo = (uint32_t)w * (c256 ? 8 : 4);
        } else {
            base = tile * 32, passo = 0x400;
        }
        const uint8_t* paleta = pal_ + 512 + (c256 ? 0 : pal * 32);
        if (c256 && (disp >> 31)) paleta = v_.pag(a_ ? VisAObjExt : VisBObjExt, 0) + pal * 512;
        const auto pixel = [&](int px, int py) -> uint32_t {
            if (modo == 3) {
                const uint16_t v = v_.ler16(vis, (base + (uint32_t)py * passo + (uint32_t)px * 2) & masc);
                return v & 0x8000 ? (v & 0x7FFF) | kTem : 0;
            }
            uint32_t a = base + (uint32_t)(py >> 3) * passo, i;
            if (c256) {
                a += (uint32_t)(px >> 3) * 64 + (uint32_t)(py & 7) * 8 + (uint32_t)(px & 7);
                i = v_.ler8(vis, a & masc);
            } else {
                a += (uint32_t)(px >> 3) * 32 + (uint32_t)(py & 7) * 4 + (uint32_t)(px >> 1 & 3);
                i = v_.ler8(vis, a & masc) >> (px & 1) * 4 & 15;
            }
            if (!i) return 0;
            uint16_t c;
            std::memcpy(&c, paleta + 2 * i, 2);
            return c | kTem;
        };
        const uint8_t mist = modo == 3 ? (uint8_t)(2 + pal) : modo == 1;
        const auto poe = [&](int x, uint32_t c) {
            if (modo == 2) {
                if (c) ojan_[x] = 1, tem_jan_obj_ = true;
                return;
            }
            // Onde ainda não há nada, o pixel transparente deixa a prioridade e a marca de mosaico para a passada do fim.
            if (c ? (!ocor_[x] || prio < opri_[x]) : !ocor_[x]) opri_[x] = (uint8_t)prio, omos_[x] = mosaico, ocor_[x] = c, omist_[x] = mist, tem_obj_ |= c != 0;
        };
        if (afim) {
            int16_t m[4];
            for (int k = 0; k < 4; k++) std::memcpy(&m[k], oam_ + 32 * (at[1] >> 9 & 31) + 6 + 8 * k, 2);
            for (int k = xa; k < xb; k++) {
                const int dx = k - cw / 2, dy = ly - ch / 2;
                const int px = ((m[0] * dx + m[1] * dy) >> 8) + w / 2, py = ((m[2] * dx + m[3] * dy) >> 8) + h / 2;
                if ((unsigned)px < (unsigned)w && (unsigned)py < (unsigned)h) poe(x0 + k, pixel(px, py));
            }
        } else {
            const int py = at[1] & 0x2000 ? h - 1 - ly : ly;
            for (int k = xa; k < xb; k++) poe(x0 + k, pixel(at[1] & 0x1000 ? w - 1 - k : k, py));
        }
    }
    if (!tem_mosaico || mh == 1) return;
    // O mosaico na horizontal é uma passada na linha pronta: o pixel guardado se repete até o próximo múltiplo da tela, até
    // um pixel sem mosaico ou até um de prioridade maior.
    for (int x = 1, g = 0; x < 256; x++) {
        if (x % mh == 0 || !omos_[x] || !omos_[g] || opri_[x] < opri_[g]) g = x;
        else ocor_[x] = ocor_[g], omist_[x] = omist_[g], opri_[x] = opri_[g], omos_[x] = 1;
    }
}

void Motor2d::andar_janelas(int y) {
    for (int k = 0; k < 2; k++) {   // o console liga e desliga a janela quando a linha bate com os limites
        if (y == e.winv[k] >> 8) e.janela_v[k] = 1;
        if (y == (e.winv[k] & 0xFF)) e.janela_v[k] = 0;
    }
}
void Motor2d::janelas(int y, uint8_t* w) {
    const uint32_t quais = e.dispcnt >> 13 & 7;
    andar_janelas(y);
    if (!quais) {
        std::memset(w, 0x3F, 256);
        return;
    }
    std::memset(w, e.winout & 0x3F, 256);
    if ((quais & 4) && tem_jan_obj_)
        for (int x = 0; x < 256; x++) if (ojan_[x]) w[x] = e.winout >> 8 & 0x3F;
    for (int k = 1; k >= 0; k--) {
        if (!(quais >> k & 1) || !e.janela_v[k]) continue;
        const uint8_t v = e.winin >> (8 * k) & 0x3F;
        const int a = e.winh[k] >> 8, b = e.winh[k] & 0xFF;
        if (a < b) std::memset(w + a, v, (size_t)(b - a));
        else if (a > b || a) std::memset(w + a, v, (size_t)(256 - a)), std::memset(w, v, (size_t)b);
    }
}

// ------------------------------------------------------------------ linha
void Motor2d::linha(int y, uint32_t* sai, const uint32_t* tres) {
    linha_ = y;
    if (e.dispcnt & 0x80) {
        for (int x = 0; x < 256; x++) sai[x] = 0x3F3F3F;
        uint8_t w[256];
        janelas(y, w);
        return;
    }
    objetos(y);
    alignas(16) uint8_t w[256];
    janelas(y, w);
    alignas(16) uint32_t c[4][256];
    alignas(16) uint32_t topo[256], baixo[256];
    enum : uint32_t { IdFundo = 32u << 24, IdObj = 16u << 24 };
    const uint32_t fundo = cor18(cor_pal(0)) | IdFundo;
    for (int x = 0; x < 256; x++) topo[x] = baixo[x] = fundo;
    // -1 = não há; 0 = texto; 1 + tipo do afim; 9 = 3D
    static const int8_t kModos[8][4] = {{0, 0, 0, 0}, {0, 0, 0, 1}, {0, 0, 1, 1}, {0, 0, 0, 8}, {0, 0, 1, 8}, {0, 0, 8, 8}, {-1, -1, 5, -1}, {-1, -1, -1, -1}};
    int tipo[4];
    for (int b = 0; b < 4; b++) {
        tipo[b] = e.dispcnt >> (8 + b) & 1 ? kModos[e.dispcnt & 7][b] : -1;
        if (b == 0 && a_ && (e.dispcnt >> 8 & 1) && ((e.dispcnt & 8) || (e.dispcnt & 7) == 6)) tipo[0] = tres ? 9 : -1;
        if (tipo[b] == 5 && !a_) tipo[b] = -1;
        if (tipo[b] == 8) tipo[b] = e.bg[b] & 0x80 ? (e.bg[b] & 4 ? 4 : 3) : 2;
        if (tipo[b] < 0 || tipo[b] == 9) continue;
        if (tipo[b] == 0) texto(b, y, c[b]);
        else afim(b, tipo[b] - 1, c[b]);
        if (const int m = (e.mosaico & 15) + 1; (e.bg[b] & 0x40) && m > 1)
            for (int x = 0; x < 256; x++) c[b][x] = c[b][x - x % m];
    }
    const uint32_t desloca3d = e.hofs[0];
    for (int p = 3; p >= 0; p--) {
        for (int b = 3; b >= 0; b--) {
            if (tipo[b] < 0 || (e.bg[b] & 3) != p) continue;
            const uint8_t bit = (uint8_t)(1 << b);
            const uint32_t id = (uint32_t)bit << 24;
            if (tipo[b] == 9) {
                for (int x = 0; x < 256; x++) {
                    const uint32_t xx = ((uint32_t)x + desloca3d) & 511;
                    if (xx >= 256 || !(tres[xx] >> 24) || !(w[x] & bit)) continue;
                    baixo[x] = topo[x], topo[x] = (tres[xx] & 0x3F3F3F) | id | 0x40000000;
                }
                continue;
            }
            const uint32_t* s = c[b];
            for (int x = 0; x < 256; x++)
                if ((s[x] & kTem) && (w[x] & bit)) baixo[x] = topo[x], topo[x] = cor18(s[x]) | id;
        }
        if (tem_obj_)
            for (int x = 0; x < 256; x++)
                if (ocor_[x] && opri_[x] == p && (w[x] & 16)) baixo[x] = topo[x], topo[x] = cor18(ocor_[x]) | IdObj;
    }
    // Mistura e brilho.
    const uint32_t alvo1 = e.bldcnt & 0x3F, alvo2 = e.bldcnt >> 8 & 0x3F, modo = e.bldcnt >> 6 & 3;
    const uint32_t eva = std::min<uint32_t>(e.bldalpha & 31, 16), evb = std::min<uint32_t>(e.bldalpha >> 8 & 31, 16), evy = std::min<uint32_t>(e.bldy & 31, 16);
    const auto mistura = [](uint32_t a, uint32_t b, uint32_t pa, uint32_t pb, uint32_t meio, uint32_t d) {
        uint32_t s = 0;
        for (int k = 0; k < 24; k += 8) s |= std::min<uint32_t>(((a >> k & 63) * pa + (b >> k & 63) * pb + meio) >> d, 63) << k;
        return s;
    };
    for (int x = 0; x < 256; x++) {
        const uint32_t t = topo[x], b = baixo[x], it = t >> 24 & 0x3F, ib = b >> 24 & 0x3F;
        uint32_t s = t & 0x3F3F3F;
        if ((ib & alvo2) && (it == 16) && omist_[x]) {
            if (omist_[x] == 1) s = mistura(t, b, eva, evb, 8, 4);
            else s = mistura(t, b, omist_[x] - 1u, 17u - omist_[x], 8, 4);
        } else if ((ib & alvo2) && (t & 0x40000000)) {
            const uint32_t a = (tres[((uint32_t)x + desloca3d) & 511] >> 24 & 31) + 1;
            if (a < 32) s = mistura(t, b, a, 32 - a, 16, 5);
        } else if ((it & alvo1) && (w[x] & 0x20)) {
            if (modo == 1) {
                if (ib & alvo2) s = mistura(t, b, eva, evb, 8, 4);
            } else if (modo == 2) {
                s = mistura(t, 0x3F3F3F, 16 - evy, evy, 8, 4);
            } else if (modo == 3) {
                s = mistura(t, 0, 16 - evy, 0, 8, 4);
            }
        }
        sai[x] = s;
    }
}
void Motor2d::brilho(uint32_t* l) const {
    const uint32_t f = std::min<uint32_t>(e.mbright & 31, 16), modo = e.mbright >> 14;
    if (!f || !modo || modo == 3) return;
    for (int x = 0; x < 256; x++) {
        uint32_t s = 0;
        for (int k = 0; k < 24; k += 8) {
            const uint32_t v = l[x] >> k & 63;
            s |= (modo == 1 ? v + (((63 - v) * f) >> 4) : v - ((v * f + 15) >> 4)) << k;
        }
        l[x] = s;
    }
}

}  // namespace rhemu::nds
