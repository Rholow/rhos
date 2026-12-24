// IMDCT, tabelas de Huffman, contas com vetores e a porta de entrada (at_*) para os decodificadores ATRAC do FFmpeg.
#include "cola.h"
#include "atrac_porta.h"

int ff_init_vlc_from_lengths(VLC *vlc, int nb_bits, int nb_codes, const int8_t *lens, int lens_wrap,
                             const void *symbols, int symbols_wrap, int symbols_size, int offset, int flags, void *logctx)
{
    const uint8_t *s = symbols;
    uint32_t codigo = 0;   // alinhado no bit 31
    (void)flags; (void)logctx; (void)symbols_size;
    vlc->bits = nb_bits;
    vlc->table_size = 1 << nb_bits;
    memset(vlc->table, 0, sizeof(*vlc->table) << nb_bits);
    for (int i = 0; i < nb_codes; i++, lens += lens_wrap, s += symbols_wrap) {
        int n = *lens;
        if (n <= 0 || n > nb_bits) continue;
        uint32_t p = codigo >> (32 - nb_bits), q = 1U << (nb_bits - n);
        for (uint32_t k = 0; k < q && p + k < (1U << nb_bits); k++) {
            vlc->table[p + k][0] = (int16_t)(*s + offset);
            vlc->table[p + k][1] = (int16_t)n;
        }
        codigo += 1U << (32 - n);
    }
    return 0;
}

// DCT-IV de tamanho m por uma FFT complexa de m/2, sem escala. A IMDCT inteira sai dela por simetria.
static void dct4(FFTContext *s, float *y, const float *x)
{
    int m = s->m, h = m / 2;
    float t[512];
    for (int n = 0; n < h; n++) {
        float a = x[2 * n], b = x[m - 1 - 2 * n], c = s->rot[2 * n], d = s->rot[2 * n + 1];
        int p = 2 * s->ordem[n];
        t[p] = a * c + b * d;
        t[p + 1] = b * c - a * d;
    }
    for (int l = 1, passo = h / 2; l < h; l *= 2, passo /= 2)
        for (int b = 0; b < h; b += 2 * l)
            for (int k = 0; k < l; k++) {
                float *u = t + 2 * (b + k), *v = u + 2 * l, c = s->giro[2 * k * passo], d = s->giro[2 * k * passo + 1];
                float r = v[0] * c + v[1] * d, i = v[1] * c - v[0] * d;
                v[0] = u[0] - r; v[1] = u[1] - i;
                u[0] += r; u[1] += i;
            }
    for (int k = 0; k < h; k++) {
        float r = t[2 * k], i = t[2 * k + 1], c = s->rot[2 * k], d = s->rot[2 * k + 1];
        y[2 * k] = (r * c + i * d) * s->escala;
        y[m - 1 - 2 * k] = (r * d - i * c) * s->escala;
    }
}
static void imdct_half(FFTContext *s, float *o, const float *in)
{
    float d[512];
    dct4(s, d, in);
    for (int i = 0; i < s->m; i++) o[i] = d[s->m - 1 - i];
}
static void imdct_calc(FFTContext *s, float *o, const float *in)
{
    int m = s->m, h = m / 2;
    float d[512];
    dct4(s, d, in);
    for (int i = 0; i < h; i++) {
        o[i] = -d[i + h];
        o[h + i] = d[m - 1 - i];
        o[m + i] = d[h - 1 - i];
        o[m + h + i] = d[i];
    }
}
int ff_mdct_init(FFTContext *s, int nbits, int inversa, double escala)
{
    int m = 1 << (nbits - 1), h = m / 2, b = nbits - 2;
    (void)inversa;
    memset(s, 0, sizeof *s);
    s->m = m;
    s->escala = (float)escala;
    s->rot = av_mallocz(sizeof(float) * 2 * h);
    s->giro = av_mallocz(sizeof(float) * 2 * h);
    s->ordem = av_mallocz(sizeof(uint16_t) * h);
    if (!s->rot || !s->giro || !s->ordem) { ff_mdct_end(s); return AVERROR(ENOMEM); }
    for (int n = 0; n < h; n++) {
        double a = M_PI * (8 * n + 1) / (8.0 * m), g = 2 * M_PI * n / h;
        int r = 0;
        s->rot[2 * n] = (float)cos(a); s->rot[2 * n + 1] = (float)sin(a);
        s->giro[2 * n] = (float)cos(g); s->giro[2 * n + 1] = (float)sin(g);
        for (int k = 0; k < b; k++) r |= (n >> k & 1) << (b - 1 - k);
        s->ordem[n] = (uint16_t)r;
    }
    s->imdct_calc = imdct_calc;
    s->imdct_half = imdct_half;
    return 0;
}
void ff_mdct_end(FFTContext *s) { av_freep(&s->rot); av_freep(&s->giro); av_freep(&s->ordem); }

