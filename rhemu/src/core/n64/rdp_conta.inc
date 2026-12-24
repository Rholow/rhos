// RH-Emu — a conta de um ponto do RDP (N64, D-124). Este texto entra igual no C++ (rdp_software.cpp) e no sombreador
// (rdp.comp): só usa o que os dois entendem. A matemática segue o parallel-rdp (MIT, origem.md).
//
// Quem inclui define: E(k) palavra k do estado do desenho; P(k) palavra k da forma; L(k) palavra k da linha; LS(k) a mesma
// da linha de baixo; ler_tmem(i) palavra de 16 bits da TMEM; div_mistura(i); inverso_w(i); SAI(tipo), ENTRA_SAI(tipo).

// Palavras do estado
#define E_MODO0 0
#define E_MODO1 1
#define E_COMB0 2
#define E_COMB1 3
#define E_PRIM 4
#define E_ENV 5
#define E_FOG 6
#define E_BLEND 7
#define E_FILL 8
#define E_LOD 9
#define E_K01 10
#define E_K23 11
#define E_K45 12
#define E_CENTRO 13
#define E_ESCALA 14
#define E_USOS 15
#define E_LADRILHO 16
// E_USOS
#define U_TEXEL0 1
#define U_TEXEL1 2
#define U_TEXEL1_SEGUINTE 4
#define U_LOD 8
#define U_RUIDO 16
#define U_RUIDO2 32
#define U_ANTERIOR 64   // em um ciclo, a cor "combinada" é a do pixel anterior: aqui, a do próprio pixel
// Palavras da forma
#define P_MARCAS 0
#define P_YINI 1
#define P_DZ 2
#define P_SEQ 3
#define P_DCDX 4
#define P_DCDY 8
#define P_DSDX 12
#define P_DSDY 16
// P_MARCAS: 0-2 ladrilho, 3-5 nível máximo, 6 virada
// Palavras da linha
#define L_ESQ 0
#define L_DIR 2
#define L_COR 4
#define L_STZW 8
#define L_BASE 12
#define L_FAIXA 13
#define L_VALIDA 14
#define L_TAM 16

#define FB_I4 0
#define FB_I8 1
#define FB_RGBA16 2
#define FB_IA16 3
#define FB_RGBA32 4

int sx9(int v) { return (v << 23) >> 23; }
int bit_de(int v, int b) { return (v >> b) & 1; }
int preso9(int v) { return clamp(sx9(v - 0x80) + 0x80, 0, 255); }
ivec4 preso9_4(ivec4 v) { return ivec4(preso9(v.x), preso9(v.y), preso9(v.z), preso9(v.w)); }
int byte_n(int v, int n) { return (v >> (24 - 8 * n)) & 255; }
ivec4 cor_de(int v) { return ivec4(byte_n(v, 0), byte_n(v, 1), byte_n(v, 2), byte_n(v, 3)); }
int de_cor(ivec4 c) { return (c.x << 24) | (c.y << 16) | (c.z << 8) | c.w; }

int ruido_de(int x, int y, int forma) {
    uint a = uint(x), b = uint(y), c = uint(forma);
    for (int k = 0; k < 3; k++) {
        uint na = ((a >> 8u) ^ b) * 1103515245u, nb = ((b >> 8u) ^ c) * 1103515245u, nc = ((c >> 8u) ^ a) * 1103515245u;
        a = na;
        b = nb;
        c = nc;
    }
    return int(a >> 16u);
}

// ---- coordenadas de textura
// Divide S e T por W. estourou = passou do que cabe.
void dividir_w(int s, int t, int w, SAI(int) rs, SAI(int) rt, ENTRA_SAI(int) estourou) {
    bool vai = w <= 0;
    w &= 0x7FFF;
    int desl = min(14 - findMSB(w), 14);
    int norm = (w << desl) & 0x3FFF;
    int tab = inverso_w(norm >> 8);
    int inv = (((tab >> 16) * (norm & 255)) >> 10) + (tab & 0xFFFF);
    int ps = s * inv, pt = t * inv;
    int masc = 0x3FFFFFFF & -(0x20000000 >> desl);
    int fs = ps & masc, ft = pt & masc;
    if (desl != 14) {
        ps = ps >> (13 - desl);
        pt = pt >> (13 - desl);
        rs = ps;
        rt = pt;
    } else {
        rs = ps << 1;
        rt = pt << 1;
    }
    if (fs != masc && fs != 0) {
        rs = (ps & (1 << 29)) == 0 ? 0x7FFF : -0x8000;
        estourou = 1;
    }
    if (ft != masc && ft != 0) {
        rt = (pt & (1 << 29)) == 0 ? 0x7FFF : -0x8000;
        estourou = 1;
    }
    if (vai) {
        rs = 0x7FFF;
        rt = 0x7FFF;
        estourou = 1;
    }
    rs = clamp(rs, -0x10000, 0xFFFF);
    rt = clamp(rt, -0x10000, 0xFFFF);
}
void coordenada(int s, int t, int w, SAI(int) rs, SAI(int) rt, ENTRA_SAI(int) estourou) {
    if (bit_de(E(E_MODO0), 19) != 0) {
        dividir_w(s >> 16, t >> 16, w >> 16, rs, rt, estourou);
    } else {
        rs = s >> 16;
        rt = t >> 16;
    }
}

