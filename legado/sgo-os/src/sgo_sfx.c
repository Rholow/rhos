/* RhOS interface sounds - see sgo_sfx.h. Sound design (all original, made from sine/triangle partials and
 * shaped noise, soft attacks, short decays, gentle levels):
 *   nav      glassy 2-partial tick, 35 ms          confirm  rising fifth, bell-like, 190 ms
 *   back     falling fourth, softer, 150 ms        open     airy rise + bright triad, 420 ms
 *   error    two low muted bumps, 220 ms           boot     slow rising arpeggio pad with tail, 1.6 s
 *   sleep    falling pad, 600 ms                   wake     rising pad, 450 ms
 *   tick     volume step click, 25 ms              toggle   up/down two-note blips, 120 ms
 *   tab      soft whoosh tick, 70 ms */
#define _GNU_SOURCE
#include "sgo_sfx.h"
#include "sgo_audio.h"
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SR 48000
typedef struct { int16_t *pcm; int frames; } Snd;
static Snd snd[SFX_COUNT];
static float *acc;                 /* synthesis scratch (stereo float) */
static int acc_len;

static void begin(float secs) { acc_len = (int)(secs * SR); acc = calloc((size_t)acc_len * 2, sizeof(float)); }
static unsigned rng = 0x2545F491u;
static float noise(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return (float)(int)rng / 2147483648.0f; }

/* partial-rich tone: base sine + soft harmonics; attack a (s), exponential decay time-constant d (s), pan -1..1 */
static void tone(float t0, float dur, float f, float amp, float a, float d, float pan, float bright)
{
    int s0 = (int)(t0 * SR), n = (int)(dur * SR);
    float gl = amp * (pan <= 0 ? 1.0f : 1.0f - pan * 0.6f), gr = amp * (pan >= 0 ? 1.0f : 1.0f + pan * 0.6f);
    for (int i = 0; i < n && s0 + i < acc_len; ++i) {
        float t = (float)i / SR, e = (t < a ? t / a : expf(-(t - a) / d));
        float tail = n - i < SR / 100 ? (float)(n - i) / (SR / 100) : 1.0f;        /* 10 ms fade at the end: no click */
        float ph = 2.0f * (float)M_PI * f * t;
        float v = sinf(ph) + bright * 0.35f * sinf(2 * ph) + bright * 0.12f * sinf(3 * ph + 0.7f);
        v *= e * tail;
        acc[(s0 + i) * 2] += v * gl; acc[(s0 + i) * 2 + 1] += v * gr;
    }
}
/* band-limited noise sweep ("air"), one-pole low-pass whose cutoff moves from f0 to f1 */
static void air(float t0, float dur, float f0, float f1, float amp)
{
    int s0 = (int)(t0 * SR), n = (int)(dur * SR);
    float y = 0, y2 = 0;
    for (int i = 0; i < n && s0 + i < acc_len; ++i) {
        float t = (float)i / n, fc = f0 + (f1 - f0) * t, k = 1.0f - expf(-2.0f * (float)M_PI * fc / SR);
        float e = sinf((float)M_PI * t);                  /* swell */
        y += k * (noise() - y); y2 += k * (y - y2);
        float v = (y - y2 * 0.6f) * e * amp;
        acc[(s0 + i) * 2] += v * (0.8f + 0.2f * t); acc[(s0 + i) * 2 + 1] += v * (1.0f - 0.2f * t);
    }
}
/* small stereo room: two cross-fed feedback delays */
static void room(float mix, float fb)
{
    int dl = SR * 37 / 1000, dr = SR * 53 / 1000;
    for (int i = 0; i < acc_len; ++i) {
        if (i >= dr) acc[i * 2 + 1] += mix * acc[(i - dr) * 2] * fb;
        if (i >= dl) acc[i * 2] += mix * acc[(i - dl) * 2 + 1] * fb;
    }
}
static void finish(int id)
{
    Snd *s = &snd[id];
    float peak = 0;
    s->frames = acc_len;
    s->pcm = malloc((size_t)acc_len * 2 * sizeof(int16_t));
    for (int i = 0; i < acc_len * 2; ++i) if (fabsf(acc[i]) > peak) peak = fabsf(acc[i]);
    float g = peak > 0.98f ? 0.98f / peak : 1.0f;        /* never clip */
    for (int i = 0; s->pcm && i < acc_len * 2; ++i) {
        float v = acc[i] * g;
        s->pcm[i] = (int16_t)lrintf(v * 32767.0f);
    }
    free(acc); acc = 0;
}