static void fmul(float *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] * b[i]; }
static void fmac(float *d, const float *a, float k, int n) { for (int i = 0; i < n; i++) d[i] += a[i] * k; }
static void fesc(float *d, const float *a, float k, int n) { for (int i = 0; i < n; i++) d[i] = a[i] * k; }
static void frev(float *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] * b[n - 1 - i]; }
AVFloatDSPContext *avpriv_float_dsp_alloc(int exato)
{
    AVFloatDSPContext *f = av_mallocz(sizeof *f);
    (void)exato;
    if (f) { f->vector_fmul = fmul; f->vector_fmac_scalar = fmac; f->vector_fmul_scalar = fesc; f->vector_fmul_reverse = frev; }
    return f;
}

float ff_sine_64[64], ff_sine_128[128];
void ff_init_ff_sine_windows(int i)
{
    float *t = i == 6 ? ff_sine_64 : ff_sine_128;
    for (int n = 1 << i, k = 0; k < n; k++) t[k] = sinf((float)((k + 0.5) * (M_PI / (2.0 * n))));
}

extern AVCodec ff_atrac3_decoder, ff_atrac3p_decoder;
struct Atrac { AVCodecContext c; const AVCodec *d; uint8_t extra[14]; float saida[2][2048]; uint8_t *quadro; };

Atrac *at_abrir(int plus, int canais, int bytes, int junto)
{
    if (canais < 1 || canais > 2 || bytes < 1 || bytes > 0x4000) return NULL;
    Atrac *a = av_mallocz(sizeof *a);
    if (!a) return NULL;
    a->d = plus ? &ff_atrac3p_decoder : &ff_atrac3_decoder;
    a->c.codec_id = a->d->id;
    a->c.channels = canais;
    a->c.block_align = bytes;
    a->extra[0] = 1; a->extra[3] = 0x10; a->extra[6] = a->extra[8] = junto != 0; a->extra[10] = 1;
    a->c.extradata = a->extra;
    a->c.extradata_size = plus ? 0 : 14;
    a->c.priv_data = av_mallocz((size_t)a->d->priv_data_size);
    a->quadro = av_mallocz((size_t)bytes + AV_INPUT_BUFFER_PADDING_SIZE);
    if (!a->c.priv_data || !a->quadro) { av_free(a->c.priv_data); av_free(a->quadro); av_free(a); return NULL; }
    if (a->d->init(&a->c) < 0) { at_fechar(a); return NULL; }
    return a;
}
int at_quadro(Atrac *a, const uint8_t *dados, float *planos[2])
{
    uint8_t *p[2] = {(uint8_t *)a->saida[0], (uint8_t *)a->saida[1]};
    AVFrame f = {0, p};
    AVPacket q = {a->quadro, a->c.block_align};
    int tem = 0;
    memcpy(a->quadro, dados, (size_t)a->c.block_align);
    planos[0] = a->saida[0];
    planos[1] = a->saida[a->c.channels - 1];
    int r = a->d->decode(&a->c, &f, &tem, &q);
    return r < 0 || !tem ? -1 : f.nb_samples;
}
void at_fechar(Atrac *a)
{
    if (!a) return;
    if (a->c.priv_data) a->d->close(&a->c);
    av_free(a->c.priv_data);
    av_free(a->quadro);
    av_free(a);
}
