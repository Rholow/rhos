// RH-Emu — a conta de um ponto do VDP2 do Saturn (D-135), só com inteiros. Este arquivo entra igual no C++ (vdp2_software.cpp) e
// no sombreador (vdp2.comp): os dois dão os mesmos pixels. Quem inclui define CONST_INT, L, X, C, VRAM32, FB32 e mul16.
//
// Cada linha da tela tem uma ficha pronta (Vdp2::linha), feita quando a linha começa: por isso trocas de registrador no meio do
// quadro aparecem no lugar certo. O ponto junta sprites, dois fundos que giram e quatro que rolam, pela prioridade.
CONST_INT L_FLAG = 0, L_BG = 1, L_COR = 2, L_FUNDO = 3, L_FUNDO_F = 4, L_LC = 5, L_LC_F = 6, L_GRAD = 7, L_OFS = 8, L_SPR = 14, L_SPR_CRA = 15,
          L_SPR_F = 16, L_SPR_FB = 17, L_SPR_PR = 21, L_SPR_RZ = 22, L_SPR_CC3 = 24, L_JX = 25, L_JY = 27, L_JC = 28, L_MOS = 30, L_MOS_N = 31,
          L_MOS_INV = 32, L_COEF = 33, L_CAM = 36, L_R0 = 100, L_ROT = 104, L_ROT_TAM = 40, L_TAM = 184;
CONST_INT LF_HI = 1, LF_ESP = 2, LF_RZ2 = 5, LF_SOMA = 6, LF_SPR = 7;   // bits de L_FLAG (HI é máscara)
CONST_INT E_NADA = 0, E_GRAD = 1, E_EXT0 = 2, E_EXT12 = 3, E_LIN0 = 4, E_LIN12 = 5, E_HI12 = 6;
CONST_INT F_RGB = 1, F_LC = 2, F_OFS = 4, F_OFSB = 8, F_CC = 16, F_RECEBE = 32, F_SOMBRA = 64, F_PROPRIA = 128, F_PR = 8, F_GRAD = 2048, F_CCL = 4096,
          F_RZ = 16, F_JAN = 16777216;
CONST_INT T_CFG = 0, T_SUP = 1, T_CRA = 2, T_BM = 3, T_MAPA = 4;
CONST_INT R_XSP = 0, R_YSP = 1, R_XP = 2, R_YP = 3, R_DX = 4, R_DY = 5, R_KX = 6, R_KY = 7, R_KA = 8, R_DKA = 9, R_KT = 10, R_BASE = 11, R_FX = 12,
          R_FY = 13, R_FORA = 14, R_TF = 16;

int vram16(int a) { int w = int(VRAM32(a >> 1 & 0x1FFFF)); return (a & 1) == 0 ? (w & 255) << 8 | (w >> 8 & 255) : (w >> 16 & 255) << 8 | (w >> 24 & 255); }
int quadro16(int a) { int w = int(FB32(a >> 1 & 0xFFFF)); return (a & 1) == 0 ? (w & 255) << 8 | (w >> 8 & 255) : (w >> 16 & 255) << 8 | (w >> 24 & 255); }
int rgb15(int c) { return (c & 31) << 3 | (c & 0x3E0) << 6 | (c & 0x7C00) << 9; }
int media(int a, int b) { return ((a & 0xFEFEFE) >> 1) + ((b & 0xFEFEFE) >> 1) + (a & b & 0x010101); }

int g_l;          // ficha da linha
int g_f, g_c;     // o ponto da camada: marcas (0 = transparente) e cor
int g_pal, g_spr, g_scc, g_cx, g_cg;
int g_lc, g_ab, g_coef;