static void build(void)
{
    /* levels are deliberately moderate: the loudest peak is about -9 dBFS before the user gain */
    begin(0.040f); tone(0, 0.040f, 2349, 0.10f, 0.0015f, 0.010f, 0, 0.2f); tone(0, 0.030f, 3520, 0.04f, 0.001f, 0.006f, 0, 0); finish(SFX_NAV);
    begin(0.200f); tone(0, 0.11f, 987.8f, 0.17f, 0.004f, 0.045f, -0.15f, 0.6f); tone(0.055f, 0.145f, 1480, 0.16f, 0.004f, 0.06f, 0.15f, 0.5f); room(0.25f, 0.5f); finish(SFX_CONFIRM);
    begin(0.160f); tone(0, 0.09f, 1174.7f, 0.12f, 0.004f, 0.035f, 0.1f, 0.4f); tone(0.05f, 0.11f, 880, 0.11f, 0.004f, 0.045f, -0.1f, 0.4f); finish(SFX_BACK);
    begin(0.440f); air(0, 0.22f, 400, 5200, 0.10f); tone(0.14f, 0.30f, 1046.5f, 0.10f, 0.006f, 0.11f, -0.3f, 0.5f); tone(0.16f, 0.28f, 1318.5f, 0.09f, 0.006f, 0.10f, 0.3f, 0.5f);
        tone(0.18f, 0.26f, 1568, 0.08f, 0.006f, 0.09f, 0, 0.5f); room(0.3f, 0.55f); finish(SFX_OPEN);
    begin(0.230f); tone(0, 0.09f, 233, 0.20f, 0.005f, 0.03f, 0, 1.0f); tone(0.11f, 0.11f, 196, 0.20f, 0.005f, 0.035f, 0, 1.0f); finish(SFX_ERROR);
    begin(1.65f);
    {   static const float f[] = { 293.66f, 440.0f, 587.33f, 739.99f, 880.0f };
        for (int i = 0; i < 5; ++i) tone(0.10f + i * 0.13f, 1.4f - i * 0.12f, f[i], 0.075f, 0.05f + i * 0.01f, 0.45f, -0.5f + i * 0.25f, 0.3f);
        tone(0.0f, 1.5f, 146.83f, 0.06f, 0.25f, 0.6f, 0, 0.2f);
        air(0, 0.55f, 200, 2600, 0.035f); room(0.35f, 0.6f); }
    finish(SFX_BOOT);
    begin(0.62f); tone(0, 0.30f, 880, 0.09f, 0.01f, 0.12f, 0.2f, 0.3f); tone(0.12f, 0.32f, 659.25f, 0.09f, 0.01f, 0.13f, -0.2f, 0.3f); tone(0.24f, 0.38f, 440, 0.09f, 0.01f, 0.16f, 0, 0.3f); room(0.3f, 0.5f); finish(SFX_SLEEP);
    begin(0.47f); tone(0, 0.26f, 587.33f, 0.08f, 0.01f, 0.10f, -0.2f, 0.3f); tone(0.10f, 0.28f, 880, 0.08f, 0.01f, 0.11f, 0.2f, 0.3f); tone(0.20f, 0.27f, 1174.7f, 0.07f, 0.01f, 0.10f, 0, 0.3f); room(0.25f, 0.5f); finish(SFX_WAKE);
    begin(0.025f); tone(0, 0.025f, 1661, 0.12f, 0.001f, 0.006f, 0, 0.3f); finish(SFX_TICK);
    begin(0.125f); tone(0, 0.06f, 1318.5f, 0.11f, 0.003f, 0.02f, 0, 0.3f); tone(0.055f, 0.07f, 1975.5f, 0.10f, 0.003f, 0.025f, 0, 0.3f); finish(SFX_TOGGLE_ON);
    begin(0.125f); tone(0, 0.06f, 1975.5f, 0.10f, 0.003f, 0.02f, 0, 0.3f); tone(0.055f, 0.07f, 1318.5f, 0.10f, 0.003f, 0.025f, 0, 0.3f); finish(SFX_TOGGLE_OFF);
    begin(0.075f); air(0, 0.07f, 1500, 6000, 0.06f); tone(0, 0.05f, 1760, 0.05f, 0.002f, 0.012f, 0, 0.2f); finish(SFX_TAB);
}

const int16_t *sfx_data(int id, int *frames) { if (id < 0 || id >= SFX_COUNT) return 0; *frames = snd[id].frames; return snd[id].pcm; }

/* ---- mixer thread ---- */
#define VOICES 6
#define PERIOD 256                 /* 5.3 ms: low latency */
typedef struct { const int16_t *p; int n, pos; } Voice;
static Voice voice[VOICES];
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int enabled = 1, gain = 70, suspended, started, card = -2;
static volatile int pcm_is_open;

