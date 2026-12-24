// RH-Emu — a conta de um ponto do 3D do Nintendo DS (D-126). Este texto entra igual no C++ (raster.cpp) e no sombreador
// (raster.comp): só usa o que os dois entendem. Escrito aqui, pela documentação pública (GBATEK).
//
// Quem inclui define: S(k) palavra k do trecho; P(k) palavra k do polígono; G(k) palavra k do quadro; ler_tex(i) byte i da
// memória de textura; ler_pal(i) cor i das paletas; SAI(tipo), ENTRA_SAI(tipo); div_ds(a, b) = a / b em inteiros sem sinal (a placa
// do Switch não sabe dividir inteiros).

// Palavras do trecho (um polígono numa linha)
#define S_X 0       // primeiro pixel | (último + 1) << 9 | polígono << 18
#define S_BORDA 1   // largura da borda esquerda e direita (9 bits cada), bit 18 = linha de borda
#define S_W 2       // W da esquerda e da direita (16 bits cada)
#define S_Z0 3
#define S_Z1 4
#define S_C0 5      // três cores de 9 bits
#define S_C1 6
#define S_T0 7      // s, t de 16 bits
#define S_T1 8
#define S_CONTA 9   // de onde até onde vão os valores (9 bits cada)
#define S_COBRE_E 10   // cobertura da borda: 10 bits no primeiro pixel e 10 bits a mais por pixel
#define S_COBRE_D 11
#define S_TAM 12
// Palavras do polígono
#define P_ATRIB 0
#define P_TEX 1
#define P_PAL 2     // base da paleta, em cores
#define P_SOMBRA 3  // tipo | de frente << 2 | grupo << 3
#define P_TAM 4
// Palavras do quadro
#define G_CONTROLE 0
#define G_FUNDO 1
#define G_PROF 2
#define G_NEVOA 3
#define G_DESL 4
#define G_ALFA 5
#define G_POR_W 6
#define G_BORDA 8     // 4 palavras, duas cores em cada
#define G_DENS 12     // 8 palavras
#define G_TOON 20     // 16 palavras
#define G_TAM 36
// Situação de um pixel: identidade do opaco (6 bits), do translúcido (6 bits, em 8), e as marcas
#define A_TRANSL 0x4000
#define A_NEVOA 0x8000
#define A_BORDA 0x10000
#define A_COBRE 17    // 5 bits
#define A_COSTAS 0x400000

int seis(int c) { return c * 2 + (c != 0 ? 1 : 0); }
int cor_de15(int v) { return seis(v & 31) | seis((v >> 5) & 31) << 8 | seis((v >> 10) & 31) << 16; }
int meia(int w, int k) { return (w >> (16 * (k & 1))) & 0xFFFF; }

int dobra_tex(int v, int tam, int repete, int vira) {
    if (repete == 0) return clamp(v, 0, tam - 1);
    if (vira != 0 && (v & tam) != 0) return (tam - 1) - (v & (tam - 1));
    return v & (tam - 1);
}
int media_tex(int a, int b, int pa, int pb, int d) {
    int r = 0;
    for (int k = 0; k < 15; k += 5) r |= ((((a >> k) & 31) * pa + ((b >> k) & 31) * pb) >> d) << k;
    return r;
}
// A cor da textura em 15 bits e o alfa (0 a 31) nos bits 16 a 20.
int texel_ds(int s, int t) {
    int p = P(P_TEX), fmt = (p >> 26) & 7, ls = 8 << ((p >> 20) & 7), lt = 8 << ((p >> 23) & 7), base = (p & 0xFFFF) << 3, pal = P(P_PAL);
    int x = dobra_tex(s >> 4, ls, (p >> 16) & 1, (p >> 18) & 1), y = dobra_tex(t >> 4, lt, (p >> 17) & 1, (p >> 19) & 1);
    int n = y * ls + x, zero = (p >> 29) & 1, v;
    if (fmt == 7) {
        v = ler_tex(base + n * 2) | ler_tex(base + n * 2 + 1) << 8;
        return (v & 0x7FFF) | ((v & 0x8000) != 0 ? 31 << 16 : 0);
    }
    if (fmt == 5) {
        int b = base + ((y >> 2) * (ls >> 2) + (x >> 2)) * 4, i = 0x20000 + ((b & 0x1FFFF) >> 1) + ((b & 0x40000) != 0 ? 0x10000 : 0);
        int c = ler_tex(i) | ler_tex(i + 1) << 8, m = c >> 14, q = pal + (c & 0x3FFF) * 2;
        v = (ler_tex(b + (y & 3)) >> (2 * (x & 3))) & 3;
        if (v < 2) return ler_pal(q + v) | 31 << 16;
        if (m == 0) return v == 3 ? 0 : ler_pal(q + 2) | 31 << 16;
        if (m == 2) return ler_pal(q + v) | 31 << 16;
        if (m == 1) return v == 3 ? 0 : media_tex(ler_pal(q), ler_pal(q + 1), 1, 1, 1) | 31 << 16;
        return (v == 2 ? media_tex(ler_pal(q), ler_pal(q + 1), 5, 3, 3) : media_tex(ler_pal(q), ler_pal(q + 1), 3, 5, 3)) | 31 << 16;
    }
    if (fmt == 1) {
        v = ler_tex(base + n);
        return ler_pal(pal + (v & 31)) | ((v >> 5) * 4 + (v >> 6)) << 16;
    }
    if (fmt == 6) {
        v = ler_tex(base + n);
        return ler_pal(pal + (v & 7)) | (v >> 3) << 16;
    }
    if (fmt == 2) v = (ler_tex(base + (n >> 2)) >> (2 * (n & 3))) & 3;
    else if (fmt == 3) v = (ler_tex(base + (n >> 1)) >> (4 * (n & 1))) & 15;
    else v = ler_tex(base + n);
    if (v == 0 && zero != 0) return 0;
    return ler_pal(pal + v) | 31 << 16;
}