// Acha o pedaço de 8 pontos onde (ix, iy) cai. tf: ficha do fundo. Volta verdadeiro quando o ponto é de fora do mapa e some.
bool achar(int tf, int bits, int ix, int iy, bool gira, int fx, int fy, int de_fora) {
    int cfg = L(tf + T_CFG), sup = L(tf + T_SUP);
    bool fora = gira && ((ix & fx) | (iy & fy)) != 0;
    int sobra = cfg >> 16 & 3;
    if ((cfg & 0x40000) != 0) {
        int lb = (cfg & 0x40) != 0 ? 10 : 9, my = (cfg & 0x20) != 0 ? 511 : 255;
        g_pal = cfg >> 9 & 127, g_spr = cfg >> 7 & 1, g_scc = cfg >> 8 & 1, g_cx = ix & ~7;
        g_cg = (L(tf + T_BM) + ((((ix & ((1 << lb) - 8)) + ((iy & my) << lb)) * bits) >> 4)) & 0x3FFFF;
    } else {
        int uma = cfg & 1, dois = cfg >> 1 & 1, px = cfg >> 3 & 1, py = cfg >> 4 & 1;
        int m = gira ? (ix >> (9 + px) & 3) | (iy >> (9 + py) & 3) << 2 : (ix >> (9 + px) & 1) | (iy >> (9 + py) & 1) << 1;
        int pl = (ix >> 9 & px) | (iy >> 9 & py) << 1;
        int a = L(tf + T_MAPA + m) + (pl << (13 - uma - (dois << 1)));
        a += (((ix >> 3 & 63) >> dois) + (((iy >> 3 & 63) >> dois) << (6 - dois))) << (1 - uma);
        a &= 0x3FFFF;
        bool le = (sup >> (16 + (a >> 16)) & 1) != 0;
        int p, ch, inv;
        if (uma != 0 || (fora && sobra == 1)) {
            p = fora && sobra == 1 ? de_fora : le ? vram16(a) : 0;
            g_pal = bits >= 8 ? (p >> 12 & 7) << 4 : (p >> 12 & 15) | (sup >> 5 & 7) << 4;
            g_spr = sup >> 9 & 1, g_scc = sup >> 8 & 1;
            if ((cfg & 4) == 0) {
                inv = p >> 10 & 3;
                ch = dois != 0 ? ((p & 0x3FF) << 2) + ((sup & 0x1C) << 10) + (sup & 3) : (p & 0x3FF) + ((sup & 0x1F) << 10);
            } else {
                inv = 0;
                ch = dois != 0 ? ((p & 0xFFF) << 2) + ((sup & 0x10) << 10) + (sup & 3) : (p & 0xFFF) + ((sup & 0x1C) << 10);
            }
        } else {
            p = le ? vram16(a) : 0, ch = le ? vram16(a + 1) & 0x7FFF : 0;
            g_pal = p & 127, inv = p >> 14 & 3, g_spr = p >> 13 & 1, g_scc = p >> 12 & 1;
        }
        if (dois != 0) ch = (ch + (((ix >> 3 ^ inv) & 1) + ((iy >> 2 ^ (inv & 2)) & 2)) * (bits >> 2)) & 0x7FFF;
        g_cx = (ix & ~7) | ((inv & 1) != 0 ? 7 : 0);
        g_cg = ((ch << 4) + ((((iy & 7) ^ ((inv & 2) != 0 ? 7 : 0)) * bits) >> 1)) & 0x3FFFF;
    }
    if ((sup >> (20 + (g_cg >> 16)) & 1) == 0) g_cg = -1;
    return fora && (sobra & 2) != 0;
}
// O ponto do pedaço achado. base e cfg: as marcas e o modo da camada.
void ponto(int base, int cfg, int cra, int ix) {
    int cor = cfg & 7, bits = cor == 4 ? 32 : cor == 3 ? 16 : 4 << cor, pm = cfg >> 4 & 3, cm = cfg >> 6 & 3, f = base, d;
    bool rgb = cor >= 3, cheio;
    if (cm == 1 || (cm == 2 && !rgb)) f |= g_scc * F_CC;
    if (pm == 1 || (pm == 2 && !rgb)) f |= g_spr << F_PR;
    int cx = ix ^ g_cx, a = g_cg + ((cx * bits) >> 4), v = g_cg < 0 ? 0 : vram16(a);
    if (rgb) {
        if (cor == 4) g_c = (v & 255) << 16 | (g_cg < 0 ? 0 : vram16(a + 1));
        else g_c = rgb15(v);
        cheio = (v & 0x8000) != 0;
        if (cm == 3) f |= F_CC;
    } else {
        d = cor == 2 ? v & 0x7FF : cor == 1 ? v >> (((cx & 1) ^ 1) << 3) & 255 : v >> (((cx & 3) ^ 3) << 2) & 15;
        cheio = d != 0;
        int c = C(L(g_l + L_COR) + ((((g_pal << 4) & ~((1 << bits) - 1)) + cra + d) & 2047));
        g_c = c & 0xFFFFFF;
        if (cm == 3 && c < 0) f |= F_CC;
        if ((pm == 2 || cm == 2) && (cfg >> (8 + ((d >> 1) & 7)) & 1) == 0) f &= ~((pm == 2 ? 1 << F_PR : 0) | (cm == 2 ? F_CC : 0));
    }
    g_f = (cfg & 8) == 0 && !cheio ? 0 : f;
}
int mosaico(int n, int x) { return (L(g_l + L_MOS) >> n & 1) != 0 ? ((x * L(g_l + L_MOS_INV)) >> 16) * L(g_l + L_MOS_N) : x; }

