// RH-Emu — a conta de um ponto do PowerVR2 (D-130), só com inteiros. Este arquivo entra igual no C++ (pvr_software.cpp) e no
// sombreador (pvr.comp): os dois dão os mesmos pixels. Quem inclui define CONST_INT, SAI, Q, I, T, V, P, X, TEX32, mul_alto e mul_alto_s.
//
// O chip desenha por blocos de 32 × 32 e só pinta o que aparece; aqui é por ponto, com as listas do bloco: acha o opaco da
// frente, depois os recortados (punch-through), depois os translúcidos, do fundo para a frente.
CONST_INT Q_LARG = 0, Q_ALT = 1, Q_BX = 2, Q_BLOCOS = 3, Q_PASSOS = 4, Q_PTREF = 5, Q_NEVOA_TAB = 6, Q_NEVOA_VERT = 7, Q_NEVOA_DENS = 8, Q_LIM_MAX = 9,
          Q_LIM_MIN = 10, Q_SOMBRA = 11, Q_TEXCTL = 12, Q_LISTAS = 16;
CONST_INT T_BORDA = 0, T_BAIXO = 9, T_Z = 10, T_EXP = 13, T_AREA = 14, T_POL = 15, T_VERT = 16, T_LOD = 19, T_TAM = 20;
CONST_INT P_PCW = 0, P_ISP = 1, P_TSP = 2, P_TCW = 3, P_TSP1 = 4, P_TCW1 = 5, P_TAM = 6;
CONST_INT V_U = 0, V_V = 1, V_COR = 2, V_OFS = 3;
CONST_INT L_OPACO = 0, L_VOL = 1, L_TRANS = 2, L_VOL_TRANS = 3, L_RECORTE = 4;
CONST_INT X_NEVOA = 1024, X_SENO = 1152;
CONST_INT kCamadas = 16;

// Onde o ponto cai no triângulo: os três pesos, já multiplicados por 1/W.
int g_p1, g_p2, g_soma;

bool dentro_do(int t, int x, int y) {
    int e0 = T(t) * x + T(t + 1) * y + T(t + 2), e1 = T(t + 3) * x + T(t + 4) * y + T(t + 5), e2 = T(t + 6) * x + T(t + 7) * y + T(t + 8);
    if ((e0 | e1 | e2) < 0) return false;
    int b = T(t + T_BAIXO), n = b >> 16, m = n + 4;
    if (m >= 0) e0 <<= m, e1 <<= m, e2 <<= m;
    else e0 >>= -m, e1 >>= -m, e2 >>= -m;
    if (n >= 0) e0 |= (b & 15) << n, e1 |= (b >> 4 & 15) << n, e2 |= (b >> 8 & 15) << n;
    else if (n >= -4) e0 |= (b & 15) >> -n, e1 |= (b >> 4 & 15) >> -n, e2 |= (b >> 8 & 15) >> -n;
    int p0 = int(mul_alto(uint(e0), uint(T(t + T_Z))));
    g_p1 = int(mul_alto(uint(e1), uint(T(t + T_Z + 1))));
    g_p2 = int(mul_alto(uint(e2), uint(T(t + T_Z + 2))));
    g_soma = p0 + g_p1 + g_p2;
    return true;
}
// A profundidade (1/W) do último ponto de dentro_do, com os bits de um float: maior = mais perto.
uint fundura(int t) {
    if (g_soma <= 0) return 0u;
    int m = findMSB(g_soma);
    uint d = mul_alto(uint(g_soma) << uint(31 - m), uint(T(t + T_AREA)));
    if (int(d) >= 0) d <<= 1u, m--;
    m += T(t + T_EXP);
    if (m <= 0) return 0u;
    if (m > 254) return 0x7F7FFFFFu;
    return uint(m) << 23u | (d >> 8u & 0x7FFFFFu);
}
bool passa(int modo, uint z, uint tem) {
    if (z == tem) return (modo & 2) != 0;
    return z < tem ? (modo & 1) != 0 : (modo & 4) != 0;
}
// Os pesos dos vértices 1 e 2, de 0 a 2^31 - 1.
void pesos(int t, int x, int y, SAI(int) w1, SAI(int) w2) {
    dentro_do(t, x, y);
    w1 = 0, w2 = 0;
    if (g_soma <= 0) return;
    int m = 31 - findMSB(g_soma);
    uint d = uint(g_soma) << uint(m), r = 0x7504F334u - d;   // 1/d: uma reta e três passos de Newton
    for (int k = 0; k < 3; k++) r = mul_alto(r, 0u - mul_alto(d, r)) << 1u;
    w1 = int(min(mul_alto(uint(g_p1) << uint(m), r), 0x7FFFFFFFu));
    w2 = int(min(mul_alto(uint(g_p2) << uint(m), r), 0x7FFFFFFFu));
}
int entre(int a, int b, int c, int w1, int w2) { return a + mul_alto_s((b - a) << 1, w1) + mul_alto_s((c - a) << 1, w2); }
int limitar(int v) { return clamp(v, 0, 255); }
int canal(int c, int s) { return c >> s & 255; }
int juntar4(int a, int r, int g, int b) { return a << 24 | r << 16 | g << 8 | b; }
int cor_entre(int a, int b, int c, int w1, int w2) {
    int r = 0;
    for (int s = 0; s < 32; s += 8) r |= limitar((entre(canal(a, s) << 16, canal(b, s) << 16, canal(c, s) << 16, w1, w2) + 0x8000) >> 16) << s;
    return r;
}