// ---- ladrilhos
#define LAD_FMT(a) (a & 7)
#define LAD_TAM(a) ((a >> 4) & 3)
#define LAD_PALETA(a) ((a >> 8) & 15)
#define LAD_INI(a) ((a >> 12) & 0xFFF)
#define LAD_PASSO(b) (b & 0xFFF)

int mascarar(int v, int masc, int espelha) {
    if (masc != 0) {
        int m = 1 << masc;
        if (espelha != 0) v ^= max((v & m) - 1, 0);
        v &= m - 1;
    }
    return v;
}
int masc_s(int b, int s) { return mascarar(s, (b >> 12) & 15, (b >> 28) & 1); }
int masc_t(int b, int t) { return mascarar(t, (b >> 16) & 15, (b >> 29) & 1); }
int deslocar(int c, int d) {
    c = clamp(c, -0x8000, 0x7FFF);
    if (d < 11) return c >> d;
    return (c << (32 - d)) >> 16;
}
int prender_coord(int c, int d, int lo, int hi, int prende) {
    c = deslocar(c, d);
    if (prende != 0) {
        if ((c >> 3) >= hi) return (((hi >> 2) - (lo >> 2)) & 0x3FF) << 5;
        return max(c - (lo << 3), 0);
    }
    return c - (lo << 3);
}

int tmem8(int b) { return (ler_tmem((b >> 1) & 0x7FF) >> (8 - 8 * (b & 1))) & 255; }

ivec4 cor16(int v) {
    int r = (v >> 11) & 31, g = (v >> 6) & 31, b = (v >> 1) & 31;
    return ivec4((r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2), (v & 1) * 255);
}
ivec4 ia16(int v) { return ivec4(v >> 8, v >> 8, v >> 8, v & 255); }

// O índice cru de um texel de 4, 8 ou 16 bits (o que vai para a paleta).
int texel_indice(int a, int b, int s, int t) {
    int tam = LAD_TAM(a), o = LAD_INI(a) + LAD_PASSO(b) * t, vira = (t & 1) << 2;
    if (tam == 0) {
        int v = tmem8(((o + (s >> 1)) & 0x7FF) ^ vira);
        return ((v >> (4 - 4 * (s & 1))) & 15) | (LAD_PALETA(a) << 4);
    }
    if (tam == 1) return tmem8(((o + s) & 0x7FF) ^ vira);
    return ler_tmem((((o + s * 2) & 0x7FF) ^ vira) >> 1) >> 8;
}
// canto = 0 a 3: cada um dos quatro texels da amostra lê o seu banco da paleta.
ivec4 texel_paleta(int a, int b, int s, int t, int canto, int troca) {
    int i = (texel_indice(a, b, s, t) << 2) + canto;
    // A TMEM é guardada na ordem do console; os bancos são lidos com a troca que o RDP faz.
    int v = ler_tmem(0x400 | (i ^ troca ^ 1));
    return bit_de(E(E_MODO0), 14) != 0 ? ia16(v) : cor16(v);
}
ivec4 texel(int a, int b, int s, int t) {
    int fmt = LAD_FMT(a), tam = LAD_TAM(a), o = LAD_INI(a) + LAD_PASSO(b) * t, vira = (t & 1) << 2;
    if (tam == 0) {
        int v = tmem8(((o + (s >> 1)) & 0xFFF) ^ vira);
        v = (v >> (4 - 4 * (s & 1))) & 15;
        if (fmt == 3) {
            int i = v & 14;
            i = (i << 4) | (i << 1) | (i >> 2);
            return ivec4(i, i, i, (v & 1) * 255);
        }
        v |= (fmt == 2 ? LAD_PALETA(a) : v) << 4;
        return ivec4(v, v, v, v);
    }
    if (tam == 1) {
        int v = tmem8(((o + s) & 0xFFF) ^ vira);
        if (fmt == 3) {
            int i = v >> 4, f = v & 15;
            i |= i << 4;
            return ivec4(i, i, i, f | (f << 4));
        }
        return ivec4(v, v, v, v);
    }
    if (tam == 3 && fmt == 0) {
        int k = (((o + s * 2) & 0x7FF) ^ vira) >> 1;
        int u = ler_tmem(k), v = ler_tmem(k | 0x400);
        return ivec4(u >> 8, u & 255, v >> 8, v & 255);
    }
    int v16 = ler_tmem((((o + s * 2) & 0xFFF) ^ vira) >> 1);
    if (tam == 2 && fmt == 0) return cor16(v16);
    if (tam == 2 && fmt == 3) return ia16(v16);
    return ivec4(v16 >> 8, v16 & 255, v16 >> 8, v16 & 255);
}
ivec4 texel_yuv(int a, int b, int s, int t, int sc) {
    int o = LAD_INI(a) + LAD_PASSO(b) * t, vira = (t & 1) << 2;
    int y = tmem8((((o + s) & 0x7FF) ^ vira) | 0x800);
    int c = ler_tmem((((o + sc * 2) & 0x7FF) ^ vira) >> 1);
    return ivec4((c >> 8) - 128, (c & 255) - 128, y, y);
}