void rola(int n, int x) {
    int c = g_l + L_CAM + n * 16;
    x = mosaico(n, x);
    int ix = (L(c + 2) + x * L(c + 4)) >> 8, iy = L(c + 3), v = L(c + 5), cor = L(c + 1) & 7;
    if (v >= 0) iy = X((v & 0xFFFFFF) + ((v & 0x1000000) != 0 ? x >> 3 : (max(x - (ix & 7), 0) + 7) >> 3));
    achar(c + 8, cor == 4 ? 32 : cor == 3 ? 16 : 4 << cor, ix, iy, false, 0, 0, 0);
    ponto(L(c), L(c + 1), L(c + 8 + T_CRA), ix);
}

// ------------------------------------------------------------ fundos que giram
int coeficiente(int p, int desl) {   // p: ficha do parâmetro. Volta 24 bits com sinal, a cor de linha e o bit 31 = transparente
    int uma = L(p + R_KT) >> 1 & 1, m = L(g_l + L_COEF), a = ((desl >> 10 & 0x3FFFFF) << (1 - uma)) & ((m & 32) != 0 ? 0x3FF : 0x3FFFF);
    if ((m >> (a >> 16) & 1) == 0) return 0;
    int v;
    if ((m & 32) != 0) {   // na memória de cores, segunda metade
        v = X(L(g_l + L_COEF + 1) + (a >> 1));
        v = uma != 0 ? ((a & 1) == 0 ? v >> 16 & 0xFFFF : v & 0xFFFF) : v;
    } else v = uma != 0 ? vram16(a) : vram16(a) << 16 | vram16(a + 1);
    if (uma != 0) v = (((v << 17) >> 11) & 0xFFFFFF) | (v & 0x8000) << 16;
    return v;
}
bool janela(int ctl, bool j0, bool j1, bool js) {
    bool e = (ctl & 128) != 0;
    bool a = (ctl & 2) != 0 ? j0 != ((ctl & 1) != 0) : e, b = (ctl & 8) != 0 ? j1 != ((ctl & 4) != 0) : e, c = (ctl & 32) != 0 ? js != ((ctl & 16) != 0) : e;
    return e ? a && b && c : a || b || c;
}
bool na_janela(int n, int x) {
    int j = L(g_l + L_JX + n);
    return (L(g_l + L_JY) >> n & 1) != 0 && x >= (j & 0xFFFF) && x <= (j >> 16);
}
int controle(int n) { return L(g_l + L_JC + (n >> 2)) >> ((n & 3) << 3) & 255; }
void escolher(int x, bool js) {   // qual parâmetro vale neste ponto, e o coeficiente dele
    int m = L(g_l + L_COEF), modo = m >> 6 & 3;
    int hi = L(g_l + L_FLAG) & LF_HI, i = x >> hi;
    g_ab = modo == 1 ? 1 : 0;
    if (modo == 3) g_ab = janela(controle(6), na_janela(0, i << hi), na_janela(1, i << hi), js) ? 1 : 0;
    int p = g_l + L_ROT + g_ab * L_ROT_TAM;
    g_coef = (m & 16) != 0 ? coeficiente(p, L(p + R_KA) + i * L(p + R_DKA)) : L(p + R_BASE);
    if ((L(p + R_KT) & 16) != 0) g_lc = g_coef >> 24 & 127;
    if (modo == 2 && g_coef < 0) g_ab = 1, g_coef = L(g_l + L_ROT + L_ROT_TAM + R_BASE);
}
void gira(int n, int x) {   // n: 0 = RBG0, 1 = RBG1
    int i = mosaico(n == 0 ? 4 : 0, x >> (L(g_l + L_FLAG) & LF_HI)), c = g_l + L_R0 + n * 2, ab = n == 0 ? g_ab : 1;
    int p = g_l + L_ROT + ab * L_ROT_TAM, kt = L(p + R_KT), kx = L(p + R_KX), ky = L(p + R_KY), xp = L(p + R_XP), cor = L(c + 1) & 7;
    bool some = false;
    if ((kt & 1) != 0) {
        int k = n == 0 ? g_coef : L(p + R_BASE), s = (k << 8) >> 8, m = kt >> 2 & 3;
        some = k < 0;
        if (m < 2) kx = s;
        if (m == 0 || m == 2) ky = s;
        if (m == 3) xp = s << 2;
    }
    int ix = int(uint(xp + mul16(kx, L(p + R_XSP) + i * L(p + R_DX))) >> 10u), iy = int(uint(L(p + R_YP) + mul16(ky, L(p + R_YSP) + i * L(p + R_DY))) >> 10u);
    if (achar(p + R_TF, cor == 4 ? 32 : cor == 3 ? 16 : 4 << cor, ix, iy, true, L(p + R_FX), L(p + R_FY), L(p + R_FORA))) some = true;
    ponto(L(c), L(c + 1), L(p + R_TF + T_CRA), ix);
    if (some) g_f = 0;
}