static long ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000L; }

static void *mixer(void *arg)
{
    AuPcm pcm = { -1, 0, 0 };
    static int16_t out[PERIOD * 2];
    long idle_since = 0, last_try = 0;
    (void)arg;
    for (;;) {
        int active = 0, g;
        pthread_mutex_lock(&mu);
        while (!suspended && pcm.fd < 0 && !(voice[0].p || voice[1].p || voice[2].p || voice[3].p || voice[4].p || voice[5].p)) pthread_cond_wait(&cv, &mu);
        if (suspended) { pthread_mutex_unlock(&mu); au_pcm_close(&pcm); pcm_is_open = 0; pthread_mutex_lock(&mu); memset(voice, 0, sizeof voice); while (suspended) pthread_cond_wait(&cv, &mu); pthread_mutex_unlock(&mu); continue; }
        g = gain;
        memset(out, 0, sizeof out);
        {
            int mixbuf[PERIOD * 2];
            memset(mixbuf, 0, sizeof mixbuf);
            for (int v = 0; v < VOICES; ++v) {
                Voice *vo = &voice[v];
                if (!vo->p) continue;
                active = 1;
                for (int i = 0; i < PERIOD && vo->pos < vo->n; ++i, ++vo->pos) { mixbuf[i * 2] += vo->p[vo->pos * 2]; mixbuf[i * 2 + 1] += vo->p[vo->pos * 2 + 1]; }
                if (vo->pos >= vo->n) vo->p = 0;
            }
            for (int i = 0; i < PERIOD * 2; ++i) { int x = mixbuf[i] * g / 100; out[i] = (int16_t)(x > 32767 ? 32767 : x < -32768 ? -32768 : x); }
        }
        pthread_mutex_unlock(&mu);
        if (active) idle_since = 0; else if (!idle_since) idle_since = ms();
        if (pcm.fd < 0) {
            if (!active) continue;
            if (ms() - last_try < 2000 && last_try) { pthread_mutex_lock(&mu); memset(voice, 0, sizeof voice); pthread_mutex_unlock(&mu); continue; }
            last_try = ms();
            if (card == -2) card = au_find_card(0, 0);
            if (card < 0 || au_pcm_open(&pcm, card, 0, PERIOD, 4, 1)) {     /* busy or absent: drop the sound, never wait */
                card = -2;
                pthread_mutex_lock(&mu); memset(voice, 0, sizeof voice); pthread_mutex_unlock(&mu);
                continue;
            }
            last_try = 0;
        }
        pcm_is_open = 1;
        if (au_pcm_write(&pcm, out, PERIOD) < PERIOD) au_pcm_close(&pcm);
        if (idle_since && ms() - idle_since > 1500) { au_pcm_close(&pcm); idle_since = 0; }   /* keep the codec open briefly: no pops */
        pcm_is_open = pcm.fd >= 0;
    }
    return 0;
}

static int built;
void sfx_init_data_only(void) { if (!built) { build(); built = 1; } }
void sfx_init(void)
{
    pthread_t th;
    if (started) return;
    sfx_init_data_only();
    if (getenv("SGO_NO_SOUND")) { enabled = 0; return; }
    if (!pthread_create(&th, 0, mixer, 0)) { pthread_detach(th); started = 1; }
}
void sfx_play(int id)
{
    if (!started || !enabled || id < 0 || id >= SFX_COUNT || !snd[id].pcm) return;
    pthread_mutex_lock(&mu);
    if (!suspended) {
        int v = 0;
        if (id == SFX_NAV || id == SFX_TICK) for (int i = 0; i < VOICES; ++i) if (voice[i].p == snd[id].pcm) { v = i; goto set; }  /* restart, don't stack */
        for (v = 0; v < VOICES && voice[v].p; ++v) {}
        if (v == VOICES) v = 0;
    set:
        voice[v].p = snd[id].pcm; voice[v].n = snd[id].frames; voice[v].pos = 0;
        pthread_cond_signal(&cv);
    }
    pthread_mutex_unlock(&mu);
}
void sfx_enable(int on) { enabled = on; }
void sfx_gain(int pct) { gain = pct < 0 ? 0 : pct > 100 ? 100 : pct; }
void sfx_suspend(int on)
{
    pthread_mutex_lock(&mu); suspended = on; pthread_cond_broadcast(&cv); pthread_mutex_unlock(&mu);
    for (int i = 0; on && pcm_is_open && i < 30; ++i) { struct timespec t = { 0, 10000000 }; nanosleep(&t, 0); }   /* codec released before the app starts */
}