// ------------------------------------------------------------ texturas
int ler16(int a) { return int(TEX32(a >> 2 & 0x1FFFFF) >> uint((a & 2) << 3) & 0xFFFFu); }
int ler8(int a) { return int(TEX32(a >> 2 & 0x1FFFFF) >> uint((a & 3) << 3) & 0xFFu); }
int espalhar(int v) {   // um zero entre cada bit
    v = (v | v << 8) & 0xFF00FF, v = (v | v << 4) & 0xF0F0F0F, v = (v | v << 2) & 0x33333333;
    return (v | v << 1) & 0x55555555;
}
int trancado(int u, int v, int lu, int lv) {   // endereço na textura "twiddled"
    int m = min(lu, lv), k = (1 << m) - 1;
    return espalhar(v & k) | espalhar(u & k) << 1 | (lu > lv ? u >> m : v >> m) << (2 * m);
}
int abrir16(int c, int f) {
    if (f == 0) return ((c & 0x8000) != 0 ? 0xFF000000 : 0) | (c & 0x7C00) << 9 | (c & 0x7000) << 4 | (c & 0x3E0) << 6 | (c & 0x380) << 1 | (c & 31) << 3 | (c >> 2 & 7);
    if (f == 1) return 0xFF000000 | (c & 0xF800) << 8 | (c & 0xE000) << 3 | (c & 0x7E0) << 5 | (c & 0x600) >> 1 | (c & 31) << 3 | (c >> 2 & 7);
    return ((c & 0xF000) << 12 | (c & 0xF00) << 8 | (c & 0xF0) << 4 | (c & 15)) * 17;
}
int abrir_yuv(int c0, int c1, int u) {
    int y = (u & 1) != 0 ? c1 >> 8 : c0 >> 8, cb = (c0 & 255) - 128, cr = (c1 & 255) - 128;
    return juntar4(255, limitar(y + (cr * 11 >> 3)), limitar(y - ((cb * 11 + cr * 22) >> 5)), limitar(y + (cb * 110 >> 6)));
}
// Um texel. `sub`: a base do nível em bytes; lu e lv: os tamanhos dele.
int texel(int tcw, int sub, int u, int v, int lu, int lv) {
    int f = tcw >> 27 & 7, base = (tcw & 0x1FFFFF) << 3;
    bool vq = (tcw & 0x40000000) != 0, palheta = f == 5 || f == 6;
    if (palheta) {
        int n = trancado(u, v, lu, lv), i;
        if (vq) {   // cada índice vale 8 bytes: 4 × 4 pontos de 4 bits ou 2 × 4 de 8
            int b = ler8(base + 2048 + sub + (n >> (f == 5 ? 4 : 3))) * 8 + base;
            i = f == 5 ? ler8(b + ((n & 15) >> 1)) >> ((n & 1) << 2) & 15 : ler8(b + (n & 7));
        } else i = f == 5 ? ler8(base + sub + (n >> 1)) >> ((n & 1) << 2) & 15 : ler8(base + sub + n);
        return X(f == 5 ? (tcw >> 21 & 63) << 4 | i : (tcw >> 25 & 3) << 8 | i);
    }
    int c, par = 0;
    if ((tcw & 0x4000000) != 0) {   // em linhas
        int larg = (tcw & 0x2000000) != 0 ? (Q(Q_TEXCTL) & 31) << 5 : 1 << lu;
        int a = base + (v * larg + u) * 2;
        c = ler16(a), par = f == 3 ? ler16(a ^ 2) : 0;
    } else if (vq) {
        int b = base + ler8(base + 2048 + sub + trancado(u >> 1, v >> 1, max(lu - 1, 0), max(lv - 1, 0))) * 8 + (v & 1) * 2;
        c = ler16(b + (u & 1) * 4), par = f == 3 ? ler16(b + (~u & 1) * 4) : 0;
    } else {
        c = ler16(base + sub + trancado(u, v, lu, lv) * 2);
        if (f == 3) par = ler16(base + sub + trancado(u ^ 1, v, lu, lv) * 2);
    }
    if (f == 3) return (u & 1) != 0 ? abrir_yuv(par, c, 1) : abrir_yuv(c, par, 0);
    if (f == 4) return c;   // relevo: vai cru
    return abrir16(c, f == 7 ? 0 : f);
}
int dobrar(int c, int l, int limita, int espelha) {
    int n = 1 << l;
    if (limita != 0) return clamp(c, 0, n - 1);
    if (espelha != 0 && (c & n) != 0) return n - 1 - (c & (n - 1));
    return c & (n - 1);
}
int nivel_em(int tcw, int l) {   // onde começa o nível de tamanho 2^l de uma textura com níveis
    int f = tcw >> 27 & 7;
    if ((tcw & 0x40000000) != 0 && f != 5 && f != 6) return l == 0 ? 0 : 1 + (0x55555555 & ((1 << (2 * l - 2)) - 1));
    int n = 3 + (0x55555555 & ((1 << (2 * l)) - 1));
    n = f == 5 ? n >> 1 : f == 6 ? n : n * 2;
    return (tcw & 0x40000000) != 0 ? n >> 3 : n;
}
// u e v em texels do nível maior, com 8 bits de fração. nivel: quantos níveis descer.
int textura(int tsp, int tcw, int u, int v, int nivel) {
    int lu = (tsp >> 3 & 7) + 3, lv = (tsp & 7) + 3, sub = 0;
    bool niveis = tcw < 0 && ((tcw & 0x4000000) == 0 || (tcw >> 27 & 7) == 5 || (tcw >> 27 & 7) == 6);
    if (niveis) {
        lv = lu;
        int n = clamp(nivel, 0, lu);
        lu -= n, lv = lu, u >>= n, v >>= n;
        sub = nivel_em(tcw, lu);
    }
    int cu = tsp >> 16 & 1, cv = tsp >> 15 & 1, eu = tsp >> 18 & 1, ev = tsp >> 17 & 1;
    if ((tsp >> 13 & 3) == 0 || (tcw >> 27 & 7) == 4)
        return texel(tcw, sub, dobrar((u - 1) >> 8, lu, cu, eu), dobrar((v - 1) >> 8, lv, cv, ev), lu, lv);   // na divisa de dois, o de baixo
    u -= 128, v -= 128;
    int fu = u & 255, fv = v & 255, u0 = dobrar(u >> 8, lu, cu, eu), u1 = dobrar((u >> 8) + 1, lu, cu, eu), v0 = dobrar(v >> 8, lv, cv, ev), v1 = dobrar((v >> 8) + 1, lv, cv, ev);
    int a = texel(tcw, sub, u0, v0, lu, lv), b = texel(tcw, sub, u1, v0, lu, lv), c = texel(tcw, sub, u0, v1, lu, lv), d = texel(tcw, sub, u1, v1, lu, lv), r = 0;
    if (a == b && a == c && a == d) return a;
    for (int s = 0; s < 32; s += 8) {
        int e = canal(a, s) * (256 - fu) + canal(b, s) * fu, g = canal(c, s) * (256 - fu) + canal(d, s) * fu;
        r |= ((e * (256 - fv) + g * fv + 0x8000) >> 16) << s;
    }
    return r;
}

