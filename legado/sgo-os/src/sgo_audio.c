/* RhOS audio - see sgo_audio.h. Kernel ALSA ioctls only (same approach as tinyalsa, which the LineageOS
 * audio HAL of this console uses), so it works from init before any runtime is mounted. */
#define _GNU_SOURCE
#include "sgo_audio.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/input.h>
#include <sound/asound.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define CARD_NAME "Nintendo Switch APE"

static int ctl_open(int card)
{
    char p[40];
    snprintf(p, sizeof p, "/dev/snd/controlC%d", card);
    return open(p, O_RDWR | O_CLOEXEC);
}

int au_find_card(char *name, size_t n)
{
    int best = -1;
    for (int c = 0; c < 8; ++c) {
        struct snd_ctl_card_info ci;
        int fd = ctl_open(c);
        if (fd < 0) continue;
        memset(&ci, 0, sizeof ci);
        if (!ioctl(fd, SNDRV_CTL_IOCTL_CARD_INFO, &ci)) {
            if (!strcmp((char *)ci.name, CARD_NAME) || strstr((char *)ci.longname, "APE")) { best = c; if (name) snprintf(name, n, "%s", (char *)ci.name); }
        }
        close(fd);
        if (best >= 0) break;
    }
    return best;
}

/* finds an element id by name (index 0); 0 = found */
static int find_elem(int fd, const char *name, struct snd_ctl_elem_id *out)
{
    struct snd_ctl_elem_list l;
    struct snd_ctl_elem_id *ids;
    int rc = -1;
    memset(&l, 0, sizeof l);
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &l) || l.count == 0 || l.count > 4096) return -1;
    if (!(ids = calloc(l.count, sizeof *ids))) return -1;
    l.space = l.count; l.pids = ids;
    if (!ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &l))
        for (unsigned i = 0; i < l.used; ++i) if (!strcmp((char *)ids[i].name, name) && ids[i].index == 0) { *out = ids[i]; rc = 0; break; }
    free(ids);
    return rc;
}

int au_ctl_set(int card, const char *name, const char *value)
{
    struct snd_ctl_elem_id id;
    struct snd_ctl_elem_info info;
    struct snd_ctl_elem_value v;
    int fd = ctl_open(card), rc = -1;
    if (fd < 0) return -1;
    if (find_elem(fd, name, &id)) goto out;
    memset(&info, 0, sizeof info); info.id = id;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &info)) goto out;
    memset(&v, 0, sizeof v); v.id = id;
    if (info.type == SNDRV_CTL_ELEM_TYPE_ENUMERATED) {
        unsigned items = info.value.enumerated.items, found = UINT_MAX;
        for (unsigned i = 0; i < items && found == UINT_MAX; ++i) {
            struct snd_ctl_elem_info e = info;
            e.value.enumerated.item = i;
            if (!ioctl(fd, SNDRV_CTL_IOCTL_ELEM_INFO, &e) && !strcmp(e.value.enumerated.name, value)) found = i;
        }
        if (found == UINT_MAX) { char *end; long k = strtol(value, &end, 10); if (*end || k < 0 || (unsigned long)k >= items) goto out; found = (unsigned)k; }
        for (unsigned i = 0; i < info.count && i < 128; ++i) v.value.enumerated.item[i] = found;
    } else if (info.type == SNDRV_CTL_ELEM_TYPE_BOOLEAN || info.type == SNDRV_CTL_ELEM_TYPE_INTEGER) {
        long vals[128];
        int nv = 0;
        const char *s = value;
        while (*s && nv < 128) {
            char *end;
            while (*s == ',' || *s == ' ') ++s;
            if (!*s) break;
            if (!strncmp(s, "on", 2)) { vals[nv++] = 1; s += 2; continue; }
            if (!strncmp(s, "off", 3)) { vals[nv++] = 0; s += 3; continue; }
            vals[nv] = strtol(s, &end, 10);
            if (end == s) goto out;
            ++nv; s = end;
        }
        if (!nv) goto out;
        for (unsigned i = 0; i < info.count && i < 128; ++i) {
            long x = vals[(int)i < nv ? (int)i : nv - 1];
            if (info.type == SNDRV_CTL_ELEM_TYPE_INTEGER) {
                if (x < info.value.integer.min) x = info.value.integer.min;
                if (x > info.value.integer.max) x = info.value.integer.max;
            } else x = x != 0;
            v.value.integer.value[i] = x;
        }
    } else goto out;
    rc = ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &v) ? -1 : 0;