// Cor do polígono no ponto: a do vértice com a da textura. Alfa em 24.
int cor_poligono(int cv, int s, int t) {
    int atrib = P(P_ATRIB), ctl = G(G_CONTROLE), modo = (atrib >> 4) & 3, av = (atrib >> 16) & 31, base = cv, soma = 0;
    if (av == 0) av = 31;
    if (modo == 2) {
        int i = (cv >> 1) & 31;
        base = cor_de15(meia(G(G_TOON + (i >> 1)), i));
        if ((ctl & 2) != 0) {   // realce: o tom de cinza do vermelho, e a cor da tabela somada no fim
            soma = base;
            base = (cv & 63) * 0x10101;
        }
    }
    int r = 0, a = av;
    if ((ctl & 1) != 0 && ((P(P_TEX) >> 26) & 7) != 0) {
        int x = texel_ds(s, t), ct = cor_de15(x & 0x7FFF), at = (x >> 16) & 31;
        for (int k = 0; k < 24; k += 8) {
            int c = (ct >> k) & 63, b = (base >> k) & 63;
            if ((modo & 1) != 0) r |= (at == 0 ? b : at == 31 ? c : (c * at + b * (31 - at)) >> 5) << k;
            else r |= (((c + 1) * (b + 1) - 1) >> 6) << k;
        }
        if ((modo & 1) == 0) a = ((at + 1) * (av + 1) - 1) >> 5;
    } else {
        r = base;
    }
    if (soma != 0) {
        int m = 0;
        for (int k = 0; k < 24; k += 8) m |= min(((r >> k) & 63) + ((soma >> k) & 63), 63) << k;
        r = m;
    }
    if (((atrib >> 16) & 31) == 0) a = 31;   // só as bordas, sempre opacas
    return r | a << 24;
}

// De `a` até `b`: em linha reta (i de n) ou pela perspectiva (f de 256), sempre arredondando para baixo.
int entre_ds(int a, int b, int i, int n, int f) {
    if (f >= 0) return a + (((b - a) * f) >> 8);
    return a <= b ? a + int(div_ds(uint((b - a) * i), uint(n))) : b + int(div_ds(uint((a - b) * (n - i)), uint(n)));
}

bool passa_prof(int z, int prof, int atr) {
    if ((P(P_ATRIB) & 0x4000) != 0) return abs(z - prof) <= (G(G_POR_W) != 0 ? 0xFF : 0x200);
    // De frente sobre um opaco de costas, a mesma profundidade também passa.
    return z < prof || (z == prof && (P(P_SOMBRA) & 4) != 0 && (atr & (A_COSTAS | A_TRANSL)) == A_COSTAS);
}
int mistura_ds(int a, int b, int p, int d) {   // (a × p + b × (2^d - p)) / 2^d, nas três cores
    int r = 0;
    for (int k = 0; k < 24; k += 8) r |= (((a >> k) & 63) * p + ((b >> k) & 63) * ((1 << d) - p)) >> d << k;
    return r;
}