// ------------------------------------------------------------ a cor de um ponto
int nevoa_tab(uint z) {   // quanto de névoa, de 0 a 255
    int dens = Q(Q_NEVOA_DENS);
    if (z == 0u) return X(X_NEVOA) >> 8 & 255;   // o mais longe
    // z × densidade, limitado de 1 a 256: 3 bits de expoente e 4 de mantissa escolhem a posição.
    int m = int((z & 0x7FFFFFu) | 0x800000u) >> 8, p = m * (dens >> 8 & 255);   // 16 bits × 8 bits (1.7)
    if (p <= 0) return X(X_NEVOA) >> 8 & 255;
    int k = findMSB(p), e = int(z >> 23u) - 127 + (dens << 24 >> 24) + k - 22;
    if (e < 0) return X(X_NEVOA) >> 8 & 255;
    if (e > 7) return X(X_NEVOA + 127) >> 8 & 255;
    int f = k >= 12 ? p >> (k - 12) & 0xFFF : p << (12 - k) & 0xFFF, i = e << 4 | f >> 8, w = X(X_NEVOA + i), fr = f & 255;
    return ((w >> 8 & 255) * (256 - fr) + (w & 255) * fr) >> 8;
}
int misturar(int a, int b, int k) {   // as três cores; o alfa fica
    int r = a & 0xFF000000;
    k += k >> 7;
    for (int s = 0; s < 24; s += 8) r |= (canal(a, s) * (256 - k) + canal(b, s) * k) >> 8 << s;
    return r;
}
int relevo(int c, int k) {
    int s = c >> 8, r = c & 255, k1 = canal(k, 24), k2 = canal(k, 16), k3 = canal(k, 8), q = k & 255;
    // S vai de 0 a 90 graus; R e Q, a volta toda. Os senos têm 14 bits.
    int ss = X(X_SENO + (s >> 2)), cs = X(X_SENO + 64 + (s >> 2)), cr = X(X_SENO + ((r - q + 64) & 255));
    return limitar(k1 + ((k2 * ss + k3 * (cs * cr >> 14)) >> 14));
}
// A cor do triângulo neste ponto. sombra: dentro de um volume.
int pintar(int t, int x, int y, uint z, bool sombra, int recorte) {
    int p = T(t + T_POL) * P_TAM, pcw = P(p + P_PCW), isp = P(p + P_ISP), tsp = P(p + P_TSP), tcw = P(p + P_TCW), seg = 0, w1, w2;
    if (sombra && (pcw & 0x40) != 0) tsp = P(p + P_TSP1), tcw = P(p + P_TCW1), seg = 4;
    int a = T(t + T_VERT) + seg, b = T(t + T_VERT + 1) + seg, c = T(t + T_VERT + 2) + seg;
    pesos(t, x, y, w1, w2);
    bool suave = (isp & 0x800000) != 0, tem_ofs = (isp & 0x1000000) != 0;
    int cor = suave ? cor_entre(V(a + V_COR), V(b + V_COR), V(c + V_COR), w1, w2) : V(c + V_COR), ofs = 0;
    if (tem_ofs) ofs = suave ? cor_entre(V(a + V_OFS), V(b + V_OFS), V(c + V_OFS), w1, w2) : V(c + V_OFS);
    int escala = Q(Q_SOMBRA);
    if (sombra && (pcw & 0x40) == 0 && (pcw & 0x80) != 0 && (escala & 0x100) != 0) {
        int k = escala & 255, nc = cor & 0xFF000000, no = ofs & 0xFF000000;
        for (int s = 0; s < 24; s += 8) nc |= canal(cor, s) * k >> 8 << s, no |= canal(ofs, s) * k >> 8 << s;
        cor = nc, ofs = no;
    }
    int nv = tsp >> 22 & 3;
    if ((tsp & 0x100000) == 0) cor |= 0xFF000000;
    if (nv == 3) cor = (Q(Q_NEVOA_TAB) & 0xFFFFFF) | nevoa_tab(z) << 24;   // a névoa no lugar da cor do polígono
    if ((isp & 0x2000000) != 0) {
        int u = entre(V(a + V_U), V(b + V_U), V(c + V_U), w1, w2), v = entre(V(a + V_V), V(b + V_V), V(c + V_V), w1, w2), nivel = 0;
        if (tcw < 0) {
            // O nível sai da área da textura em um ponto: um valor do triângulo menos 1,5 × log2(1/W).
            int l = int(z >> 23u) * 256 + int(z >> 15u & 255u), d = tsp >> 8 & 15;
            nivel = T(t + T_LOD) - (l * 3 >> 1) + (d == 0 ? 0 : X(X_SENO + 320 + d));
            nivel = max(nivel + 128, 0) >> 8;
        }
        int tx = textura(tsp, tcw, u, v, nivel);
        if ((tcw >> 27 & 7) == 4) tx = juntar4(relevo(tx, ofs), 255, 255, 255), ofs = 0;
        if ((tsp & 0x80000) != 0) tx |= 0xFF000000;
        int modo = tsp >> 6 & 3;
        if (modo == 0) cor = tx;
        else if (modo == 2) cor = misturar(cor, tx, canal(tx, 24));
        else {
            int r = 0;
            for (int s = 0; s < 32; s += 8) { int k = canal(cor, s); r |= canal(tx, s) * (k + (k >> 7)) >> 8 << s; }
            cor = modo == 1 ? (r & 0xFFFFFF) | (tx & 0xFF000000) : r;
        }
        if (tem_ofs) {
            int r = cor & 0xFF000000;
            for (int s = 0; s < 24; s += 8) r |= min(canal(cor, s) + canal(ofs, s), 255) << s;
            cor = r;
        }
    }
    if (recorte >= 0) {
        if (canal(cor, 24) < recorte) return 0;
        cor |= 0xFF000000;
    }
    if ((tsp & 0x200000) != 0) {
        int r = 0;
        for (int s = 0; s < 32; s += 8) r |= clamp(canal(cor, s), canal(Q(Q_LIM_MIN), s), max(canal(Q(Q_LIM_MAX), s), canal(Q(Q_LIM_MIN), s))) << s;
        cor = r;
    }
    if (nv == 0) cor = misturar(cor, Q(Q_NEVOA_TAB), nevoa_tab(z));
    else if (nv == 1 && tem_ofs) cor = misturar(cor, Q(Q_NEVOA_VERT), canal(ofs, 24));
    if (recorte < 0 && tcw < 0 && (tsp >> 14 & 1) != 0 && (isp & 0x2000000) != 0) {   // trilinear em duas passadas
        int k = (tsp >> 8 & 3) << 6, r = 0;
        if ((tsp >> 13 & 1) == 0) k = 256 - k;
        for (int s = 0; s < 32; s += 8) r |= canal(cor, s) * k >> 8 << s;
        cor = r;
    }
    return cor;
}
int fator(int modo, int outra, int as, int ad, int s) {
    int v = (modo >> 1) == 0 ? 0 : (modo >> 1) == 1 ? canal(outra, s) : (modo >> 1) == 2 ? as : ad;
    return (modo & 1) != 0 ? 255 - v : v;
}
int combinar(int f, int d, int tsp) {   // f sobre d
    int mf = tsp >> 29 & 7, md = tsp >> 26 & 7, as = canal(f, 24), ad = canal(d, 24), r = 0;
    for (int s = 0; s < 32; s += 8) {
        int kf = fator(mf, d, as, ad, s), kd = fator(md, f, as, ad, s);
        r |= min((canal(f, s) * (kf + (kf >> 7)) + canal(d, s) * (kd + (kd >> 7))) >> 8, 255) << s;
    }
    return r;
}
bool na_caixa(int c, int bx, int by) { return bx >= (c & 31) && by >= (c >> 5 & 31) && bx <= (c >> 10 & 31) && by <= (c >> 15 & 31); }
// O ponto, na profundidade z, está dentro dos volumes da lista?
bool no_volume(int de, int ate, int x, int y, int caixa, uint z) {
    int par = 0, r = 0;
    for (int k = de; k < ate; k += 2) {
        int c = I(k + 1);
        if (na_caixa(c, caixa & 31, caixa >> 5)) {
            int t = I(k) * T_TAM;
            if (dentro_do(t, x, y) && fundura(t) > z) par ^= 1;
        }
        int fim = c >> 20 & 3;
        if (fim == 1) r |= par, par = 0;
        else if (fim == 2) r &= ~par, par = 0;
    }
    return r != 0;
}