out:
    close(fd);
    return rc;
}

int au_ctl_get_int(int card, const char *name, long *val)
{
    struct snd_ctl_elem_id id;
    struct snd_ctl_elem_value v;
    int fd = ctl_open(card), rc = -1;
    if (fd < 0) return -1;
    if (!find_elem(fd, name, &id)) { memset(&v, 0, sizeof v); v.id = id; if (!ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &v)) { *val = v.value.integer.value[0]; rc = 0; } }
    close(fd);
    return rc;
}

/* LineageOS nx: vendor/etc/nvaudio_conf.xml, card "Nintendo Switch APE" (RT5640 with prefix "x") */
static const char *const base_ctls[][2] = {
    { "ADMAIF1 Mux", "I2S1" }, { "codec-x rate", "None" }, { "I2S1 Mux", "ADMAIF1" }, { "I2S1 Sample Rate", "48000" },
    { "I2S2 Mux", "ADMAIF2" }, { "ADMAIF2 Mux", "I2S2" },
    { "x Stereo DAC MIXL DAC L1 Switch", "1" }, { "x Stereo DAC MIXR DAC R1 Switch", "1" },
    { "x ADC IF1 Data Switch", "Normal" },
};
static const char *const spk_on[][2] = {
    { "x SPK MIXL DAC L1 Switch", "1" }, { "x SPK MIXR DAC R1 Switch", "1" }, { "x Speaker L Playback Switch", "1" },
    { "x Speaker R Playback Switch", "1" }, { "x SPOL MIX SPKVOL L Switch", "1" }, { "x SPOR MIX SPKVOL R Switch", "1" },
    { "x Speaker Playback Volume", "30,30" }, { "x Speaker Channel Switch", "1,1" },
};
static const char *const hp_on[][2] = {
    { "x HPO MIX HPVOL Switch", "1" }, { "x HP L Playback Switch", "1" }, { "x HP R Playback Switch", "1" },
    { "x HP Playback Volume", "38,38" }, { "x HP Channel Switch", "1,1" }, { "x OUT MIXR DAC R1 Switch", "1" }, { "x OUT MIXL DAC L1 Switch", "1" },
};

static int apply(int card, const char *const t[][2], int n, int on)
{
    int bad = 0;
    for (int i = 0; i < n; ++i) {
        const char *val = t[i][1];
        if (!on) val = strstr(t[i][0], "Volume") ? "0,0" : strstr(t[i][1], ",") ? "0,0" : "0";
        if (au_ctl_set(card, t[i][0], val)) ++bad;
    }
    return bad;
}

int au_mixer_init(int card)
{
    int bad = 0;
    au_ctl_set(card, "ADSP init", "0");                 /* not every kernel exposes it */
    for (size_t i = 0; i < sizeof base_ctls / sizeof base_ctls[0]; ++i) if (au_ctl_set(card, base_ctls[i][0], base_ctls[i][1])) ++bad;
    return bad;
}

int au_route(int card, int headphones)
{
    int bad = apply(card, headphones ? spk_on : hp_on, headphones ? 8 : 7, 0);
    bad += apply(card, headphones ? hp_on : spk_on, headphones ? 7 : 8, 1);
    return bad;
}