// ------------------------------------------------------------ sprites
void sprite(int x) {
    int s = L(g_l + L_SPR), hi = L(g_l + L_FLAG) & LF_HI, i = x >> hi, v, tipo = s & 15, b = L(g_l + L_SPR_F);
    if ((s & 256) != 0) {
        int fx = int(uint(L(g_l + L_SPR_FB) + i * L(g_l + L_SPR_FB + 2)) >> 9u), fy = int(uint(L(g_l + L_SPR_FB + 1) + i * L(g_l + L_SPR_FB + 3)) >> 9u);
        if ((s & 512) != 0) {
            if (((fx | fy) & ~511) != 0) v = 0;
            else v = 0xFF00 | (quadro16((fy & 255) << 9 | (fy & 256) | (fx >> 1 & 255)) >> (((fx & 1) ^ 1) << 3) & 255);
        } else v = ((fx & ~511) | (fy & ~255)) != 0 ? 0 : quadro16(fy << 9 | fx);
    } else {
        v = quadro16(L(g_l + L_SPR_FB) + i);
        if ((s & 128) != 0) v = 0xFF00 | (hi != 0 ? v >> (((x & 1) ^ 1) << 3) & 255 : v >> 8);
    }
    bool jan = (s & 16) != 0, some = false;
    int f = b, pr = 0, cc = 0;
    if ((s & 32) != 0 && (v & 0x8000) != 0) {
        g_c = rgb15(v), f |= F_RGB | L(g_l + L_SPR_CC3);
        if (tipo >= 8) some = (v & 255) == 0;
        else if (jan && tipo >= 2) some = (v & 0x7FFF) == 0;
    } else {
        int n, sd = 0;
        if (tipo >= 8) {
            v &= 255;
            int t = tipo & 3;
            n = tipo >= 12 ? 255 : t == 0 ? 127 : 63;
            if (t < 2) pr = v >> 7 & 1;
            if (t == 1) cc = v >> 6 & 1;
            if (t == 2) pr = v >> 6 & 3;
            if (t == 3) cc = v >> 6 & 3;
        } else if (tipo == 0) pr = v >> 14 & 3, cc = v >> 11 & 7, n = 0x7FF;
        else if (tipo == 1) pr = v >> 13 & 7, cc = v >> 11 & 3, n = 0x7FF;
        else {
            sd = v >> 15 & 1;
            if (tipo == 2) pr = v >> 14 & 1, cc = v >> 11 & 7, n = 0x7FF;
            else if (tipo == 3) pr = v >> 13 & 3, cc = v >> 11 & 3, n = 0x7FF;
            else if (tipo == 4) pr = v >> 13 & 3, cc = v >> 10 & 7, n = 0x3FF;
            else {
                pr = v >> 12 & 7;
                if (tipo == 5) cc = v >> 11 & 1, n = 0x7FF;
                else if (tipo == 6) cc = v >> 10 & 3, n = 0x3FF;
                else cc = v >> 9 & 7, n = 0x1FF;
            }
        }
        some = v == 0;
        int d = v & n, c = C(L(g_l + L_COR) + ((L(g_l + L_SPR_CRA) + d) & 2047));
        g_c = c & 0xFFFFFF;
        if (c < 0) f |= L(g_l + L_SPR_CC3);
        if (jan && sd != 0) f |= F_JAN;
        if (d == n - 1) f |= F_SOMBRA;
        else if (jan) {
            if (tipo >= 2 && tipo < 8) some = (v & 0x7FFF) == 0;
        } else if (sd != 0) {
            if ((v & 0x7FFF) != 0) f |= F_PROPRIA;
            else if ((s & 64) != 0) f |= F_SOMBRA;
            else some = true;
        }
    }
    int t = L(g_l + L_SPR_PR);
    if (!some) f |= (t >> (pr * 3) & 7) << F_PR;
    if ((t >> (24 + pr) & 1) != 0) f |= F_CC;
    g_f = f | (L(g_l + L_SPR_RZ + (cc >> 2)) >> ((cc & 3) << 3) & 31) << F_RZ;
}