ivec4 converter(ivec4 c) {
    int k0 = E(E_K01) >> 16, k1 = (E(E_K01) << 16) >> 16, k2 = E(E_K23) >> 16, k3 = (E(E_K23) << 16) >> 16;
    int x = sx9(c.x), y = sx9(c.y), z = sx9(c.z);
    return ivec4(z + ((k0 * y + 0x80) >> 8), z + ((k1 * x + k2 * y + 0x80) >> 8), z + ((k3 * x + 0x80) >> 8), z);
}
int tres(int base, int c10, int c01, int fx, int fy) { return (((c10 - base) * fx + (c01 - base) * fy + 16) >> 5) + base; }

// Uma amostra de textura (o filtro do N64 usa três dos quatro texels).
ivec4 amostra(int lad, int s, int t, bool converte, bool bilinear, ivec4 antes) {
    int a = E(E_LADRILHO + 4 * lad), b = E(E_LADRILHO + 4 * lad + 1), cs = E(E_LADRILHO + 4 * lad + 2), ct = E(E_LADRILHO + 4 * lad + 3);
    int modo = E(E_MODO0);
    bool paleta = bit_de(modo, 15) != 0, quatro = bit_de(modo, 13) != 0, meio_liga = bit_de(modo, 12) != 0;
    s = prender_coord(s, (b >> 20) & 15, cs & 0xFFFF, (cs >> 16) & 0xFFFF, (b >> 30) & 1);
    t = prender_coord(t, (b >> 24) & 15, ct & 0xFFFF, (ct >> 16) & 0xFFFF, (b >> 31) & 1);
    int fx = 0, fy = 0;
    if (quatro || paleta) {
        fx = s & 31;
        fy = t & 31;
    }
    s >>= 5;
    t >>= 5;
    int s0 = masc_s(b, s), t0 = masc_t(b, t), s1 = masc_s(b, s + 1), t1 = masc_t(b, t + 1);
    int td = max(t1 - t0, -255);
    t1 = (t0 & 255) + td;
    t0 &= 255;
    bool meio = meio_liga && bilinear && fx == 16 && fy == 16;
    int soma = fx + fy;
    int troca = soma >= 32 ? 2 : 1;
    if (meio) soma = 0;
    bool cima = soma >= 32;
    bool yuv = LAD_FMT(a) == 1 && !paleta;
    int cfx = ((s0 & 1) << 4) | (fx >> 1);
    ivec4 base, c10 = ivec4(0, 0, 0, 0), c01 = ivec4(0, 0, 0, 0), c11 = ivec4(0, 0, 0, 0);
    if (yuv) {
        int sc0 = s0 >> 1, sc1 = (s1 + (s1 - s0)) >> 1;
        base = texel_yuv(a, b, s0, t0, sc0);
        if (quatro) {
            c10 = texel_yuv(a, b, s1, t0, sc1);
            c01 = texel_yuv(a, b, s0, t1, sc0);
            c11 = texel_yuv(a, b, s1, t1, sc1);
        }
    } else if (paleta) {
        int bs = cima ? s1 : s0, bt = cima ? t1 : t0;
        if (!quatro) {
            bs = s0;
            bt = t0;
            s1 = s0;
            t1 = t0;
        }
        base = texel_paleta(a, b, bs, bt, cima ? 3 : 0, troca);
        if (bilinear) {
            c10 = texel_paleta(a, b, s1, t0, 1, troca);
            c01 = texel_paleta(a, b, s0, t1, 2, troca);
        }
        if (meio) c11 = texel_paleta(a, b, s1, t1, 3, troca);
    } else {
        base = texel(a, b, cima ? s1 : s0, cima ? t1 : t0);
        if (quatro) {
            c10 = texel(a, b, s1, t0);
            c01 = texel(a, b, s0, t1);
        }
        if (meio) c11 = texel(a, b, s1, t1);
    }
    ivec4 r = base;
    if (converte) {
        int px = sx9(antes.x), py = sx9(antes.y), pz = sx9(antes.z);
        if (!quatro) return ivec4(pz, pz, pz, pz);
        bool meio_c = yuv ? meio_liga && cfx == 16 && fy == 16 : meio;
        bool cima_c = yuv ? cfx + fy >= 32 && !meio_c : cima;
        int ax = cima_c ? py : px, ay = cima_c ? px : py, bx = cima ? py : px, by = cima ? px : py;
        if (meio_c) {
            r.x = ax * (c01.x - c11.x) + ay * (c10.x - c11.x) + ((base.x - c11.x) << 6) + 0x80;
            r.y = ax * (c01.y - c11.y) + ay * (c10.y - c11.y) + ((base.y - c11.y) << 6) + 0x80;
        } else {
            int ox = cima_c && yuv ? c11.x : base.x, oy = cima_c && yuv ? c11.y : base.y;
            r.x = ax * (c10.x - ox) + ay * (c01.x - ox) + 0x80;
            r.y = ax * (c10.y - oy) + ay * (c01.y - oy) + 0x80;
        }
        if (meio) {
            r.z = bx * (c01.z - c11.z) + by * (c10.z - c11.z) + ((base.z - c11.z) << 6) + 0x80;
            r.w = bx * (c01.w - c11.w) + by * (c10.w - c11.w) + ((base.w - c11.w) << 6) + 0x80;
        } else {
            int oz = cima && yuv ? c11.z : base.z, ow = cima && yuv ? c11.w : base.w;
            r.z = bx * (c10.z - oz) + by * (c01.z - oz) + 0x80;
            r.w = bx * (c10.w - ow) + by * (c01.w - ow) + 0x80;
        }
        return ivec4((r.x >> 8) + pz, (r.y >> 8) + pz, (r.z >> 8) + pz, (r.w >> 8) + pz);
    }
    if (yuv) {
        if (quatro) {
            bool cc = cfx + fy >= 32;
            if (bilinear) {
                if (meio_liga && cfx == 16 && fy == 16) {
                    r.x = (base.x + c10.x + c11.x + c01.x + 2) >> 2;
                    r.y = (base.y + c10.y + c11.y + c01.y + 2) >> 2;
                } else {
                    r.x = tres(cc ? c11.x : base.x, c10.x, c01.x, cc ? 32 - fy : cfx, cc ? 32 - cfx : fy);
                    r.y = tres(cc ? c11.y : base.y, c10.y, c01.y, cc ? 32 - fy : cfx, cc ? 32 - cfx : fy);
                }
                if (meio) r.z = (base.z + c10.z + c11.z + c01.z + 2) >> 2;
                else r.z = tres(cima ? c11.z : base.z, c10.z, c01.z, cima ? 32 - fy : fx, cima ? 32 - fx : fy);
                r.w = r.z;
            } else {
                r = ivec4(cc ? c11.x : base.x, cc ? c11.y : base.y, cima ? c11.z : base.z, cima ? c11.w : base.w);
            }
        }
    } else if (meio) {
        r = ivec4((base.x + c01.x + c10.x + c11.x + 2) >> 2, (base.y + c01.y + c10.y + c11.y + 2) >> 2, (base.z + c01.z + c10.z + c11.z + 2) >> 2,
                  (base.w + c01.w + c10.w + c11.w + 2) >> 2);
    } else if (bilinear && (quatro || paleta)) {
        int gx = cima ? 32 - fy : fx, gy = cima ? 32 - fx : fy;
        r = ivec4(tres(base.x, c10.x, c01.x, gx, gy), tres(base.y, c10.y, c01.y, gx, gy), tres(base.z, c10.z, c01.z, gx, gy), tres(base.w, c10.w, c01.w, gx, gy));
    }
    if (!bilinear) r = converter(r);
    return r;
}