/* 0..15: 0 mutes; 1..15 = -42 dB .. 0 dB on the DAC1 digital volume (0.375 dB per step, 175 = 0 dB) */
int au_set_volume(int card, int level)
{
    char b[32];
    long dac;
    if (level < 0) level = 0;
    if (level > VOL_STEPS) level = VOL_STEPS;
    if (level == 0) dac = 0;
    else { double db = -42.0 + (level - 1) * 42.0 / (VOL_STEPS - 1); dac = 175 + (long)(db / 0.375 - 0.5); if (dac < 1) dac = 1; }
    snprintf(b, sizeof b, "%ld,%ld", dac, dac);
    if (!au_ctl_set(card, "x DAC1 Playback Volume", b)) return 0;
    /* fallback: output stage attenuation (0..39) */
    snprintf(b, sizeof b, "%d,%d", level * 30 / VOL_STEPS, level * 30 / VOL_STEPS);
    au_ctl_set(card, "x Speaker Playback Volume", b);
    snprintf(b, sizeof b, "%d,%d", level * 38 / VOL_STEPS, level * 38 / VOL_STEPS);
    return au_ctl_set(card, "x HP Playback Volume", b);
}

int au_jack_inserted(void)
{
    DIR *d = opendir("/dev/input");
    struct dirent *e;
    int r = -1;
    while (d && (e = readdir(d))) {
        char p[300], name[96] = "";
        unsigned long sw[(SW_MAX + 8 * sizeof(long)) / (8 * sizeof(long))];
        int fd;
        if (strncmp(e->d_name, "event", 5)) continue;
        snprintf(p, sizeof p, "/dev/input/%s", e->d_name);
        if ((fd = open(p, O_RDONLY | O_CLOEXEC | O_NONBLOCK)) < 0) continue;
        ioctl(fd, EVIOCGNAME(sizeof name), name);
        if (strstr(name, "Headphone") || strstr(name, "Jack")) {
            memset(sw, 0, sizeof sw);
            if (ioctl(fd, EVIOCGSW(sizeof sw), sw) >= 0) r = (sw[SW_HEADPHONE_INSERT / (8 * sizeof(long))] >> (SW_HEADPHONE_INSERT % (8 * sizeof(long)))) & 1;
        }
        close(fd);
        if (r >= 0) break;
    }
    if (d) closedir(d);
    return r;
}

/* ---- PCM (tinyalsa-style hw/sw params) ---- */
static struct snd_mask *pmask(struct snd_pcm_hw_params *p, int n) { return &p->masks[n - SNDRV_PCM_HW_PARAM_FIRST_MASK]; }
static struct snd_interval *pint(struct snd_pcm_hw_params *p, int n) { return &p->intervals[n - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL]; }
static void set_mask(struct snd_pcm_hw_params *p, int n, unsigned bit) { struct snd_mask *m = pmask(p, n); memset(m, 0, sizeof *m); m->bits[bit >> 5] |= 1u << (bit & 31); }
static void set_int(struct snd_pcm_hw_params *p, int n, unsigned v) { struct snd_interval *i = pint(p, n); i->min = v; i->max = v; i->integer = 1; }