// Um ponto translúcido sobre uma das duas camadas.
void transluc(int c, int z, ENTRA_SAI(int) cor, ENTRA_SAI(int) prof, ENTRA_SAI(int) atr) {
    int atrib = P(P_ATRIB), id = (atrib >> 24) & 63, a = c >> 24, velho = cor >> 24;
    if ((atr & A_TRANSL) != 0 ? ((atr >> 8) & 63) == id : (P(P_SOMBRA) & 3) == 2 && (atr & 63) == id) return;
    // Sem a mistura ligada a cor é a nova, mas o alfa continua sendo o maior dos dois.
    if (velho != 0) cor = ((G(G_CONTROLE) & 8) != 0 ? mistura_ds(c, cor, a + 1, 5) : c & 0xFFFFFF) | max(a, velho) << 24;
    else cor = c;
    if ((atrib & 0x800) != 0) prof = z;
    atr = (atr & ~(0x3F00 | ((atrib & 0x8000) != 0 ? 0 : A_NEVOA))) | id << 8 | A_TRANSL;
}

// Passa um trecho por um pixel. A segunda camada é o que estava embaixo de uma borda suavizada.
void ponto_ds(int x, ENTRA_SAI(int) cor, ENTRA_SAI(int) prof, ENTRA_SAI(int) atr, ENTRA_SAI(int) cor2, ENTRA_SAI(int) prof2, ENTRA_SAI(int) atr2, ENTRA_SAI(int) est) {
    int xs = S(S_X), xa = xs & 511, xb = (xs >> 9) & 511, borda = S(S_BORDA), atrib = P(P_ATRIB), ctl = G(G_CONTROLE), sombra = P(P_SOMBRA);
    int ie = x - xa, id = xb - 1 - x, ne = borda & 511, nd = (borda >> 9) & 511;
    bool na_borda = ie < ne || id < nd || (borda & (1 << 18)) != 0;
    if (((atrib >> 16) & 31) == 0 && !na_borda) return;
    // Valores no ponto
    int ci = S(S_CONTA), i = x - (ci & 511), n = max(((ci >> 9) & 511) - (ci & 511), 1), w = S(S_W);
    i = clamp(i, 0, n);
    int z0 = S(S_Z0), dz = S(S_Z1) - z0, z, wl = w & 0xFFFF, wr = (w >> 16) & 0xFFFF, f = -1;
    bool reto = wl == wr && (wl & 127) == 0;
    if (!reto) f = int(div_ds(uint(i * wl) << 8u, uint(max(i * wl + (n - i) * wr, 1))));
    if (G(G_POR_W) != 0) {
        int fw = reto ? int(div_ds(uint(i << 8), uint(n))) : f;
        z = z0 + (dz >> 8) * fw + (((dz & 255) * fw) >> 8);
    } else {
        int m = abs(dz), q = int(div_ds(uint(m), uint(n)));
        m = q * i + int(div_ds(uint((m - q * n) * i), uint(n)));
        z = dz < 0 ? z0 - m : z0 + m;
    }
    bool topo_suave = (atr & A_BORDA) != 0 && ((atr >> A_COBRE) & 31) < 31 && (ctl & 0x10) != 0;
    bool passa = passa_prof(z, prof, atr), passa2 = topo_suave && passa_prof(z, prof2, atr2);
    if ((sombra & 3) == 1) {   // máscara: marca onde o volume fica atrás do que já está na tela
        if ((est >> 2) != (sombra >> 3)) est = (sombra >> 3) << 2;
        if (!passa) est |= 1;
        if (topo_suave && !passa2) est |= 2;
        return;
    }
    if ((sombra & 3) == 2) {
        if ((est >> 2) != (sombra >> 3)) return;
        passa = passa && (est & 1) != 0;
        passa2 = passa2 && (est & 2) != 0;
    }
    if (!passa && !passa2) return;
    int c0 = S(S_C0), c1 = S(S_C1), t0 = S(S_T0), t1 = S(S_T1), cv = 0, s, t;
    int s0 = (t0 << 16) >> 16, s1 = (t1 << 16) >> 16, v0 = t0 >> 16, v1 = t1 >> 16;
    for (int k = 0; k < 3; k++) {
        int a = (c0 >> (9 * k)) & 511, b = (c1 >> (9 * k)) & 511;
        cv |= (entre_ds(a, b, i, n, f) >> 3) << (8 * k);
    }
    s = entre_ds(s0, s1, i, n, f);
    t = entre_ds(v0, v1, i, n, f);
    int c = cor_poligono(cv, s, t), a = c >> 24;
    if (a <= ((ctl & 4) != 0 ? G(G_ALFA) : 0)) return;
    if (a < 31) {
        if (passa) transluc(c, z, cor, prof, atr);
        if (topo_suave && (passa || passa2)) transluc(c, z, cor2, prof2, atr2);
        return;
    }
    int cobre = 31;
    if ((ctl & 0x10) != 0 && na_borda) {
        int ce = S(S_COBRE_E), cd = S(S_COBRE_D);
        if (ie < ne) cobre = min(((ce & 1023) + ((ce >> 10) & 1023) * ie) >> 5, 31);
        else if (id < nd) {   // um pixel que é das duas bordas fica com a da esquerda
            int k = ((cd & 1023) + ((cd >> 10) & 1023) * (nd - 1 - id)) >> 5;
            cobre = (cd >> 10) != 0 ? max(31 - k, 0) : k;
        }
    }
    int novo = ((atrib >> 24) & 63) | ((atrib & 0x8000) != 0 ? A_NEVOA : 0) | (na_borda ? A_BORDA : 0) | cobre << A_COBRE | ((sombra & 4) != 0 ? 0 : A_COSTAS);
    if (passa) {
        if (cobre < 31) {
            cor2 = cor;
            prof2 = prof;
            atr2 = atr;
        }
        cor = c;
        prof = z;
        atr = novo;
    } else {
        cor2 = c;
        prof2 = z;
        atr2 = novo;
    }
}