// A palavra de 16 bits que o modo de cópia tira da TMEM (até 4 pontos de uma vez).
int palavra_copia(int a, int b, int s, int t, int o) {
    bool paleta = bit_de(E(E_MODO0), 15) != 0;
    int tam = LAD_TAM(a), masc = tam == 3 || paleta ? 0x3FF : 0x7FF, ds = min(tam, 2);
    bool alta = o < 2;
    if (alta && tam != 2 && !paleta) {
        s += 2 * o;
        int tt = masc_t(b, t), linha = LAD_INI(a) + LAD_PASSO(b) * tt, r = 0;
        for (int k = 0; k < 2; k++) {
            int n = ((linha * 2 + (masc_s(b, s + k) << ds)) & 0x1FFF) ^ ((tt & 1) * 8);
            int v = ler_tmem((n >> 2) & masc);
            if (tam == 1) v = (v >> (8 - 4 * (n & 2))) & 255;
            else if (tam == 0) v = ((v >> (12 - 4 * (n & 3))) & 15) * 0x11;
            else v >>= 8;
            r = (r << 8) | v;
        }
        return r;
    }
    s += o;
    int tt = masc_t(b, t), n = (((LAD_INI(a) + LAD_PASSO(b) * tt) * 2 + (masc_s(b, s) << ds)) & 0x1FFF) ^ ((tt & 1) * 8);
    int v = ler_tmem((n >> 2) & masc);
    if (paleta) {
        if (tam == 0) v = (((v >> (12 - 4 * (n & 3))) & 15) | (LAD_PALETA(a) << 4)) << 2;
        else v = ((v >> (8 - 4 * (n & 2))) & 255) << 2;
        v = ler_tmem((v + o) | 0x400);
    }
    return v;
}

// ---- combinador
int expandir(int v) { return sx9(v - 0x80) + 0x80; }
int equacao(int a, int b, int c, int d) { return (((expandir(a) - expandir(b)) * sx9(c) + 0x80) >> 8) + expandir(d); }

