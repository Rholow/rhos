// Tocador de MPEG-1 e MPEG-2 em cima da IPU, nosso, para os testes (D-118). O mesmo código roda no PC (teste_ipu.cpp) e
// no EE (ps2-video.c), do jeito que os jogos fazem: cabeçalhos por FDEC, tipos e vetores por VDEC, blocos por BDEC,
// compensação de movimento no processador. Só 4:2:0 e quadros inteiros, que é o que os .pss usam.
// Quem inclui define: u8, u32, s16, TL e TA (tamanho máximo), ipu_cmd(v), ipu_resp() (espera e devolve IPU_CMD),
// ipu_ctrl(v), ipu_bp() (IPU_BP), ipu_fim() (IPU_CTRL), ipu_pegar(destino, bytes) antes do comando e ipu_chegou() depois.
typedef struct { u8 y[TA * TL], c[2][TA * TL / 4]; } Quadro;
static Quadro tq[3];
static struct {
    int l, a, mpeg2, tipo, pct, fcod[2][2], reto, q, iv, as, prec, inteiro;
    int pmv[2][2][2], antes, depois, agora, ordem;
} t;
static u32 t_topo;
static void t_pular(int n) { ipu_cmd(4u << 28 | (u32)n), t_topo = ipu_resp(); }
static u32 t_bits(int n) {
    const u32 v = t_topo >> (32 - n);
    t_pular(n);
    return v;
}
static void t_ver(void) { t_pular(0); }
static int t_codigo(void) {   // alinha e vai até o próximo código de início; devolve o byte dele
    t_pular((8 - (int)(ipu_bp() & 7)) & 7);
    while (t_topo >> 8 != 1) t_pular(8);
    const int c = (int)(t_topo & 255);
    t_pular(32);
    return c;
}
static int t_vdec(int tabela) { ipu_cmd(3u << 28 | (u32)tabela << 26); return (int)ipu_resp(); }
static void t_matriz(int k) { ipu_cmd(5u << 28 | (u32)k << 27), ipu_resp(), t_ver(); }

static void t_vetor(int s, int campo, int v_campo) {   // um vetor: horizontal e vertical
    for (int e = 0; e < 2; e++) {
        const int f = t.fcod[s][e] - 1, cod = (short)(t_vdec(2) & 0xFFFF);
        int d = cod;
        t_ver();
        if (f && cod) {
            const int r = (int)t_bits(f), m = ((cod < 0 ? -cod : cod) - 1) * (1 << f) + r + 1;
            d = cod < 0 ? -m : m;
        }
        const int desce = e && v_campo;
        int p = (t.pmv[campo][s][e] >> desce) + d;
        const int lim = 16 << f;
        if (p < -lim) p += 2 * lim;
        if (p >= lim) p -= 2 * lim;
        t.pmv[campo][s][e] = p * (1 << desce);
    }
}
// Copia (ou tira a média com o que já está) um pedaço de l×a, com meio ponto; passo dos dois lados por causa dos campos.
static void t_copiar(u8* d, int pd, const u8* o, int po, int x, int y, int l, int a, int media) {
    o += (y >> 1) * po + (x >> 1);
    for (int j = 0; j < a; j++, d += pd, o += po) for (int i = 0; i < l; i++) {
        int v;
        if (x & 1) v = y & 1 ? (o[i] + o[i + 1] + o[i + po] + o[i + po + 1] + 2) >> 2 : (o[i] + o[i + 1] + 1) >> 1;
        else v = y & 1 ? (o[i] + o[i + po] + 1) >> 1 : o[i];
        d[i] = (u8)(media ? (d[i] + v + 1) >> 1 : v);
    }
}
static void t_mover(int s, int mx, int my, int campo, const int* sel, int media) {
    const Quadro* r = &tq[s ? t.depois : t.antes];
    Quadro* d = &tq[t.agora];
    const int m = t.inteiro >> s & 1;
    for (int k = 0; k <= campo; k++) {
        const int vx = t.pmv[k][s][0] * (1 << m), vy = (t.pmv[k][s][1] >> campo) * (1 << m), pa = 1 << campo, so = campo ? sel[k] : 0;
        t_copiar(d->y + (my * 16 + k) * t.l + mx * 16, t.l * pa, r->y + so * t.l, t.l * pa, mx * 32 + vx, (my * 32 >> campo) + vy, 16, 16 >> campo, media);
        for (int c = 0; c < 2; c++)
            t_copiar(d->c[c] + (my * 8 + k) * (t.l / 2) + mx * 8, t.l / 2 * pa, r->c[c] + so * (t.l / 2), t.l / 2 * pa, mx * 16 + vx / 2, (my * 16 >> campo) + vy / 2, 8, 8 >> campo, media);
    }
}
static u8 t_corta(int v) { return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }
static s16 t_mb[384] __attribute__((aligned(64)));
static int t_erros;
static void t_iniciar(void) { t.ordem = 0, t.antes = 0, t.depois = 1, t_erros = 0; }
static void t_zerar_pmv(void) { for (int k = 0; k < 8; k++) t.pmv[k >> 2][k >> 1 & 1][k & 1] = 0; }

