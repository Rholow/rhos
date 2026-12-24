// RH-Emu — os registradores do VDP2 do Saturn e a ficha de cada linha. Ver vdp2.hpp.
#include <algorithm>
#include <cstring>

#include "vdp2.hpp"

namespace rhemu::sat {
namespace {
enum { FLAG, BG, COR, FUNDO, FUNDO_F, LC, LC_F, GRAD, OFS, SPR = 14, SPR_CRA, SPR_F, SPR_FB, SPR_PR = 21, SPR_RZ, SPR_CC3 = 24, JX, JY = 27, JC, MOS = 30, MOS_N, MOS_INV,
       COEF, COEF_CRAM, CAM = 36, R0 = 100, ROT = 104, ROT_TAM = 40, TAM = 184 };
enum { F_RGB = 1, F_LC = 2, F_OFS = 4, F_OFSB = 8, F_CC = 16, F_RECEBE = 32, F_GRAD = 2048, F_CCL = 4096 };
uint32_t v16(const uint8_t* v, uint32_t a) { a = (a & 0x3FFFF) << 1; return (uint32_t)v[a] << 8 | v[a + 1]; }
uint32_t v32(const uint8_t* v, uint32_t a) { return v16(v, a) << 16 | v16(v, a + 1); }
int32_t sinal(uint32_t v, int bits) { return (int32_t)(v << (32 - bits)) >> (32 - bits); }
int32_t rgb15(uint32_t c) { return (int32_t)((c & 31) << 3 | (c & 0x3E0) << 6 | (c & 0x7C00) << 9); }
}  // namespace

void Vdp2::esc(uint32_t o, uint16_t v) {
    if ((o & 0x1FE) == 0xB2) e.rler[0] = v & 7, e.rler[1] = v >> 8 & 7;   // reler a rotação: vale para uma linha e se apaga
    o = (o & 0x1FF) >> 1;
    if (o >= 0x90) return;
    if (o == 0x07 && ((e.r[o] ^ v) & 0xB000)) e.cram_mudou = 1;   // modo da memória de cores
    e.r[o] = v;
    if (o == 0x92 / 2) e.n23[0] = v & 0x7FF;
    if (o == 0x96 / 2) e.n23[1] = v & 0x7FF;
}

void Vdp2::contador(int linha) {
    const int m = entrelaco() == 3 ? 0x1FE : 0x1FF;
    for (uint32_t k = 0; k < 2; k++) {
        if ((linha & m) == (R(0xC2 + k * 8) & m)) e.jy[k] = 1;
        if (e.jfim[k]) e.jy[k] = 0;
        if ((linha & m) == (R(0xC6 + k * 8) & m)) e.jfim[k] = 1;   // vale a partir da linha seguinte
    }
}

void Vdp2::comecar(Quadro2& q) {
    q.alt = 0, q.larg = larg(), q.ver_cor = q.ver_coef = -1;
    q.linhas.clear(), q.x.clear(), q.cor.clear();
}

void Vdp2::linha(Quadro2& q, int y, int campo, const uint8_t* vram, int tvm) {
    const uint16_t tv = R(0), bgon = R(0x20), ramctl = R(0x0E), scr = R(0x9A), cc = R(0xEC), mz = R(0x22);
    const bool hi = tv & 2, dobro = entrelaco() == 3;
    const uint32_t f1 = dobro && campo;
    // ---- o que anda de linha em linha
    if (y == 0) {
        const uint32_t lcta = (uint32_t)R(0xA8) << 16 | R(0xAA), bkta = (uint32_t)R(0xAC) << 16 | R(0xAE);
        e.fundo = (bkta & 0x7FFFF) + (bkta >> 31 & f1), e.lc = (lcta & 0x7FFFF) + (lcta >> 31 & f1);
        for (uint32_t n = 0; n < 2; n++) {
            const uint32_t b = 0x70 + n * 16, sc = scr >> (n * 8);
            const uint32_t yinc = (R(b + 0xC) & 7u) << 8 | R(b + 0xE) >> 8;
            e.yac[n] = f1 ? yinc : 0;
            e.lsa[n] = (R(0xA0 + n * 4) & 7u) << 16 | (R(0xA2 + n * 4) & 0xFFFEu);
            if (f1 && !(sc >> 4 & 3)) e.lsa[n] += ((sc >> 1 & 1) + (sc >> 2 & 1) + (sc >> 3 & 1)) * 2;
            e.n23[n] = R(0x92 + n * 4) & 0x7FF;
            e.jlin[n] = ((R(0xD8 + n * 4) & 7u) << 16 | (R(0xDA + n * 4) & 0xFFFEu)) + f1 * 2;
            e.rler[n] = 7;
        }
        e.mos_v = 0;
    }
    e.cor_fundo = v16(vram, e.fundo) & 0x7FFF, e.cor_lc = v16(vram, e.lc) & 0x7FF;
    if (R(0xAC) & 0x8000) e.fundo += 1u << dobro;
    if (R(0xA8) & 0x8000) e.lc += 1u << dobro;
    for (uint32_t n = 0; n < 2; n++) {
        const uint32_t b = 0x70 + n * 16, sc = scr >> (n * 8), lss = sc >> 4 & 3;
        const uint32_t x0 = (R(b) & 0x7FFu) << 8 | R(b + 2) >> 8, y0 = (R(b + 4) & 0x7FFu) << 8 | R(b + 6) >> 8;
        const auto da_tabela = [&](uint32_t m) { const uint32_t v = v32(vram, e.lsa[n]); e.lsa[n] += 2; return v >> 8 & m; };
        if (!(((uint32_t)y << dobro) & ((1u << lss) - 1))) {
            if (sc & 2) e.xs[n] = da_tabela(0x7FFFF) + x0;
            if (sc & 4) e.yac[n] = 0, e.ys[n] = da_tabela(0x7FFFF) + y0;
            if (sc & 8) e.xinc[n] = da_tabela(0x7FF);
            if (dobro && !lss) e.lsa[n] += ((sc >> 1 & 1) + (sc >> 2 & 1) + (sc >> 3 & 1)) * 2;
        }
        if (!(sc & 2)) e.xs[n] = x0;
        if (!(sc & 4)) e.ys[n] = y0;
        if (!(sc & 8)) e.xinc[n] = (R(b + 8) & 7u) << 8 | R(b + 0xA) >> 8;
    }
    for (uint32_t n = 0; n < 4; n++)
        if (!e.mos_v || !(mz >> n & 1)) {
            if (n < 2) e.mos_y[n] = e.yac[n];
            else e.mos23[n - 2] = e.n23[n - 2] + f1;
        }

    // ---- cores (uma cópia nova quando mudaram)
    if (q.ver_cor < 0 || e.cram_mudou) {
        const uint32_t modo = ramctl >> 12 & 3;
        const size_t ja = q.cor.size();
        if (ja < 2048 * 64) {   // mais trocas que isso num quadro: fica a última
            q.ver_cor = (int)ja, q.ver_coef = -1;
            q.cor.resize(ja + 2048);
        }
        const auto p = [&](uint32_t k) { return (uint32_t)e.cram[k * 2] << 8 | e.cram[k * 2 + 1]; };
        for (uint32_t k = 0; k < 2048; k++) {
            const uint32_t c = modo & 2 ? 0 : p(modo ? k : k & 1023);
            q.cor[(size_t)q.ver_cor + k] = modo & 2 ? (int32_t)((p(k & 1023) & 0x80FF) << 16 | p(1024 + (k & 1023))) : rgb15(c) | (int32_t)((c & 0x8000) << 16);
        }
        e.cram_mudou = 0;
    }

    // ---- a ficha
    q.linhas.resize((size_t)(y + 1) * TAM);
    int32_t* const l = &q.linhas[(size_t)y * TAM];
    std::memset(l, 0, TAM * 4);
    q.alt = y + 1;
    l[COR] = q.ver_cor;
    const uint16_t ofs_en = R(0x110), ofs_sel = R(0x112), sd = R(0xE2), lnc = R(0xE8), spc = R(0xE0);
    const uint32_t cram_modo = ramctl >> 12 & 3, grad = cc >> 12 & 7;
    const auto marcas = [&](uint32_t n, uint32_t lcb, uint32_t rz, uint32_t gr) {   // n: bit da camada (5 = fundo, 6 = sprites)
        return (int32_t)((ofs_en >> n & 1) * F_OFS | (ofs_sel >> n & 1) * F_OFSB | (lnc >> lcb & 1) * F_LC | (rz & 31) << 16 | (grad == gr) * F_GRAD | (cc >> n & 1) * F_CCL);
    };
    if (!ligado()) {
        l[FUNDO] = tv & 0x100 ? rgb15(e.cor_fundo) : 0;
    } else {
        l[FUNDO] = rgb15(e.cor_fundo);
        l[FUNDO_F] = F_RGB | (ofs_en >> 5 & 1) * F_OFS | (ofs_sel >> 5 & 1) * F_OFSB | (sd >> 5 & 1) * F_RECEBE | (R(0x10E) >> 8 & 31) << 16;
        l[LC] = (int32_t)e.cor_lc, l[LC_F] = (cc >> 5 & 1) * (F_CC | F_CCL) | (R(0x10E) & 31) << 16;
        for (uint32_t k = 0; k < 6; k++) l[OFS + k] = sinal(R(0x114 + k * 2), 9);
        const bool giram = bgon & 0x30;
        uint32_t bg = bgon & 0x3F;
        if (bg & 0x20) bg &= ~1u;                 // o RBG1 toma o lugar do NBG0
        if ((bg & 0x30) == 0x30) bg &= ~0xEu;
        l[BG] = (int32_t)bg;
        uint32_t esp = 0;
        if (!(tv & 6)) {
            if (cc & 0x8000) esp = cram_modo ? 0 : 1;
            else if (cc & 0x400) esp = 2 + (cram_modo != 0) + (cc >> 4 & 2);
        } else if (cram_modo) esp = 6;
        l[FLAG] = hi | (int32_t)esp << 2 | (cc >> 9 & 1) << 5 | (cc >> 8 & 1) << 6 | 1 << 7;
        static const uint8_t fonte[8] = {6, 4, 0, 6, 1, 2, 3, 6};
        uint32_t g = fonte[grad];
        if (g == 0 && (bgon & 0x20)) g = 5;
        if (g < 6 && !(bg >> g & 1)) g = 7;
        l[GRAD] = (int32_t)g;

        // sprites
        l[SPR] = (spc & 0x3F) | (sd >> 8 & 1) << 6 | (tvm == 1) << 7 | (tvm >> 1 & 1) << 8 | (tvm == 3) << 9;
        l[SPR_CRA] = (R(0xE6) >> 4 & 7) << 8;
        l[SPR_F] = marcas(6, 5, 0, 0);
        const uint32_t cond = spc >> 12 & 3, num = spc >> 8 & 7;
        for (uint32_t k = 0; k < 8; k++) {
            const uint32_t p = R(0xF0 + (k & 6)) >> ((k & 1) * 8) & 7;
            l[SPR_PR] |= (int32_t)(p << (k * 3) | (uint32_t)((cc >> 6 & 1) && (cond == 0 ? p <= num : cond == 1 ? p == num : cond == 2 && p >= num)) << (24 + k));
            l[SPR_RZ + (k >> 2)] |= (R(0x100 + (k & 6)) >> ((k & 1) * 8) & 31) << ((k & 3) * 8);
        }
        l[SPR_CC3] = cond == 3 && (cc >> 6 & 1) ? F_CC : 0;

        // janelas
        for (uint32_t k = 0; k < 2; k++) {
            uint32_t a = R(0xC0 + k * 8) & 0x3FF, b = R(0xC4 + k * 8) & 0x3FF;
            if (R(0xD8 + k * 4) & 0x8000) a = v16(vram, e.jlin[k]) & 0x3FF, b = v16(vram, e.jlin[k] + 1) & 0x3FF, e.r[(0xC0 + k * 8) >> 1] = (uint16_t)a, e.r[(0xC4 + k * 8) >> 1] = (uint16_t)b;
            if (a >= 0x380) a = 0;
            if (b >= 0x380) a = 2, b = 0;
            if (!hi) a >>= 1, b >>= 1;
            l[JX + k] = (int32_t)(b << 16 | a);
            l[JY] |= e.jy[k] << k;
        }
        l[JC] = (int32_t)((uint32_t)R(0xD2) << 16 | R(0xD0)), l[JC + 1] = (int32_t)((uint32_t)R(0xD6) << 16 | R(0xD4));
        const uint32_t mh = (mz >> 8 & 15) + 1;
        l[MOS] = mh > 1 ? mz & 0x1F : 0, l[MOS_N] = (int32_t)mh, l[MOS_INV] = (int32_t)(65536 / mh + 1);

        // ficha de um fundo de quadradinhos ou de bitmap
        const uint8_t rdbs = (uint8_t)ramctl;
        const auto banco = [&](uint32_t b) { return b & (2 | (ramctl >> (8 + (b >> 1)) & 1)); };
        const auto ciclo = [&](uint32_t b, uint32_t k) { return R(0x10 + banco(b) * 4 + (k >> 2) * 2) >> ((3 - (k & 3)) * 4) & 15u; };
        const uint32_t ciclos = tv & 6 ? 4 : 8;
        const auto plano = [&](int32_t* t, uint32_t n, bool gira, bool bm, uint32_t tam, uint32_t pnc, bool dois, uint32_t bmp, uint32_t bms, uint32_t cra, uint32_t ofs, uint32_t regs) {
            const uint32_t uma = pnc >> 15 & 1;
            uint32_t le = 0;
            for (uint32_t b = 0; b < 4; b++) {
                const uint32_t uso = rdbs >> (banco(b) * 2) & 3;
                bool nome = false, des = false;
                if (gira) {
                    if (!(bgon & 0x20) || n == 0) nome = uso == 2 && (b < 2 || !(bgon & 0x20)), des = uso == 3 && (b < 2 || !(bgon & 0x20));
                    else nome = b == 3, des = b == 2;
                } else if (!((bgon & 0x20) && b >= 2) && (!(bgon & 0x10) || !uso)) {
                    for (uint32_t k = 0; k < ciclos; k++) nome |= ciclo(b, k) == n, des |= ciclo(b, k) == 4 + n;
                }
                le |= (uint32_t)nome << b | (uint32_t)des << (b + 4);
            }
            t[0] = (int32_t)(uma | (uint32_t)dois << 1 | (pnc >> 14 & 1) << 2 | (tam & 3) << 3 | (bms & 3) << 5 | (bmp >> 5 & 1) << 7 | (bmp >> 4 & 1) << 8 | (bmp & 7) << 13 | (tam >> 2 & 3) << 16 | (uint32_t)bm << 18);
            t[1] = (int32_t)((pnc & 0x3FF) | le << 16), t[2] = (int32_t)(cra << 8), t[3] = (int32_t)(ofs << 16);
            for (uint32_t k = 0; k < (gira ? 16u : 4u); k++) {
                const uint32_t m = R(regs + (k >> 1) * 2) >> ((k & 1) * 8) & 0x3F;
                t[4 + k] = (int32_t)(((ofs << 6) + (m & ~(tam & 3))) << (13 - uma - ((uint32_t)dois << 1)));
            }
        };
        const auto camada = [&](int32_t* t, uint32_t n, uint32_t cor, uint32_t pr, uint32_t rz, uint32_t gr, bool rgb) {   // n: 0–3 e 4 = RBG0
            const uint32_t pm = R(0xEA) >> (n * 2) & 3, ccl = cc >> n & 1, cm = ccl ? R(0xEE) >> (n * 2) & 3 : 0;
            cor = std::min(cor, 4u);
            t[0] = marcas(n, n, rz, gr) | (rgb && cor >= 3) * F_RGB | (sd >> n & 1) * F_RECEBE | (!cm && ccl ? F_CC : 0) | (int32_t)((pm ? pr & 6 : pr & 7) << 8);
            t[1] = (int32_t)(cor | (bgon >> (8 + n) & 1) << 3 | (pm % 3) << 4 | cm << 6 | (R(0x26) >> ((R(0x24) >> n & 1) * 8) & 255u) << 8);
        };
        // fundos que rolam
        const uint32_t cha = R(0x28), chb = R(0x2A), zm = R(0x98);
        const auto por_colunas = [&](uint32_t n) { return (scr >> (n * 8) & 1) && (bgon >> n & 1) && !(mz >> n & 1); };
        const bool col[2] = {(bool)por_colunas(0), (bool)por_colunas(1)};
        uint32_t onde[2] = {};
        if ((col[0] || col[1]) && !(bg & 0x20 && !(bg & 2))) {   // rolagem vertical por coluna: as duas camadas leem a mesma tabela, no passo dos ciclos
            const uint32_t nt = ((uint32_t)larg() >> 3) + 2;
            const size_t ini = q.x.size();
            q.x.resize(ini + nt * 2);
            onde[0] = (uint32_t)ini, onde[1] = (uint32_t)ini + nt;
            uint32_t a = (R(0x9C) & 7u) << 16 | (R(0x9E) & 0xFFFEu), tmp[2] = {e.vcant[0], e.vcant[1]};
            const uint32_t maxc = tv & 6 ? 4 : 8;
            for (uint32_t t = 0; t < nt; t++)
                for (uint32_t c = 0; c < maxc; c++) {
                    const uint32_t uso = ciclo(a >> 16 & 3, c);
                    for (uint32_t n = 0; n < 2; n++) {
                        if (!col[n]) continue;
                        if (c == 3 + n) q.x[onde[n] + t] = (int32_t)((e.ys[n] + e.yac[n] + tmp[n]) >> 8), tmp[n] = e.vcant[n];
                        if (uso == 12 + n) {
                            e.vcant[n] = v32(vram, a) >> 8;
                            if (c <= (n ? 2u : 1u + !t)) tmp[n] = e.vcant[n];
                        }
                    }
                    bool soma = false;
                    for (uint32_t b = 0; b < 4; b++) soma |= (col[0] && ciclo(b, c) == 12) || (col[1] && ciclo(b, c) == 13);
                    a = (a + soma * 2) & 0x3FFFE;
                }
        }
        for (uint32_t n = 0; n < 4; n++) {
            if (!(bg >> n & 1)) continue;
            int32_t* const t = &l[CAM + n * 16];
            const uint32_t sh = (n & 1) * (n < 2 ? 8 : 4);
            const uint32_t cor = n < 2 ? cha >> (4 + sh) & (n ? 3 : 7) : chb >> (1 + sh) & 1;
            const bool bm = n < 2 && (cha >> (1 + sh) & 1), dois = (n < 2 ? cha : chb) >> sh & 1;
            camada(t, n, cor, R(0xF8 + (n & 2)) >> ((n & 1) * 8), R(0x108 + (n & 2)) >> ((n & 1) * 8), 3 + n - !n, true);
            if (n < 2) t[2] = (int32_t)e.xs[n], t[3] = (int32_t)((e.ys[n] + e.mos_y[n]) >> 8), t[4] = (int32_t)e.xinc[n];
            else t[2] = (R(0x90 + (n & 1) * 4) & 0x7FF) << 8, t[3] = (int32_t)e.mos23[n - 2], t[4] = 256;
            t[5] = -1;
            if (n < 2 && col[n] && zm >> (n * 8) & 3) t[5] = (int32_t)(onde[n] | 1u << 24);   // com redução, a altura vale por coluna da tela
            else if (n < 2 && col[n]) {   // sem ela, cada quadradinho fica com a da coluna em que começou a aparecer
                t[5] = (int32_t)q.x.size();
                int antes = -1;
                for (int x = 0, c; x < larg(); x++) if (c = (t[2] + x * t[4]) >> 11, !x || c != antes) antes = c, q.x.push_back(q.x[onde[n] + (size_t)(x + 7) / 8]);
            }
            plano(&t[8], n, false, bm, R(0x3A) >> (n * 2) & 3, R(0x30 + n * 2), dois, n < 2 ? R(0x2C) >> (n * 8) : 0, n < 2 ? cha >> (2 + sh) : 0, R(0xE4) >> (n * 4) & 7, R(0x3C) >> (n * 4) & 7, 0x40 + n * 4);
        }

        // fundos que giram
        int32_t rx[2] = {}, ry[2] = {}, rdx[2] = {}, rdy[2] = {};
        const bool quadro_gira = tvm >> 1 & 1;
        if (giram || quadro_gira) {
            uint32_t a = ((uint32_t)R(0xBC) << 16 | R(0xBE)) >> 0;
            a = (a & 0x7FFBEu);
            const uint32_t rmd = R(0xB0) & 3, efetivo = bgon & 0x20 ? 0 : rmd;
            uint32_t bancos = 0;
            for (uint32_t b = 0; b < 4; b++) bancos |= (uint32_t)((rdbs >> (banco(b) * 2) & 3) == 1) << b;
            const bool na_cram = ramctl >> 15 & 1, por_ponto = na_cram || bancos;
            if (na_cram) {
                bancos = 15;
                if (q.ver_coef < 0) {
                    q.ver_coef = (int)q.x.size();
                    for (uint32_t k = 0; k < 512; k++) q.x.push_back((int32_t)((uint32_t)e.cram[0x800 + k * 4] << 24 | (uint32_t)e.cram[0x801 + k * 4] << 16 | (uint32_t)e.cram[0x802 + k * 4] << 8 | e.cram[0x803 + k * 4]));
                }
            }
            l[COEF] = (int32_t)(bancos | (uint32_t)por_ponto << 4 | (uint32_t)na_cram << 5 | (rmd < 2 ? rmd : efetivo) << 6);
            l[COEF_CRAM] = std::max(q.ver_coef, 0);
            for (uint32_t i = 0; i < 2; i++, a += 0x40) {
                int32_t* const r = &l[ROT + i * ROT_TAM];
                const auto p32 = [&](uint32_t o, int bits) { return sinal(v32(vram, a + o) >> 6, bits); };
                const auto p14 = [&](uint32_t o) { return sinal(v16(vram, a + o), 14); };
                const int32_t zst = p32(4, 23), dxst = p32(6, 13), dyst = p32(8, 13), dx = p32(0xA, 13), dy = p32(0xC, 13);
                int32_t m[6];
                for (uint32_t k = 0; k < 6; k++) m[k] = p32(0xE + k * 2, 14);
                const int32_t px = p14(0x1A), py = p14(0x1B), pz = p14(0x1C), cx = p14(0x1E), cy = p14(0x1F), cz = p14(0x20);
                const uint32_t ler = e.rler[i];
                e.rxst[i] = ler & 1 ? p32(0, 23) : e.rxst[i] + dxst;
                e.ryst[i] = ler & 2 ? p32(2, 23) : e.ryst[i] + dyst;
                e.rka[i] = ler & 4 ? ((uint32_t)(R(0xB6) >> (i * 8) & 7) << 26) + (v32(vram, a + 0x2A) >> 6) : e.rka[i] + (uint32_t)p32(0x2C, 20);
                e.rler[i] = 0;
                rx[i] = e.rxst[i], ry[i] = e.ryst[i], rdx[i] = dx, rdy[i] = dy;
                const int64_t ax = (int64_t)e.rxst[i] - px * 1024, ay = (int64_t)e.ryst[i] - py * 1024, az = (int64_t)zst - pz * 1024;
                r[0] = (int32_t)((m[0] * ax + m[1] * ay + m[2] * az) >> 10), r[1] = (int32_t)((m[3] * ax + m[4] * ay + m[5] * az) >> 10);
                r[2] = (int32_t)((int64_t)m[0] * (px - cx) + (int64_t)m[1] * (py - cy) + (int64_t)m[2] * (pz - cz) + cx * 1024 + p32(0x22, 24));
                r[3] = (int32_t)((int64_t)m[3] * (px - cx) + (int64_t)m[4] * (py - cy) + (int64_t)m[5] * (pz - cz) + cy * 1024 + p32(0x24, 24));
                r[4] = (int32_t)(((int64_t)m[0] * dx + (int64_t)m[1] * dy) >> 10), r[5] = (int32_t)(((int64_t)m[3] * dx + (int64_t)m[4] * dy) >> 10);
                r[6] = sinal(v32(vram, a + 0x26), 24), r[7] = sinal(v32(vram, a + 0x28), 24);
                r[8] = (int32_t)e.rka[i], r[9] = p32(0x2E, 20), r[10] = R(0xB4) >> (i * 8) & 31;
                {   // o coeficiente do começo da linha
                    const uint32_t uma = r[10] >> 1 & 1, o = (uint32_t)(r[8]) >> 10 << (1 - uma);
                    uint32_t v;
                    if (na_cram) {
                        const uint32_t w = (uint32_t)q.x[(size_t)q.ver_coef + ((o & 0x3FF) >> 1)];
                        v = uma ? (o & 1 ? w & 0xFFFF : w >> 16) : w;
                    } else v = uma ? v16(vram, o) : v32(vram, o);
                    r[11] = (int32_t)(uma ? ((uint32_t)sinal(v & 0x7FFF, 15) << 6 & 0xFFFFFF) | (v & 0x8000) << 16 : v);
                }
                const uint32_t pls = R(0x3A) >> (8 + i * 4) & 15, sobra = pls >> 2;
                const bool dele = i == 1 && (bgon & 0x20), bm = !i && (chb >> 9 & 1);
                if (bm) r[12] = ~511, r[13] = chb >> 10 & 1 ? ~511 : ~255;
                else r[12] = ~((1 << (11 + (pls & 1))) - 1), r[13] = ~((1 << (11 + (pls >> 1 & 1))) - 1);
                if (sobra == 0) r[12] = r[13] = 0;
                if (sobra == 3) r[12] = r[13] = ~511;
                r[14] = R(0xB8 + i * 2);
                plano(&r[16], i, true, bm, pls, R(dele ? 0x30 : 0x38), dele ? cha & 1 : chb >> 8 & 1, R(0x2E), chb >> 10 & 1, dele ? R(0xE4) & 7 : R(0xE6) & 7, R(0x3E) >> (i * 4) & 7, 0x50 + i * 0x10);
            }
            if (bg & 0x10) camada(&l[R0], 4, chb >> 12 & 7, R(0xFC), R(0x10C), 1, true);
            if (bg & 0x20) camada(&l[R0 + 2], 0, cha >> 4 & 7, R(0xF8), R(0x108), 2, false);
        }
        if (quadro_gira) l[SPR_FB] = rx[0] >> 1, l[SPR_FB + 1] = ry[0] >> 1, l[SPR_FB + 2] = rdx[0] >> 1, l[SPR_FB + 3] = rdy[0] >> 1;
        else l[SPR_FB] = (y & 255) << 9;
    }
    // ---- a próxima linha
    for (uint32_t n = 0; n < 2; n++) {
        const uint32_t b = 0x70 + n * 16;
        e.yac[n] += ((R(b + 0xC) & 7u) << 8 | R(b + 0xE) >> 8) << dobro;
        e.n23[n] += 1u << dobro;
        e.jlin[n] += 2u << dobro;
    }
    if (e.mos_v >= (uint32_t)(mz >> 12 & 15)) e.mos_v = 0;
    else e.mos_v++;
}
}  // namespace rhemu::sat