// O fundo de um pixel: uma cor só, ou as imagens dos bancos de textura 2 e 3.
void fundo_ds(int x, int y, SAI(int) cor, SAI(int) prof, SAI(int) atr) {
    int f = G(G_FUNDO), p = G(G_PROF);
    atr = (f >> 24) & 63;
    if ((G(G_CONTROLE) & 0x4000) != 0) {
        int o = ((((y + (p >> 24)) & 255) << 8) | ((x + (p >> 16)) & 255)) * 2;
        int c = ler_tex(0x40000 + o) | ler_tex(0x40001 + o) << 8, z = ler_tex(0x60000 + o) | ler_tex(0x60001 + o) << 8;
        cor = cor_de15(c & 0x7FFF) | ((c & 0x8000) != 0 ? 31 << 24 : 0);
        prof = (z & 0x7FFF) * 512 + ((z & 0x7FFF) == 0x7FFF ? 511 : 0);
        atr |= (z & 0x8000) != 0 ? A_NEVOA : 0;
    } else {
        cor = cor_de15(f & 0x7FFF) | ((f >> 16) & 31) << 24;
        prof = (p & 0x7FFF) * 512 + ((p & 0x7FFF) == 0x7FFF ? 511 : 0);
        atr |= (f & 0x8000) != 0 ? A_NEVOA : 0;
    }
}

int densidade(int k) { k = clamp(k, 0, 31); return (G(G_DENS + (k >> 2)) >> (8 * (k & 3))) & 127; }
// Névoa e suavização das bordas, depois que tudo foi desenhado. `cobre` < 0 = a do próprio pixel.
int nevoa_ds(int cor, int prof) {
    int d = prof - (G(G_DESL) << 9), den = densidade(0);
    if (d > 0) {   // 32 bits: com um deslocamento grande a conta dá a volta, como no console
        uint z = (uint(d) >> 2u) << uint((G(G_CONTROLE) >> 8) & 15);
        int k = int(z >> 17u), r = int(z & 0x1FFFFu);
        den = k >= 32 ? densidade(31) : (densidade(k - 1) * (0x20000 - r) + densidade(k) * r) >> 17;
    }
    if (den == 127) den = 128;
    int f = G(G_NEVOA), a = cor >> 24;
    a = (((f >> 16) & 31) * den + a * (128 - den)) >> 7;
    int c = cor & 0xFFFFFF;
    if ((G(G_CONTROLE) & 0x40) == 0) c = mistura_ds(cor_de15(f & 0x7FFF), c, den, 7);
    return c | a << 24;
}
int fim_ds(int cor, int prof, int atr, int cor2, int prof2, int atr2) {
    int ctl = G(G_CONTROLE);
    if ((ctl & 0x80) != 0) {
        if ((atr & A_NEVOA) != 0) cor = nevoa_ds(cor, prof);
        if ((atr2 & A_NEVOA) != 0) cor2 = nevoa_ds(cor2, prof2);
    }
    int cobre = (atr >> A_COBRE) & 31;
    if ((ctl & 0x10) != 0 && (atr & A_BORDA) != 0 && cobre < 31) {
        int a = cor >> 24, b = cor2 >> 24, m = (a * (cobre + 1) + b * (31 - cobre)) >> 5;
        cor = (b != 0 ? mistura_ds(cor, cor2, cobre + 1, 5) : cor & 0xFFFFFF) | m << 24;
    }
    return cor;
}
