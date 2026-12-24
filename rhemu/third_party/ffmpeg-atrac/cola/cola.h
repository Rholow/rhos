// A parte do libavcodec/libavutil que os arquivos ATRAC do FFmpeg usam, escrita por nós: assim eles entram sem mudar uma linha
// e sem trazer o resto do FFmpeg. Mesma licença deles (LGPL 2.1 ou mais nova). Ver ORIGEM.md.
#pragma once
#include <assert.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define av_cold
#define av_always_inline inline
#define av_unused __attribute__((unused))
#define DECLARE_ALIGNED(n, t, v) t __attribute__((aligned(n))) v
#define LOCAL_ALIGNED(a, t, v, s) DECLARE_ALIGNED(a, t, v) s
#define LOCAL_ALIGNED_32(t, v, s) LOCAL_ALIGNED(32, t, v, s)
#define FFMAX(a, b) ((a) > (b) ? (a) : (b))
#define FFMIN(a, b) ((a) > (b) ? (b) : (a))
#define FFABS(a) ((a) >= 0 ? (a) : (-(a)))
#define FFSWAP(t, a, b) do { t troca_ = b; b = a; a = troca_; } while (0)
#define FFALIGN(x, a) (((x) + (a) - 1) & ~((a) - 1))
#define FF_ARRAY_ELEMS(a) (sizeof(a) / sizeof((a)[0]))
#define av_assert0(c) ((void)0)
#define av_assert1(c) ((void)0)
#define AVERROR(e) (-(e))
#define AVERROR_INVALIDDATA (-0x41444e49)
#define AVERROR_PATCHWELCOME (-0x45574150)
#define AV_INPUT_BUFFER_PADDING_SIZE 64
#define NULL_IF_CONFIG_SMALL(s) s
enum { AV_LOG_ERROR, AV_LOG_WARNING, AV_LOG_DEBUG };
enum { AV_CODEC_FLAG_BITEXACT = 1, AV_CODEC_CAP_DR1 = 2, AV_CODEC_CAP_SUBFRAMES = 4, FF_CODEC_CAP_INIT_THREADSAFE = 1, FF_CODEC_CAP_INIT_CLEANUP = 2 };
enum AVMediaType { AVMEDIA_TYPE_AUDIO };
enum AVSampleFormat { AV_SAMPLE_FMT_NONE = -1, AV_SAMPLE_FMT_FLTP };
enum AVCodecID { AV_CODEC_ID_ATRAC3, AV_CODEC_ID_ATRAC3AL, AV_CODEC_ID_ATRAC3P, AV_CODEC_ID_ATRAC3PAL };
enum { AV_CH_FRONT_LEFT = 1, AV_CH_LAYOUT_MONO = 4, AV_CH_LAYOUT_STEREO = 3, AV_CH_LAYOUT_SURROUND = 7, AV_CH_LAYOUT_4POINT0 = 0x107,
       AV_CH_LAYOUT_5POINT1_BACK = 0x3F, AV_CH_LAYOUT_6POINT1_BACK = 0x13F, AV_CH_LAYOUT_7POINT1 = 0x63F };

typedef struct AVCodecContext {
    void *priv_data;
    enum AVCodecID codec_id;
    int flags, channels, block_align, extradata_size, sample_fmt, frame_number;
    uint64_t channel_layout;
    uint8_t *extradata;
} AVCodecContext;
typedef struct AVFrame { int nb_samples; uint8_t **extended_data; } AVFrame;   // os planos (float) vêm prontos de quem chama
typedef struct AVPacket { const uint8_t *data; int size; } AVPacket;
typedef struct AVCodec {
    const char *name, *long_name;
    enum AVMediaType type;
    enum AVCodecID id;
    int capabilities, caps_internal, priv_data_size;
    const enum AVSampleFormat *sample_fmts;
    int (*init)(AVCodecContext *);
    int (*close)(AVCodecContext *);
    int (*decode)(AVCodecContext *, void *, int *, AVPacket *);
} AVCodec;
// Os argumentos são avaliados: o atrac3.c lê o cabeçalho dentro deles.
static inline void av_log(void *c, int nivel, const char *f, ...) { (void)c; (void)nivel; (void)f; }
static inline void avpriv_request_sample(void *c, const char *f, ...) { (void)c; (void)f; }
static inline void avpriv_report_missing_feature(void *c, const char *f, ...) { (void)c; (void)f; }
static inline int ff_get_buffer(AVCodecContext *c, AVFrame *f, int m) { (void)c; (void)m; return f->extended_data ? 0 : AVERROR(EINVAL); }

// Memória zerada e alinhada em 64 (há estruturas que pedem 32); o endereço do bloco inteiro fica logo antes.
static inline void *av_mallocz(size_t n)
{
    char *b = (char *)calloc(1, n + 64 + sizeof(void *));
    if (!b) return NULL;
    char *p = (char *)(((uintptr_t)b + sizeof(void *) + 63) & ~(uintptr_t)63);
    memcpy(p - sizeof(void *), &b, sizeof(void *));
    return p;
}
static inline void *av_mallocz_array(size_t n, size_t t) { return av_mallocz(n * t); }
static inline void av_free(void *p)
{
    void *b;
    if (!p) return;
    memcpy(&b, (char *)p - sizeof(void *), sizeof(void *));
    free(b);
}
static inline void av_freep(void *p) { void **q = (void **)p; av_free(*q); *q = NULL; }

