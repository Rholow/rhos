/* RhOS audio: Nintendo Switch OLED codec (Realtek RT5640 on the Tegra210 APE, card "Nintendo Switch APE")
 * driven straight through the kernel ALSA ioctls - no alsa-lib, no runtime needed.
 *  - mixer: routes and levels taken from the LineageOS 22.2 nx audio HAL (vendor/etc/nvaudio_conf.xml)
 *  - master volume: 0..15 steps on the codec DAC1 digital volume (0 = mute), speaker / headphones by jack
 *  - PCM: tiny blocking/non-blocking 48 kHz stereo S16 playback used for interface sounds */
#ifndef SGO_AUDIO_H
#define SGO_AUDIO_H
#include <stdint.h>
#include <stddef.h>

#define VOL_STEPS 15

int  au_find_card(char *name, size_t n);              /* card number of the console codec, or -1 */
int  au_ctl_set(int card, const char *name, const char *value); /* "30,30", "1", "I2S1", "on" ... 0 = ok */
int  au_ctl_get_int(int card, const char *name, long *v);
int  au_mixer_init(int card);                         /* routes ADMAIF1 -> I2S1 -> codec, both outputs prepared */
int  au_route(int card, int headphones);              /* 1 = headphones, 0 = speaker */
int  au_set_volume(int card, int level);              /* 0..VOL_STEPS */
int  au_jack_inserted(void);                          /* 1 headphones plugged, 0 not, -1 unknown */

typedef struct { int fd, card, frames_per_period; } AuPcm;
int  au_pcm_open(AuPcm *p, int card, int device, int period_frames, int periods, int nonblock);
int  au_pcm_write(AuPcm *p, const int16_t *frames, int nframes);    /* interleaved stereo; returns frames written */
void au_pcm_close(AuPcm *p);
#endif