int alfa_soma(int k, int comb, int t0, int t1, int som) {
    if (k == 0) return comb;
    if (k == 1) return t0;
    if (k == 2) return t1;
    if (k == 3) return E(E_PRIM) & 255;
    if (k == 4) return som;
    if (k == 5) return E(E_ENV) & 255;
    if (k == 6) return 256;
    return 0;
}
int alfa_vezes(int k, int lod, int t0, int t1, int som) {
    if (k == 0) return lod;
    if (k == 1) return t0;
    if (k == 2) return t1;
    if (k == 3) return E(E_PRIM) & 255;
    if (k == 4) return som;
    if (k == 5) return E(E_ENV) & 255;
    if (k == 6) return E(E_LOD) & 255;
    return 0;
}
ivec4 igual4(int v) { return ivec4(v, v, v, v); }
// As entradas que são cor em todos os casos (0-5).
ivec4 cor_soma(int k, ivec4 comb, ivec4 t0, ivec4 t1, ivec4 som) {
    if (k == 0) return comb;
    if (k == 1) return t0;
    if (k == 2) return t1;
    if (k == 3) return cor_de(E(E_PRIM));
    if (k == 4) return som;
    return cor_de(E(E_ENV));
}
ivec4 combinar(int ciclo, ivec4 comb, ivec4 t0, ivec4 t1, ivec4 som, int lod, int ruido) {
    int u = E(E_COMB0), v = E(E_COMB1);
    int ra, rb, rc, rd, aa, ab, ac, ad;
    if (ciclo == 0) {
        ra = (u >> 20) & 15; rc = (u >> 15) & 31; rb = (v >> 28) & 15; rd = (v >> 15) & 7;
        aa = (u >> 12) & 7; ac = (u >> 9) & 7; ab = (v >> 12) & 7; ad = (v >> 9) & 7;
    } else {
        ra = (u >> 5) & 15; rc = u & 31; rb = (v >> 24) & 15; rd = (v >> 6) & 7;
        aa = (v >> 21) & 7; ac = (v >> 18) & 7; ab = (v >> 3) & 7; ad = v & 7;
    }
    ivec4 a, b, c, d;
    if (ra < 6) a = cor_soma(ra, comb, t0, t1, som);
    else a = igual4(ra == 6 ? 256 : ra == 7 ? ruido : 0);
    if (rb < 6) b = cor_soma(rb, comb, t0, t1, som);
    else if (rb == 6) b = cor_de(E(E_CENTRO));
    else b = igual4(rb == 7 ? (E(E_K45) >> 16) & 0x1FF : 0);
    if (rc < 6) c = cor_soma(rc, comb, t0, t1, som);
    else if (rc == 6) c = cor_de(E(E_ESCALA));
    else {
        int k = 0;
        if (rc == 7) k = comb.w;
        else if (rc == 8) k = t0.w;
        else if (rc == 9) k = t1.w;
        else if (rc == 10) k = E(E_PRIM) & 255;
        else if (rc == 11) k = som.w;
        else if (rc == 12) k = E(E_ENV) & 255;
        else if (rc == 13) k = lod;
        else if (rc == 14) k = E(E_LOD) & 255;
        else if (rc == 15) k = E(E_K45) & 0x1FF;
        c = igual4(k);
    }
    if (rd < 6) d = cor_soma(rd, comb, t0, t1, som);
    else d = igual4(rd == 6 ? 256 : 0);
    int alfa = equacao(alfa_soma(aa, comb.w, t0.w, t1.w, som.w), alfa_soma(ab, comb.w, t0.w, t1.w, som.w), alfa_vezes(ac, lod, t0.w, t1.w, som.w),
                       alfa_soma(ad, comb.w, t0.w, t1.w, som.w));
    return ivec4(equacao(a.x, b.x, c.x, d.x), equacao(a.y, b.y, c.y, d.y), equacao(a.z, b.z, c.z, d.z), alfa);
}

// ---- profundidade
int z_abrir(int z) {
    int e = z >> 11;
    return ((z & 0x7FF) << max(6 - e, 0)) + 0x40000 - (0x40000 >> e);
}
int z_fechar(int z) {
    int e = clamp(17 - findMSB(max(0x3FFFF - z, 1)), 0, 7);
    return (e << 11) + ((z >> max(6 - e, 0)) & 0x7FF);
}

// ---- misturador
ivec4 cor_mistura(int k, ivec4 ponto, ivec4 mem) {
    if (k == 0) return ponto;
    if (k == 1) return mem;
    if (k == 2) return cor_de(E(E_BLEND));
    return cor_de(E(E_FOG));
}
ivec4 misturar(int ciclo, ivec4 ponto, ivec4 mem, int alfa_som, bool mistura, bool vazou, int d0, int d1, bool ultimo) {
    int m = E(E_MODO1), d = ciclo == 0 ? 2 : 0;
    int p = (m >> (28 + d)) & 3, a = (m >> (24 + d)) & 3, q = (m >> (20 + d)) & 3, b = (m >> (16 + d)) & 3;
    ivec4 c1 = cor_mistura(q, ponto, mem);
    if (ultimo && bit_de(m, 7) != 0 && !vazou) return c1;
    ivec4 c0 = cor_mistura(p, ponto, mem);
    if (ultimo && (!mistura || (a == 0 && b == 0 && ponto.w == 255))) return c0;
    int a0 = 0, a1 = 0;
    if (a == 0) a0 = ponto.w;
    else if (a == 1) a0 = E(E_FOG) & 255;
    else if (a == 2) a0 = alfa_som;
    if (b == 0) a1 = ~a0 & 255;
    else if (b == 1) a1 = mem.w;
    else if (b == 2) a1 = 255;
    a0 >>= 3;
    a1 >>= 3;
    if (b == 1) {
        a0 = (a0 >> d0) & 0x3C;
        a1 = (a1 >> d1) | 3;
    }
    ivec4 r = ivec4(c0.x * a0 + c1.x * (a1 + 1), c0.y * a0 + c1.y * (a1 + 1), c0.z * a0 + c1.z * (a1 + 1), 0);
    if (!ultimo || bit_de(m, 14) != 0) return ivec4((r.x >> 5) & 255, (r.y >> 5) & 255, (r.z >> 5) & 255, 0);
    int s = ((a0 >> 2) + (a1 >> 2) + 1) << 11;
    return ivec4(div_mistura(s | ((r.x >> 2) & 0x7FF)), div_mistura(s | ((r.y >> 2) & 0x7FF)), div_mistura(s | ((r.z >> 2) & 0x7FF)), 0);
}
int pontilhar(int c, int d) {
    int alvo = c > 247 ? 255 : (c & 0xF8) + 8;
    return d < (c & 7) ? alvo : c;
}