int au_pcm_open(AuPcm *pc, int card, int device, int period_frames, int periods, int nonblock)
{
    char path[48];
    struct snd_pcm_hw_params hp;
    struct snd_pcm_sw_params sp;
    snd_pcm_uframes_t buf, boundary;
    pc->fd = -1;
    snprintf(path, sizeof path, "/dev/snd/pcmC%dD%dp", card, device);
    if ((pc->fd = open(path, O_RDWR | O_CLOEXEC | (nonblock ? O_NONBLOCK : 0))) < 0) return -1;
    if (nonblock) { int fl = fcntl(pc->fd, F_GETFL); fcntl(pc->fd, F_SETFL, fl & ~O_NONBLOCK); }   /* only the open is non-blocking (busy = fail) */
    memset(&hp, 0, sizeof hp);
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_MASK; n <= SNDRV_PCM_HW_PARAM_LAST_MASK; ++n) { pmask(&hp, n)->bits[0] = ~0u; pmask(&hp, n)->bits[1] = ~0u; }
    for (int n = SNDRV_PCM_HW_PARAM_FIRST_INTERVAL; n <= SNDRV_PCM_HW_PARAM_LAST_INTERVAL; ++n) { pint(&hp, n)->min = 0; pint(&hp, n)->max = ~0u; }
    hp.rmask = ~0u; hp.cmask = 0; hp.info = ~0u;
    set_mask(&hp, SNDRV_PCM_HW_PARAM_ACCESS, SNDRV_PCM_ACCESS_RW_INTERLEAVED);
    set_mask(&hp, SNDRV_PCM_HW_PARAM_FORMAT, SNDRV_PCM_FORMAT_S16_LE);
    set_mask(&hp, SNDRV_PCM_HW_PARAM_SUBFORMAT, SNDRV_PCM_SUBFORMAT_STD);
    pint(&hp, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->min = (unsigned)period_frames;
    set_int(&hp, SNDRV_PCM_HW_PARAM_SAMPLE_BITS, 16);
    set_int(&hp, SNDRV_PCM_HW_PARAM_FRAME_BITS, 32);
    set_int(&hp, SNDRV_PCM_HW_PARAM_CHANNELS, 2);
    set_int(&hp, SNDRV_PCM_HW_PARAM_PERIODS, (unsigned)periods);
    set_int(&hp, SNDRV_PCM_HW_PARAM_RATE, 48000);
    if (ioctl(pc->fd, SNDRV_PCM_IOCTL_HW_PARAMS, &hp)) { close(pc->fd); pc->fd = -1; return -1; }
    pc->frames_per_period = (int)pint(&hp, SNDRV_PCM_HW_PARAM_PERIOD_SIZE)->min;
    buf = (snd_pcm_uframes_t)pc->frames_per_period * (snd_pcm_uframes_t)periods;
    memset(&sp, 0, sizeof sp);
    sp.tstamp_mode = SNDRV_PCM_TSTAMP_ENABLE;
    sp.period_step = 1;
    sp.avail_min = (snd_pcm_uframes_t)pc->frames_per_period;
    sp.start_threshold = (snd_pcm_uframes_t)pc->frames_per_period;   /* start as soon as one period is queued: low latency */
    sp.stop_threshold = buf;
    sp.xfer_align = (snd_pcm_uframes_t)pc->frames_per_period / 2;
    for (boundary = buf; boundary * 2 <= LONG_MAX - buf; boundary *= 2) {}
    sp.boundary = boundary;
    if (ioctl(pc->fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sp) || ioctl(pc->fd, SNDRV_PCM_IOCTL_PREPARE)) { close(pc->fd); pc->fd = -1; return -1; }
    pc->card = card;
    return 0;
}

int au_pcm_write(AuPcm *pc, const int16_t *frames, int nframes)
{
    int done = 0;
    while (pc->fd >= 0 && done < nframes) {
        struct snd_xferi x;
        x.buf = (void *)(frames + done * 2); x.frames = (snd_pcm_uframes_t)(nframes - done); x.result = 0;
        if (ioctl(pc->fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x)) {
            if (errno == EPIPE || errno == ESTRPIPE) { if (ioctl(pc->fd, SNDRV_PCM_IOCTL_PREPARE)) return done; continue; }   /* underrun */
            if (errno == EINTR || errno == EAGAIN) continue;
            return done;
        }
        done += (int)x.result;
    }
    return done;
}

void au_pcm_close(AuPcm *pc)
{
    if (pc->fd >= 0) { ioctl(pc->fd, SNDRV_PCM_IOCTL_DROP); close(pc->fd); }
    pc->fd = -1;
}