int ponto_pvr(int x, int y) {
    int bloco = (y >> 5) * Q(Q_BX) + (x >> 5), bx = x & 31, by = y & 31, nb = Q(Q_BLOCOS), cor = 0, seg = 0;
    uint z = 0u;
    for (int passo = 0; passo < Q(Q_PASSOS); passo++) {
        int ls = Q_LISTAS + 16 + passo * 5 * nb + bloco, marcas = Q(Q_LISTAS + passo);
        if (passo > 0 && (marcas & 1) != 0) z = 0u;
        // Opacos: só o último que passou na profundidade é pintado.
        int melhor = -1;
        uint zm = 0u;
        int de = Q(ls + L_OPACO * nb), ate = Q(ls + L_OPACO * nb + 1);
        for (int k = de; k < ate; k += 2) {
            if (!na_caixa(I(k + 1), bx, by)) continue;
            int t = I(k) * T_TAM;
            if (!dentro_do(t, x, y)) continue;
            uint n = fundura(t);
            int isp = P(T(t + T_POL) * P_TAM + P_ISP);
            if (!passa(isp >> 29 & 7, n, z)) continue;
            melhor = t, zm = n;
            if ((isp & 0x4000000) == 0) z = n;
        }
        bool corta = false;
        de = Q(ls + L_RECORTE * nb), ate = Q(ls + L_RECORTE * nb + 1);
        for (int k = de; k < ate; k += 2) {
            if (!na_caixa(I(k + 1), bx, by)) continue;
            int t = I(k) * T_TAM;
            if (!dentro_do(t, x, y)) continue;
            uint n = fundura(t);
            int isp = P(T(t + T_POL) * P_TAM + P_ISP);
            if (!passa(isp >> 29 & 7, n, z) || canal(pintar(t, x, y, n, false, Q(Q_PTREF)), 24) == 0) continue;
            melhor = t, zm = n, corta = true;
            if ((isp & 0x4000000) == 0) z = n;
        }
        if (melhor >= 0) {
            bool s = false;
            if ((P(T(melhor + T_POL) * P_TAM) & 0xC0) != 0) {
                de = Q(ls + L_VOL * nb), ate = Q(ls + L_VOL * nb + 1);
                if (ate > de) s = no_volume(de, ate, x, y, by << 5 | bx, zm);
            }
            cor = pintar(melhor, x, y, zm, s, corta ? 0 : -1);
        }
        // Translúcidos: na ordem do jogo, ou do mais longe para o mais perto (o chip ordena por ponto).
        de = Q(ls + L_TRANS * nb), ate = Q(ls + L_TRANS * nb + 1);
        if (ate <= de) continue;
        int vd = Q(ls + L_VOL_TRANS * nb), va = Q(ls + L_VOL_TRANS * nb + 1), feito = -1;
        bool ordenar = (marcas & 2) == 0;
        uint zf = 0u, fz[kCamadas];
        int fk[kCamadas];
        for (int volta = 0; volta < 64; volta++) {
            int n = 0;
            bool sobrou = false;
            for (int k = ordenar ? de : max(de, feito + 2); k < ate; k += 2) {
                if (!na_caixa(I(k + 1), bx, by)) continue;
                int t = I(k) * T_TAM;
                if (!dentro_do(t, x, y)) continue;
                uint nz = fundura(t);
                if (!ordenar) {
                    int isp = P(T(t + T_POL) * P_TAM + P_ISP);
                    if (!passa(isp >> 29 & 7, nz, z)) continue;
                    if ((isp & 0x4000000) == 0) z = nz;
                    fz[n] = nz, fk[n] = k, n++;
                    if (n == kCamadas) { sobrou = true; break; }
                    continue;
                }
                if (nz < z || (feito >= 0 && (nz < zf || (nz == zf && k <= feito)))) continue;
                // Guarda as mais distantes que ainda faltam.
                int j = n;
                if (n == kCamadas) {
                    sobrou = true;
                    if (nz >= fz[n - 1]) continue;
                    j = n - 1;
                } else n++;
                for (; j > 0 && fz[j - 1] > nz; j--) fz[j] = fz[j - 1], fk[j] = fk[j - 1];
                fz[j] = nz, fk[j] = k;
            }
            for (int j = 0; j < n; j++) {
                int t = I(fk[j]) * T_TAM, p = T(t + T_POL) * P_TAM, tsp = P(p + P_TSP);
                bool s = (P(p) & 0xC0) != 0 && va > vd && no_volume(vd, va, x, y, by << 5 | bx, fz[j]);
                if (s && (P(p) & 0x40) != 0) tsp = P(p + P_TSP1);
                int f = (tsp & 0x2000000) != 0 ? seg : pintar(t, x, y, fz[j], s, -1);
                if ((tsp & 0x1000000) != 0) seg = combinar(f, seg, tsp);
                else cor = combinar(f, cor, tsp);
            }
            if (!sobrou) break;
            zf = fz[n - 1], feito = fk[n - 1];
        }
    }
    return cor;
}