// ---- o ponto. cor = RGBA de 8 bits (a cobertura nos 3 bits de cima do alfa); prof = z comprimido << 4 | dz.
// Devolve 1 se a cor mudou, 2 se a profundidade mudou.
int ponto_rdp(int x, int y, int indice, int fb, ENTRA_SAI(int) cor, ENTRA_SAI(int) prof) {
    int m0 = E(E_MODO0), m1 = E(E_MODO1), tipo = (m0 >> 20) & 3, usos = E(E_USOS);
    int marcas = P(P_MARCAS), virada = bit_de(marcas, 6), x0 = L(L_FAIXA) & 0xFFFF, x1 = (L(L_FAIXA) >> 16) & 0xFFFF;
    int lad = marcas & 7;
    if (tipo >= 2) {
        if (x < x0 || x > x1) return 0;
        int c;
        if (tipo == 3) {  // preencher
            c = E(E_FILL);
            if (fb == FB_RGBA32) {
                cor = c;
                return 1;
            }
            if (fb == FB_I4) {
                cor = 0;
                return 1;
            }
            if (fb == FB_I8) {
                c = (c >> (24 - 8 * (indice & 3))) & 255;
                cor = (c << 24) | (c << 16) | (c << 8) | c;
                return 1;
            }
            c = (c >> (16 - 16 * (indice & 1))) & 0xFFFF;
            if (fb == FB_IA16) {
                cor = ((c >> 8) * 0x1010100) | (c & 255);
                return 1;
            }
        } else {  // copiar
            int passo = fb == FB_I8 ? 8 : 4;
            int dx = virada != 0 ? x - x0 : x1 - x, off = dx & (passo - 1), v = (dx >> (passo == 8 ? 3 : 2)) * (virada != 0 ? 1 : -1);
            int s, t, e = 0;
            coordenada(L(L_STZW) + (P(P_DSDX) & ~31) * v, L(L_STZW + 1) + (P(P_DSDX + 1) & ~31) * v, L(L_STZW + 3) + (P(P_DSDX + 3) & ~31) * v, s, t, e);
            int a = E(E_LADRILHO + 4 * lad), b = E(E_LADRILHO + 4 * lad + 1);
            s = (deslocar(s, (b >> 20) & 15) - ((E(E_LADRILHO + 4 * lad + 2) & 0xFFFF) << 3)) >> 5;
            t = (deslocar(t, (b >> 24) & 15) - ((E(E_LADRILHO + 4 * lad + 3) & 0xFFFF) << 3)) >> 5;
            if (fb == FB_I8) c = (palavra_copia(a, b, s, t, off >> 1) >> (8 - 8 * (off & 1))) & 255;
            else c = fb == FB_I4 ? 0 : palavra_copia(a, b, s, t, off);
            if ((m1 & 1) != 0 && fb == FB_RGBA16 && (c & 1) == 0) return 0;
            if (fb == FB_I4) {
                cor = 0;
                return 1;
            }
            if (fb == FB_I8) {
                cor = c * 0x1010101;
                return 1;
            }
            if (fb != FB_RGBA16) return 0;
        }
        cor = ((c & 0xF800) << 16) | ((c & 0x7C0) << 13) | ((c & 0x3E) << 10) | ((c & 1) * 0xE0);
        return 1;
    }

    // Cobertura: 8 amostras por ponto, duas em cada uma das quatro linhas de dentro.
    int cob = 0;
    for (int k = 0; k < 4; k++) {
        int e = (L(L_ESQ + (k >> 1)) >> (16 * (k & 1))) & 0xFFFF, d = (L(L_DIR + (k >> 1)) >> (16 * (k & 1))) & 0xFFFF;
        int p = (x << 3) + ((k & 1) << 1);
        if (p >= e && p < d) cob |= 1 << (2 * k);
        p += 4;
        if (p >= e && p < d) cob |= 2 << (2 * k);
    }
    bool aa = bit_de(m1, 3) != 0;
    if (cob == 0 || (!aa && (cob & 1) == 0)) return 0;
    int n = bitCount(cob), prim = findLSB(cob);
    int dy4 = prim >> 1, dx4 = ((prim & 1) << 1) + (dy4 & 1);
    int dx = x - L(L_BASE), sentido = virada != 0 ? 1 : -1;
    bool dois = tipo == 1;

    ivec4 som;
    {
        ivec4 c = ivec4(L(L_COR), L(L_COR + 1), L(L_COR + 2), L(L_COR + 3));
        ivec4 gx = ivec4(P(P_DCDX), P(P_DCDX + 1), P(P_DCDX + 2), P(P_DCDX + 3)), gy = ivec4(P(P_DCDY), P(P_DCDY + 1), P(P_DCDY + 2), P(P_DCDY + 3));
        c = (((c + (gx & ~31) * dx) >> 14) << 2) + (gx >> 14) * dx4 + (gy >> 14) * dy4;
        // Contas de 16 bits, como no chip.
        c = ((c << 16) >> 16) >> 4;
        som = preso9_4(c);
    }
    int ds = P(P_DSDX) & ~31, dt = P(P_DSDX + 1) & ~31, dw = P(P_DSDX + 3) & ~31;
    int ps = L(L_STZW) + ds * dx, pt = L(L_STZW + 1) + dt * dx, pw = L(L_STZW + 3) + dw * dx;
    int s = 0, t = 0, estourou = 0;
    if ((usos & (U_TEXEL0 | U_TEXEL1 | U_LOD)) != 0) coordenada(ps, pt, pw, s, t, estourou);
    int z = L(L_STZW + 2) + P(P_DSDX + 2) * dx;
    z = (((z >> 10) << 2) + dx4 * (P(P_DSDX + 2) >> 10) + dy4 * (P(P_DSDY + 2) >> 10)) >> 5;
    z = clamp((((z - (1 << 17)) << 13) >> 13) + (1 << 17), 0, 0x3FFFF);

    int lad1 = (lad + 1) & 7, lod = 0;
    if ((usos & U_LOD) != 0) {
        int sx, tx, sy, ty, nivel = (marcas >> 3) & 7, desl = 0;
        coordenada(ps + sentido * ds, pt + sentido * dt, pw + sentido * dw, sx, tx, estourou);
        coordenada(ps + (P(P_DSDY) & ~0x7FFF), pt + (P(P_DSDY + 1) & ~0x7FFF), pw + (P(P_DSDY + 3) & ~0x7FFF), sy, ty, estourou);
        bool afia = bit_de(m0, 17) != 0, detalhe = bit_de(m0, 18) != 0, perto = false, longe = false;
        if (estourou != 0) {
            longe = true;
            lod = 255;
        } else {
            int ax = sx - s, bx = tx - t, ay = sy - s, by = ty - t;
            ax ^= ax >> 31;
            bx ^= bx >> 31;
            ay ^= ay >> 31;
            by ^= by >> 31;
            int d = max(max(ax, bx), max(ay, by));
            if (d >= 0x4000) {
                longe = true;
                lod = 255;
                desl = nivel;
            } else if (d < 32) {
                longe = nivel == 0;
                perto = true;
                if (!afia && !detalhe) lod = longe ? 255 : 0;
                else lod = (max((E(E_LOD) >> 8) & 31, d) << 3) + (afia ? -256 : 0);
            } else {
                int base = max(findMSB(d >> 5), 0);
                longe = base >= nivel;
                if (longe && !afia && !detalhe) {
                    lod = 255;
                } else {
                    lod = ((d << 3) >> base) & 255;
                    desl = base;
                }
            }
        }
        if (bit_de(m0, 16) != 0) {
            if (longe) desl = nivel;
            if (!detalhe) {
                lad = (lad + desl) & 7;
                lad1 = longe || (!afia && perto) ? lad : (lad + 1) & 7;
            } else {
                lad1 = (lad + desl + (longe || perto ? 1 : 2)) & 7;
                lad = (lad + desl + (perto ? 0 : 1)) & 7;
            }
        }
    }

    ivec4 t0 = ivec4(0, 0, 0, 0), t1 = ivec4(0, 0, 0, 0);
    bool bi0 = bit_de(m0, 11) != 0, bi1 = bit_de(m0, 10) != 0, conv = bit_de(m0, 9) != 0;
    if ((usos & U_TEXEL0) != 0) t0 = amostra(lad, s, t, false, bi0, t0);
    if ((usos & U_TEXEL1_SEGUINTE) != 0) {  // no modo de 1 ciclo, o texel 1 é o do ponto seguinte
        int e2 = 0;
        if (x == (virada != 0 ? x1 : x0) && ((L(L_VALIDA) << 15) >> 16) >= 8 && (LS(L_VALIDA) & 1) != 0) coordenada(LS(L_STZW), LS(L_STZW + 1), LS(L_STZW + 3), s, t, e2);
        else coordenada(ps + sentido * ds, pt + sentido * dt, pw + sentido * dw, s, t, e2);
        lad1 = lad;
    }
    if ((usos & (U_TEXEL1 | U_TEXEL1_SEGUINTE)) != 0) t1 = conv && !bi1 ? converter(t0) : amostra(lad1, s, t, conv, bi1, t0);

    int ruido = 0;
    if ((usos & U_RUIDO) != 0) ruido = ruido_de(x, y, P(P_SEQ));
    int rc = ((ruido & 7) << 6) | 0x20;
    int modo_cor = (m0 >> 6) & 3, modo_alfa = (m0 >> 4) & 3;
    int yp = (y >> bit_de(marcas, 7)) & 3, xp = x & 3;
    // Matrizes 4 × 4: a "mágica" e a de Bayer, um valor por meio byte.
    int magica = ((yp < 2 ? 0x35247160 : 0x06174253) >> (4 * ((yp & 1) * 4 + xp))) & 7;
    int bayer = ((yp < 2 ? 0x15045140 : 0x26376273) >> (4 * ((yp & 1) * 4 + xp))) & 7;
    int pc = 0, pa = 0;
    if (modo_cor < 2) pc = (modo_cor == 0 ? magica : bayer) * 73;
    else if (modo_cor == 2) pc = ruido & 0x1FF;
    if (modo_alfa == 2) pa = ruido & 7;
    else if (modo_alfa < 2) {
        pa = modo_cor >= 2 ? (modo_cor == 2 ? magica : bayer) : pc & 7;
        if (modo_alfa == 1) pa = ~pa & 7;
    }

    bool vezes = bit_de(m1, 12) != 0, da_cob = bit_de(m1, 13) != 0, testa = (m1 & 1) != 0;
    int alfa_ref = 0;
    ivec4 c = ivec4(0, 0, 0, 0);
    if (dois) {
        c = combinar(0, c, t0, t1, som, lod, rc);
        if (testa) {
            int a = preso9(c.w);
            a += (a + 1) >> 8;
            if (da_cob) a = vezes ? (a * n + 4) >> 3 : n << 5;
            else a += pa;
            alfa_ref = clamp(a, 0, 255);
        }
        if ((usos & U_RUIDO2) != 0) rc = ((ruido_de(x + 1023, y + 7, P(P_SEQ) + 11) & 7) << 6) | 0x20;
        c = combinar(1, c, t1, t0, som, lod, rc);
    } else {
        if ((usos & U_ANTERIOR) != 0) c = preso9_4(combinar(1, c, t0, t1, som, lod, rc));
        c = combinar(1, c, t0, t1, som, lod, rc);
    }
    c = preso9_4(c);
    {
        int a = c.w + ((c.w + 1) >> 8), k = n << 5;
        if (vezes) {
            k = (a * n + 4) >> 3;
            n = k >> 5;
        }
        a = da_cob ? k : a + pa;
        c.w = clamp(a, 0, 255);
    }
    if (!dois) alfa_ref = c.w;
    if (aa && n == 0) return 0;
    if (testa && alfa_ref < (bit_de(m1, 1) != 0 ? ruido & 255 : E(E_BLEND) & 255)) return 0;
    int alfa_som = min(som.w + pa, 255);

    // Memória
    ivec4 mem = cor_de(cor);
    if (fb == FB_I4) mem = ivec4(0, 0, 0, 0);
    else if (fb == FB_RGBA16) mem = mem & 0xF8;
    int cob_mem = 7;
    if (bit_de(m1, 6) != 0 && fb >= FB_RGBA16) cob_mem = (cor >> 5) & 7;
    mem.w = cob_mem << 5;
    int dz = P(P_DZ) & 0xFFFF, dzc = (P(P_DZ) >> 16) & 15, modo_z = (m1 >> 10) & 3;
    bool forca = bit_de(m1, 14) != 0, passa = true, mistura, vazou = n + cob_mem >= 8;
    int d0 = 0, d1 = 0;
    if (bit_de(m1, 4) != 0) {
        int zc = prof >> 4, dzm = prof & 15, zm = z_abrir(zc), prec = (zc >> 11) & 15, dzv = 1 << dzm;
        bool plano = false;
        d0 = clamp(dzc - dzm, 0, 4);
        d1 = clamp(dzm - dzc, 0, 4);
        if (prec < 3) {
            if (dzv != 0x8000) {
                dzv = max(dzv << 1, 16 >> prec);
            } else {
                plano = true;
                dzv = 0xFFFF;
            }
        }
        int dzj = dz | dzv;
        dzj = dzj != 0 ? 1 << findMSB(dzj) : 0;
        bool atras = plano || z + (dzj << 3) >= zm, frente = z < zm, perto = plano || z - (dzj << 3) <= zm, fundo = zm == 0x3FFFF;
        mistura = forca || (!vazou && aa && atras);
        if (modo_z == 1 && frente && atras && vazou) {
            int k = max(findMSB(dzj & 0xFFFF), 0);
            n = min(((((zm >> k) - (z >> k)) & 15) * n) >> 3, 8);
        } else if (modo_z < 2) {
            passa = fundo || (vazou ? frente : perto);
        } else if (modo_z == 2) {
            passa = frente || fundo;
        } else {
            passa = atras && perto && !fundo;
        }
    } else {
        d1 = min(15 - dzc, 4);
        mistura = forca || (!vazou && aa);
    }
    if (!passa || (aa && n == 0)) return 0;

    ivec4 r = c;
    if (dois) {
        ivec4 q = misturar(0, c, mem, alfa_som, mistura, vazou, d0, d1, false);
        c = ivec4(q.x, q.y, q.z, c.w);
        r = misturar(1, c, mem, alfa_som, mistura, vazou, d0, d1, true);
    } else {
        r = misturar(0, c, mem, alfa_som, mistura, vazou, d0, d1, true);
    }
    if (modo_cor != 3) r = ivec4(pontilhar(r.x, pc & 7), pontilhar(r.y, (pc >> 3) & 7), pontilhar(r.z, (pc >> 6) & 7), 0);
    int modo_cob = (m1 >> 8) & 3, nova = 7;
    if (modo_cob == 0) nova = mistura ? min(7, cob_mem + n) : (n - 1) & 7;
    else if (modo_cob == 1) nova = (n + cob_mem) & 7;
    else if (modo_cob == 3) nova = cob_mem;
    r = r & 255;
    if (fb == FB_RGBA16) r = r & 0xF8;
    else if (fb == FB_I8) r = igual4((indice & 1) != 0 ? r.y : r.x);
    else if (fb == FB_IA16) r = igual4(r.x);
    else if (fb == FB_I4) r = ivec4(0, 0, 0, 0);
    r.w = nova << 5;
    cor = de_cor(r);
    if (bit_de(m1, 5) != 0) {
        prof = (z_fechar(z) << 4) | dzc;
        return 3;
    }
    return 1;
}