// Quem decodifica é sempre a thread do núcleo.
typedef int AVOnce;
#define AV_ONCE_INIT 0
static inline int ff_thread_once(AVOnce *o, void (*f)(void)) { if (!*o) { f(); *o = 1; } return 0; }

static inline uint32_t av_be2ne32(uint32_t v) { return __builtin_bswap32(v); }
static inline int av_log2(unsigned v) { return 31 - __builtin_clz(v | 1); }
static inline unsigned av_mod_uintp2(unsigned a, unsigned p) { return a & ((1U << p) - 1); }
static inline unsigned bytestream_get_le16(const uint8_t **b) { *b += 2; return (*b)[-2] | (*b)[-1] << 8; }
static inline unsigned bytestream_get_be16(const uint8_t **b) { *b += 2; return (*b)[-2] << 8 | (*b)[-1]; }
static inline unsigned bytestream_get_be32(const uint8_t **b) { *b += 4; return (unsigned)(*b)[-4] << 24 | (*b)[-3] << 16 | (*b)[-2] << 8 | (*b)[-1]; }

// Leitor de bits: do mais alto para o mais baixo; passar do fim lê zeros.
typedef struct GetBitContext { const uint8_t *buffer; int index, size_in_bits; } GetBitContext;
static inline int init_get_bits(GetBitContext *s, const uint8_t *b, int bits)
{
    if (bits < 0 || !b) { s->buffer = NULL; s->index = s->size_in_bits = 0; return AVERROR_INVALIDDATA; }
    s->buffer = b; s->size_in_bits = bits; s->index = 0; return 0;
}
static inline int init_get_bits8(GetBitContext *s, const uint8_t *b, int n) { return init_get_bits(s, b, n < 0 ? -1 : n * 8); }
static inline int get_bits_left(GetBitContext *s) { return s->size_in_bits - s->index; }
static inline int get_bits_count(const GetBitContext *s) { return s->index; }
static inline unsigned show_bits(GetBitContext *s, int n)   // 1 a 25
{
    int p = s->index >> 3, fim = (s->size_in_bits + 7) >> 3;
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v = v << 8 | (p + i < fim ? s->buffer[p + i] : 0);
    return v << (s->index & 7) >> (32 - n);
}
static inline void skip_bits(GetBitContext *s, int n) { s->index = s->index + n > s->size_in_bits + 8 ? s->size_in_bits + 8 : s->index + n; }
static inline unsigned get_bits(GetBitContext *s, int n) { unsigned v = show_bits(s, n); skip_bits(s, n); return v; }
static inline unsigned get_bits1(GetBitContext *s) { return get_bits(s, 1); }
static inline int get_bitsz(GetBitContext *s, int n) { return n ? (int)get_bits(s, n) : 0; }
static inline int get_sbits(GetBitContext *s, int n) { int v = (int)(get_bits(s, n) << (32 - n)); return v >> (32 - n); }

static inline int sign_extend(int v, unsigned n) { return (int)((unsigned)v << (32 - n)) >> (32 - n); }

#define VLC_TYPE int16_t
#define INIT_VLC_USE_NEW_STATIC 4
typedef struct VLC { int bits; VLC_TYPE (*table)[2]; int table_size, table_allocated; } VLC;
int ff_init_vlc_from_lengths(VLC *vlc, int nb_bits, int nb_codes, const int8_t *lens, int lens_wrap,
                             const void *symbols, int symbols_wrap, int symbols_size, int offset, int flags, void *logctx);
static inline int get_vlc2(GetBitContext *s, VLC_TYPE (*t)[2], int bits, int fundo)
{
    unsigned i = show_bits(s, bits);
    (void)fundo;
    skip_bits(s, t[i][1]);
    return t[i][0];
}

typedef struct FFTContext {
    int m;   // tamanho da DCT-IV (metade das amostras de saída)
    float escala, *rot, *giro;
    uint16_t *ordem;
    void (*imdct_calc)(struct FFTContext *, float *, const float *);
    void (*imdct_half)(struct FFTContext *, float *, const float *);
} FFTContext;
int ff_mdct_init(FFTContext *s, int nbits, int inversa, double escala);
void ff_mdct_end(FFTContext *s);

typedef struct AVFloatDSPContext {
    void (*vector_fmul)(float *, const float *, const float *, int);
    void (*vector_fmac_scalar)(float *, const float *, float, int);
    void (*vector_fmul_scalar)(float *, const float *, float, int);
    void (*vector_fmul_reverse)(float *, const float *, const float *, int);
} AVFloatDSPContext;
AVFloatDSPContext *avpriv_float_dsp_alloc(int exato);

extern float ff_sine_64[64], ff_sine_128[128];
void ff_init_ff_sine_windows(int i);