// ------------------------------------------------------------ juntar
int t0f, t0c, t0k, t1f, t1c, t1k, t2f, t2c, t2k, t3f, t3c, t3k;   // os quatro da frente
void por(int f, int c, int ordem) {
    int p = f >> F_PR & 7, k = p << 3 | ordem;
    if (p == 0 || k < t3k) return;
    if (k < t2k) { t3f = f, t3c = c, t3k = k; return; }
    t3f = t2f, t3c = t2c, t3k = t2k;
    if (k < t1k) { t2f = f, t2c = c, t2k = k; return; }
    t2f = t1f, t2c = t1c, t2k = t1k;
    if (k < t0k) { t1f = f, t1c = c, t1k = k; return; }
    t1f = t0f, t1c = t0c, t1k = t0k;
    t0f = f, t0c = c, t0k = k;
}
void camada(int n, int x) {
    if (n < 4) rola(n, x);
    else if (n == 6) sprite(x);
    else if (n == 7) g_f = 0, g_c = 0;
    else gira(n - 4, x);
}
int canal(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
int somar(int a, int r, int g, int b) { return canal((a & 255) + r) | canal((a >> 8 & 255) + g) << 8 | canal((a >> 16 & 255) + b) << 16; }

// Volta a cor em 0xBBGGRR.
int ponto_vdp2(int linha, int x) {
    g_l = linha * L_TAM;
    int fl = L(g_l + L_FLAG), bg = L(g_l + L_BG), lc = L(g_l + L_LC), sf = 0, sc = 0;
    g_lc = lc & 127, g_ab = 0, g_coef = 0;
    if ((fl >> LF_SPR & 1) != 0) sprite(x), sf = g_f, sc = g_c;
    bool js = (sf & F_JAN) != 0, j0 = na_janela(0, x), j1 = na_janela(1, x);
    bool sem_cc = janela(controle(7), j0, j1, js);
    t0f = L(g_l + L_FUNDO_F), t0c = L(g_l + L_FUNDO), t0k = 0;
    t1f = 0, t1c = 0, t1k = 0, t2f = 0, t2c = 0, t2k = 0, t3f = 0, t3c = 0, t3k = 0;
    if ((bg & 0x30) != 0) escolher(x, js);
    for (int n = 0; n < 6; n++) {
        if ((bg >> n & 1) == 0) continue;
        int m = n == 5 ? 0 : n;
        if (janela(controle(m), j0, j1, js)) continue;
        camada(n, x);
        por(sem_cc ? g_f & ~F_CC : g_f, g_c, n < 4 ? 4 - n : n == 5 ? 4 : 5);
    }
    if (janela(controle(5), j0, j1, js)) sf = 0;
    else if (sem_cc) sf &= ~F_CC;
    int f, c;
    bool sombra = false;
    if ((sf & F_SOMBRA) != 0) sombra = (sf >> F_PR & 7) != 0 && ((sf >> F_PR & 7) << 3 | 6) > t0k;
    else por(sf, sc, 6);
    f = t0f, c = t0c;
    if ((f & F_CC) != 0) {
        int esp = fl >> LF_ESP & 7, f2 = t1f, c2 = t1c;
        if (esp == E_GRAD) {
            if (((f | f2) & F_GRAD) != 0) {
                int n = L(g_l + L_GRAD);
                camada(n, max(x - 2, 0));
                int a = g_c;
                camada(n, max(x - 1, 0));
                a = media(a, g_c);
                camada(n, x);
                c2 = media(a, g_c);
            }
        } else if ((f & F_LC) != 0) {
            c2 = C(L(g_l + L_COR) + (lc & 0x780) + g_lc) & 0xFFFFFF, f2 = L(g_l + L_LC_F);
            int c3 = t1c;
            if (esp == E_LIN0) c2 = media(c2, (t1f & F_CCL) != 0 ? c3 >> 1 & 0x7F7F7F : c3);
            else if (esp == E_LIN12 && (t1f & F_RGB) != 0) {
                if ((t1f & F_CCL) != 0 && (t2f & F_RGB) != 0) c3 = media(c3, t2c);
                c2 = media(c2, c3);
            }
        } else if (esp >= E_EXT0 && esp <= E_LIN12 && (f2 & F_CCL) != 0) {
            if ((esp & 1) == 0 || (t2f & F_RGB) != 0) c2 = media(c2, t2c);
        }
        if (esp == E_HI12 && (f2 & F_RGB) == 0) c2 = c;
        if ((fl >> LF_SOMA & 1) != 0) c = somar(c, c2 & 255, c2 >> 8 & 255, c2 >> 16 & 255);
        else {
            int a = 31 - (((fl >> LF_RZ2 & 1) != 0 ? f2 : f) >> F_RZ & 31), b = 32 - a;
            c = ((c & 255) * a + (c2 & 255) * b) >> 5 | (((c >> 8 & 255) * a + (c2 >> 8 & 255) * b) >> 5) << 8 | (((c >> 16 & 255) * a + (c2 >> 16 & 255) * b) >> 5) << 16;
        }
    }
    if ((f & F_OFS) != 0) {
        int o = g_l + L_OFS + ((f & F_OFSB) != 0 ? 3 : 0);
        c = somar(c, L(o), L(o + 1), L(o + 2));
    }
    if ((f & F_PROPRIA) != 0 || (sombra && (f & F_RECEBE) != 0)) c = c >> 1 & 0x7F7F7F;
    return c;
}