static u32* t_rgb;   // com destino, os quadros I do MPEG-2 saem por IDEC: fatias inteiras, já em RGB32, macrobloco por macrobloco
static void t_fatia(int linha) {
    int q = (int)t_bits(5), mx = -1, primeiro = 1, dcr = 1, sentido = 0, movia_campo = 0, sel[2][2] = {{0, 0}, {0, 0}};
    while (t_bits(1)) t_bits(8);
    t_zerar_pmv();
    if (t_rgb && t.pct == 1 && t.mpeg2) {
        t_vdec(0);
        ipu_pegar(t_rgb + linha * t.l * 16, (u32)t.l * 64);
        ipu_cmd(1u << 28 | (u32)!t.reto << 24 | (u32)q << 16);
        ipu_chegou();
        if (ipu_fim() >> 14 & 1) t_erros++;
        t_ver();
        return;
    }
    do {
        int inc = 0, v;
        while (((v = t_vdec(0)) & 0xFFFF) == 0x23) inc += 33;
        if (!v) { t_erros++; return; }
        inc += v & 0xFFFF;
        for (int k = 1; k < inc && !primeiro; k++) {   // pulados
            if (++mx == t.l / 16) mx = 0, linha++;
            dcr = 1;
            if (t.pct == 2) t_zerar_pmv(), sentido = 1, movia_campo = 0;
            else if (movia_campo) for (int s = 0; s < 2; s++) t.pmv[1][s][0] = t.pmv[0][s][0], t.pmv[1][s][1] = t.pmv[0][s][1];
            if (sentido & 1) t_mover(0, mx, linha, 0, 0, 0);
            if (sentido & 2) t_mover(1, mx, linha, 0, 0, sentido & 1);
        }
        for (mx += primeiro ? inc : 1; mx >= t.l / 16; mx -= t.l / 16) linha++;   // no MPEG-1 a fatia atravessa linhas
        if (mx < 0 || linha >= t.a / 16) { t_erros++; return; }
        primeiro = 0;
        if (inc > 1) dcr = 1;
        const int tipo = t_vdec(1) & 0xFFFF;
        int campo = 0, dt = 0;
        if (!tipo) { t_erros++; return; }
        t_ver();
        if (!t.reto && (tipo & 12)) campo = t_bits(2) == 1;
        if (!t.reto && (tipo & 3)) dt = (int)t_bits(1);
        if (tipo & 16) q = (int)t_bits(5);
        if (tipo & 1) t_zerar_pmv(), sentido = 0;
        else {
            sentido = 0;
            for (int s = 0; s < 2; s++) if (tipo & (s ? 4 : 8)) {
                sentido |= 1 << s;
                for (int k = 0; k <= campo; k++) {
                    if (campo) sel[s][k] = (int)t_bits(1);
                    t_vetor(s, k, campo);
                }
                if (!campo) t.pmv[1][s][0] = t.pmv[0][s][0], t.pmv[1][s][1] = t.pmv[0][s][1];
            }
            if (t.pct == 2 && !sentido) t_zerar_pmv(), sentido = 1;
            if (sentido & 1) t_mover(0, mx, linha, campo, sel[0], 0);
            if (sentido & 2) t_mover(1, mx, linha, campo, sel[1], sentido & 1);
        }
        movia_campo = campo;
        if (tipo & 3) {
            const int intra = tipo & 1;
            ipu_pegar(t_mb, 768);
            ipu_cmd(2u << 28 | (u32)intra << 27 | (u32)(dcr && intra) << 26 | (u32)dt << 25 | (u32)q << 16);
            ipu_chegou();
            if (ipu_fim() >> 14 & 1) t_erros++;
            Quadro* d = &tq[t.agora];
            u8* y = d->y + linha * 16 * t.l + mx * 16;
            for (int k = 0; k < 256; k++) { u8* p = y + (k >> 4) * t.l + (k & 15); *p = intra ? (u8)t_mb[k] : t_corta(*p + t_mb[k]); }
            for (int c = 0; c < 2; c++) {
                u8* b = d->c[c] + linha * 8 * (t.l / 2) + mx * 8;
                for (int k = 0; k < 64; k++) { u8* p = b + (k >> 3) * (t.l / 2) + (k & 7); const int x = t_mb[256 + 64 * c + k]; *p = intra ? (u8)x : t_corta(*p + x); }
            }
        }
        dcr = !(tipo & 1);
        t_ver();
    } while (t_topo >> 9);   // 23 zeros: acabou a fatia
}
// Lê cabeçalhos e decodifica o próximo quadro. Devolve o índice do quadro a MOSTRAR (tq), -1 se ainda não há, -2 no fim.
static int t_ctrl(void) { return (int)((u32)t.pct << 24 | (u32)!t.mpeg2 << 23 | (u32)t.q << 22 | (u32)t.iv << 21 | (u32)t.as << 20 | (u32)t.prec << 16); }
static int t_quadro(int* cod) {   // cod: o último código de início lido (-1 = nenhum)
    int c = *cod >= 0 ? *cod : t_codigo(), pintou = 0, mostra = -1;
    for (;; c = t_codigo()) {
        if (pintou && !(c >= 1 && c <= 0xAF)) { *cod = c; return mostra; }
        if (c == 0xB7) { *cod = c; return -2; }
        if (c == 0xB3) {
            t.l = (int)(t_bits(12) + 15) & ~15, t.a = (int)(t_bits(12) + 15) & ~15;
            t_bits(8), t_bits(18), t_bits(12);
            t.mpeg2 = 0, t.reto = 1, t.q = t.iv = t.as = t.prec = 0;
            for (int k = 0; k < 2; k++) if (t_bits(1)) t_matriz(k);
        } else if (c == 0xB5) {
            const int e = (int)t_bits(4);
            if (e == 1) t.mpeg2 = 1;
            else if (e == 8) {
                for (int k = 0; k < 4; k++) t.fcod[k >> 1][k & 1] = (int)t_bits(4);
                t.prec = (int)t_bits(2), t_bits(2), t_bits(1);
                t.reto = (int)t_bits(1), t_bits(1), t.q = (int)t_bits(1), t.iv = (int)t_bits(1), t.as = (int)t_bits(1), t.inteiro = 0;
                ipu_ctrl((u32)t_ctrl());
            }
        } else if (c == 0) {
            t_bits(10), t.pct = (int)t_bits(3), t_bits(16);
            t.inteiro = 0;
            for (int s = 0; s < t.pct - 1 && s < 2; s++) { t.inteiro |= (int)t_bits(1) << s; t.fcod[s][0] = t.fcod[s][1] = (int)t_bits(3); }
            ipu_ctrl((u32)t_ctrl());
        } else if (c >= 1 && c <= 0xAF) {
            if (!pintou) {
                pintou = 1;
                if (t.pct == 3) t.agora = 2, mostra = 2;
                else {
                    mostra = t.ordem ? t.depois : -1;
                    const int x = t.antes;
                    t.antes = t.depois, t.depois = x, t.agora = x, t.ordem = 1;
                }
            }
            // No quadro P, a referência de "para a frente" é o anterior; no B também. Nos dois, tq[t.antes].
            t_fatia(c - 1);
        }
    }
}
